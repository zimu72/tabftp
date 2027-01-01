#include "filezilla.h"
#ifdef _MSC_VER
#pragma hdrstop
#endif
#include "filezillaapp.h"
#include "Mainfrm.h"
#include "Options.h"
#include "wrapengine.h"
#include "buildinfo.h"
#include "cmdline.h"
#include "welcome_dialog.h"
#include "msgbox.h"
#include "themeprovider.h"
#include "wxfilesystem_blob_handler.h"
#include "renderer.h"
#include "context_control.h"
#include "../commonui/fz_paths.h"
#include "../include/version.h"
#include "../commonui/ipcmutex.h"
#include "../commonui/site_manager.h"
#include "state.h"
#include "serverdata.h"
#include "../commonui/login_manager.h"
#include "loginmanager.h"

#include <libfilezilla/local_filesys.hpp>
#include <libfilezilla/translate.hpp>
#include <wx/evtloop.h>
#include <wx/socket.h>
#include <wx/event.h>

#ifdef WITH_LIBDBUS
#include "../dbus/session_manager.h"
#endif

#if defined(__WXMAC__) || defined(__UNIX__)
#include <wx/stdpaths.h>
#elif defined(__WXMSW__)
#include <shobjidl.h>
#endif

#include "locale_initializer.h"

#ifdef USE_MAC_SANDBOX
#include "osx_sandbox_userdirs.h"
#endif

using namespace std::literals;

#if !defined(__WXGTK__) && !defined(__MINGW32__)
IMPLEMENT_APP(CFileZillaApp)
#else
IMPLEMENT_APP_NO_MAIN(CFileZillaApp)
#endif //__WXGTK__

BEGIN_EVENT_TABLE(CFileZillaApp, wxApp)
EVT_SOCKET(wxID_ANY, CFileZillaApp::OnSocketEvent)
END_EVENT_TABLE()

#if !wxUSE_PRINTF_POS_PARAMS
  #error Please build wxWidgets with support for positional arguments.
#endif

CFileZillaApp::CFileZillaApp()
{
	m_profile_start = fz::monotonic_clock::now();
	AddStartupProfileRecord("CFileZillaApp::CFileZillaApp()"sv);
}

CFileZillaApp::~CFileZillaApp()
{
	themeProvider_.reset();
}

void CFileZillaApp::InitLocale()
{
	AddStartupProfileRecord("CFileZillaApp::InitLocale()"sv);
	wxString language = options_->get_string(OPTION_LANGUAGE);
	const wxLanguageInfo* pInfo = wxLocale::FindLanguageInfo(language);
	if (!language.empty()) {
#ifdef __WXGTK__
		if (CInitializer::error) {
			wxString error;

			wxLocale *loc = wxGetLocale();
			const wxLanguageInfo* currentInfo = loc ? loc->GetLanguageInfo(loc->GetLanguage()) : 0;
			if (!loc || !currentInfo) {
				if (!pInfo) {
					error.Printf(_("Failed to set language to %s, using default system language."),
						language);
				}
				else {
					error.Printf(_("Failed to set language to %s (%s), using default system language."),
						pInfo->Description, language);
				}
			}
			else {
				wxString currentName = currentInfo->CanonicalName;

				if (!pInfo) {
					error.Printf(_("Failed to set language to %s, using default system language (%s, %s)."),
						language, loc->GetLocale(),
						currentName);
				}
				else {
					error.Printf(_("Failed to set language to %s (%s), using default system language (%s, %s)."),
						pInfo->Description, language, loc->GetLocale(),
						currentName);
				}
			}

			error += _T("\n");
			error += _("Please make sure the requested locale is installed on your system.");
			wxMessageBoxEx(error, _("Failed to change language"), wxICON_EXCLAMATION);

			options_->set(OPTION_LANGUAGE, _T(""));
		}
#else
		if (!pInfo || !SetLocale(pInfo->Language)) {
			for (language = GetFallbackLocale(language); !language.empty(); language = GetFallbackLocale(language)) {
				const wxLanguageInfo* fallbackInfo = wxLocale::FindLanguageInfo(language);
				if (fallbackInfo && SetLocale(fallbackInfo->Language)) {
					options_->set(OPTION_LANGUAGE, language.ToStdWstring());
					return;
				}
			}
			options_->set(OPTION_LANGUAGE, std::wstring());
			if (pInfo && !pInfo->Description.empty()) {
				wxMessageBoxEx(wxString::Format(_("Failed to set language to %s (%s), using default system language"), pInfo->Description, language), _("Failed to change language"), wxICON_EXCLAMATION);
			}
			else {
				wxMessageBoxEx(wxString::Format(_("Failed to set language to %s, using default system language"), language), _("Failed to change language"), wxICON_EXCLAMATION);
			}
		}
#endif
	}
}

namespace {
std::wstring translator(char const* const t)
{
	return wxGetTranslation(t).ToStdWstring();
}

std::wstring translator_pf(char const* const singular, char const* const plural, int64_t n)
{
	// wxGetTranslation does not support 64bit ints on 32bit systems.
	if (n < 0) {
		n = -n;
	}
	return wxGetTranslation(singular, plural, (sizeof(unsigned int) < 8 && n > 1000000000) ? (1000000000 + n % 1000000000) : n).ToStdWstring();
}
}

bool CFileZillaApp::OnInit()
{
	AddStartupProfileRecord("CFileZillaApp::OnInit()"sv);

	// Winsock must be initialised before wxSocketServer / wxSocketClient are used
	// (no-op on Unix; required for the single-instance IPC forwarding on Windows).
	wxSocketBase::Initialize();

	SetAppDisplayName("TabFTP");

	// Turn off idle events, we don't need them
	wxIdleEvent::SetMode(wxIDLE_PROCESS_SPECIFIED);

	wxUpdateUIEvent::SetMode(wxUPDATE_UI_PROCESS_SPECIFIED);

	fz::set_translators(translator, translator_pf);

#ifdef __WXMSW__
	SetCurrentProcessExplicitAppUserModelID(L"TabFTP.Client.AppID");
#endif

	//wxSystemOptions is slow, if a value is not set, it keeps querying the environment
	//each and every time...
	wxSystemOptions::SetOption(_T("filesys.no-mimetypesmanager"), 0);
	wxSystemOptions::SetOption(_T("window-default-variant"), _T(""));
#ifdef __WXMSW__
	wxSystemOptions::SetOption(_T("no-maskblt"), 0);
	wxSystemOptions::SetOption(_T("msw.window.no-clip-children"), 0);
	wxSystemOptions::SetOption(_T("msw.font.no-proof-quality"), 0);
	wxSystemOptions::SetOption(_T("msw.remap"), 0);
	wxSystemOptions::SetOption(_T("msw.staticbox.optimized-paint"), 0);
#endif
#ifdef __WXMAC__
	wxSystemOptions::SetOption(_T("mac.listctrl.always_use_generic"), 1);
	wxSystemOptions::SetOption(_T("mac.textcontrol-use-spell-checker"), 0);
#endif

	InitRenderer();

	// Check if another instance is already running
	m_singleInstanceMutex = std::make_unique<CInterProcessMutex>(MUTEX_SINGLE_INSTANCE, false);
	if (m_singleInstanceMutex->TryLock() != 1) {
		// Another instance is running: forward our command line and exit.
		if (SendCommandLineToExistingInstance()) {
			return false;
		}
		// The running instance could not be reached (for example its IPC port was
		// taken by an unrelated program). Fall back to starting a second instance
		// instead of silently exiting with no window at all.
		m_singleInstanceMutex.reset();
		StartIPCServer();
	}
	else if (!StartIPCServer()) {
		return false;
	}

	int cmdline_result = ProcessCommandLine();
	if (!cmdline_result) {
		return false;
	}

	LoadLocales();

	if (cmdline_result < 0) {
		if (m_pCommandLine) {
			m_pCommandLine->DisplayUsage();
		}
		return false;
	}

	AddStartupProfileRecord("CFileZillaApp::OnInit(): Loading options"sv);
	options_ = std::make_unique<COptions>();

#if USE_MAC_SANDBOX
	// Set PUTTYDIR so that fzsftp uses the sandboxed home to put settings.
	std::wstring home = GetEnv("HOME");
	if (!home.empty()) {
		if (home.back() != '/') {
			home += '/';
		}
		wxSetEnv("PUTTYDIR", home + L".config/putty");
	}
#endif

	InitLocale();

#ifndef _DEBUG
	const wxString& buildType = CBuildInfo::GetBuildType();
	if (buildType == _T("nightly")) {
		wxMessageBoxEx(_T("You are using a nightly development version of TabFTP, do not expect anything to work.\r\nPlease use the official releases instead.\r\n\r\n\
Unless explicitly instructed otherwise,\r\n\
DO NOT post bugreports,\r\n\
DO NOT use it in production environments,\r\n\
DO NOT distribute the binaries,\r\n\
DO NOT complain about it\r\n\
USE AT OWN RISK"), _T("Important Information"));
	}
	else {
		std::wstring v = GetEnv("FZDEBUG");
		if (v != L"1") {
			options_->set(OPTION_LOGGING_DEBUGLEVEL, 0);
			options_->set(OPTION_LOGGING_RAWLISTING, 0);
		}
	}
#endif

	if (!LoadResourceFiles()) {
		return false;
	}

	themeProvider_ = std::make_unique<CThemeProvider>(*options_);
#if ENABLE_SFTP
	CheckExistsFzsftp();
#endif
#if ENABLE_STORJ
	CheckExistsFzstorj();
#endif

#ifdef WITH_LIBDBUS
	CSessionManager::Init();
#endif

	// Load the text wrapping engine
	m_pWrapEngine = std::make_unique<CWrapEngine>();
	m_pWrapEngine->LoadCache();

	bool welcome_skip = false;
#ifdef USE_MAC_SANDBOX
	OSXSandboxUserdirs::Get().Load();

	if (OSXSandboxUserdirs::Get().GetDirs().empty()) {
		CWelcomeDialog welcome(*options_, nullptr);
		welcome.Run(nullptr, false);
		welcome_skip = true;

		OSXSandboxUserdirsDialog dlg;
		dlg.Run(nullptr, true);
		if (OSXSandboxUserdirs::Get().GetDirs().empty()) {
			return false;
		}
    }
#endif

	CMainFrame *frame = new CMainFrame(*options_);
	frame->Show(true);
	SetTopWindow(frame);

	if (!welcome_skip) {
		auto welcome = new CWelcomeDialog(*options_, frame);
		welcome->RunDelayed();
	}

	frame->ProcessCommandLine();

	ShowStartupProfile();

	return true;
}

int CFileZillaApp::OnExit()
{
	CContextManager::Get()->NotifyGlobalHandlers(STATECHANGE_QUITNOW);

	options_->Save();

#ifdef WITH_LIBDBUS
	CSessionManager::Uninit();
#endif

	// Stop IPC server
	StopIPCServer();
	wxSocketBase::Shutdown();

	if (GetMainLoop() && wxEventLoopBase::GetActive() != GetMainLoop()) {
		// There's open dialogs and such and we just have to quit _NOW_.
		// We cannot continue as wx proceeds to destroy all windows, which interacts
		// badly with nested event loops, virtually always causing a crash.
		// I very much prefer clean shutdown but it's impossible in this situation. Sad.
		_exit(0);
	}

	return wxApp::OnExit();
}

bool CFileZillaApp::LoadResourceFiles()
{
	AddStartupProfileRecord("CFileZillaApp::LoadResourceFiles"sv);
	m_resourceDir = GetFZDataDir({L"resources/defaultfilters.xml"}, L"share/tabftp");
	if (m_resourceDir.empty()) {
		m_resourceDir = GetFZDataDir({L"resources/defaultfilters.xml"}, L"share/filezilla");
	}

	wxImage::AddHandler(new wxPNGHandler());

	if (m_resourceDir.empty()) {
		wxString msg = _("Could not find the resource files for TabFTP, closing TabFTP.\nYou can specify the data directory of TabFTP by setting the FZ_DATADIR environment variable.");
		wxMessageBoxEx(msg, _("TabFTP Error"), wxOK | wxICON_ERROR);
		return false;
	}
	else {
		m_resourceDir.AddSegment(_T("resources"));
	}

	// Useful for XRC files with embedded image data.
	wxFileSystem::AddHandler(new wxFileSystemBlobHandler);

	return true;
}

bool CFileZillaApp::LoadLocales()
{
	AddStartupProfileRecord("CFileZillaApp::LoadLocales"sv);
	m_localesDir = GetFZDataDir({L"locales/de/tabftp.mo", L"locales/de/filezilla.mo"}, std::wstring());
	if (!m_localesDir.empty()) {
		m_localesDir.AddSegment(_T("locales"));
	}
#ifndef __WXMAC__
	else {
		m_localesDir = GetFZDataDir({L"de/tabftp.mo", L"de/LC_MESSAGES/tabftp.mo", L"de/filezilla.mo", L"de/LC_MESSAGES/filezilla.mo"}, L"share/locale", false);
	}
#endif
	if (!m_localesDir.empty()) {
		wxLocale::AddCatalogLookupPathPrefix(m_localesDir.GetPath());
	}

	SetLocale(wxLANGUAGE_DEFAULT);

	return true;
}

bool CFileZillaApp::SetLocale(int language)
{
	// First check if we can load the new locale
	auto pLocale = std::make_unique<wxLocale>();
	wxLogNull log;
	pLocale->Init(language, 0);
	if (!pLocale->IsOk()) {
		return false;
	}

	// Load catalog. Only fail if a non-default language has been selected
	bool hasCatalog = pLocale->AddCatalog(_T("tabftp"));
	if (!hasCatalog) {
		hasCatalog = pLocale->AddCatalog(_T("filezilla"));
	}
	if (!hasCatalog && language != wxLANGUAGE_DEFAULT && pLocale->GetCanonicalName().substr(0, 2) != L"en") {
		return false;
	}
	pLocale->AddCatalog(_T("libfilezilla"));

	if (m_pLocale) {
		// Now unload old locale
		// We unload new locale as well, else the internal locale chain in wxWidgets get's broken.
		pLocale.reset();
		m_pLocale.reset();

		// Finally load new one
		pLocale = std::make_unique<wxLocale>();
		pLocale->Init(language, 0);
		if (!pLocale->IsOk()) {
			return false;
		}
		bool hasCatalog = pLocale->AddCatalog(_T("tabftp"));
		if (!hasCatalog) {
			hasCatalog = pLocale->AddCatalog(_T("filezilla"));
		}
		if (!hasCatalog && language != wxLANGUAGE_DEFAULT && pLocale->GetCanonicalName().substr(0, 2) != L"en") {
			return false;
		}
		pLocale->AddCatalog(_T("libfilezilla"));
	}
	m_pLocale = std::move(pLocale);

	return true;
}

int CFileZillaApp::GetCurrentLanguage() const
{
	if (!m_pLocale) {
		return wxLANGUAGE_ENGLISH;
	}

	return m_pLocale->GetLanguage();
}

wxString CFileZillaApp::GetCurrentLanguageCode() const
{
	if (!m_pLocale) {
		return wxString();
	}

	return m_pLocale->GetCanonicalName();
}

#if wxUSE_DEBUGREPORT && wxUSE_ON_FATAL_EXCEPTION
void CFileZillaApp::OnFatalException()
{
}
#endif

void CFileZillaApp::DisplayEncodingWarning()
{
	static bool displayedEncodingWarning = false;
	if (displayedEncodingWarning) {
		return;
	}

	displayedEncodingWarning = true;

	wxMessageBoxEx(_("A local filename could not be decoded.\nPlease make sure the LC_CTYPE (or LC_ALL) environment variable is set correctly.\nUnless you fix this problem, files might be missing in the file listings.\nNo further warning will be displayed this session."), _("Character encoding issue"), wxICON_EXCLAMATION);
}

CWrapEngine* CFileZillaApp::GetWrapEngine()
{
	return m_pWrapEngine.get();
}

void CFileZillaApp::CheckExistsFzsftp()
{
	AddStartupProfileRecord("TabFTPApp::CheckExistsFzsftp"sv);
	CheckExistsTool(L"fzsftp", L"../putty/", "FZ_FZSFTP", OPTION_FZSFTP_EXECUTABLE, fztranslate("SFTP support"));
}

#if ENABLE_STORJ
void CFileZillaApp::CheckExistsFzstorj()
{
	AddStartupProfileRecord("TabFTPApp::CheckExistsFzstorj"sv);
	CheckExistsTool(L"fzstorj", L"../storj/", "FZ_FZSTORJ", OPTION_FZSTORJ_EXECUTABLE, fztranslate("Storj support"));
}
#endif

void CFileZillaApp::CheckExistsTool(std::wstring const& tool, std::wstring const& buildRelPath, char const* env, engineOptions setting, std::wstring const& description)
{
	std::wstring const executable = FindTool(tool, buildRelPath, env);

	if (executable.empty()) {
		std::wstring program = tool;
#if FZ_WINDOWS
		program += L".exe";
#endif
		wxMessageBoxEx(fz::sprintf(fztranslate("%s could not be found. Without this component of TabFTP, %s will not work.\n\nPossible solutions:\n- Make sure %s is in a directory listed in your PATH environment variable.\n- Set the full path to %s in the %s environment variable."), program, description, program, program, env),
			_("File not found"), wxICON_ERROR | wxOK);
	}
	options_->set(setting, executable);
}

#ifdef __WXMSW__
extern "C" BOOL CALLBACK EnumWindowCallback(HWND hwnd, LPARAM)
{
	HWND child = FindWindowEx(hwnd, 0, 0, _T("TabFTP process identificator 3919DB0A-082D-4560-8E2F-381A35969FB4"));
	if (child) {
		::PostMessage(hwnd, WM_ENDSESSION, (WPARAM)TRUE, (LPARAM)ENDSESSION_LOGOFF);
	}

	return TRUE;
}
#endif

int CFileZillaApp::ProcessCommandLine()
{
	AddStartupProfileRecord("CFileZillaApp::ProcessCommandLine"sv);
	m_pCommandLine = std::make_unique<CCommandLine>(argc, argv);
	int res = m_pCommandLine->Parse() ? 1 : -1;

	if (res > 0) {
		if (m_pCommandLine->HasSwitch(CCommandLine::close)) {
#ifdef __WXMSW__
			EnumWindows((WNDENUMPROC)EnumWindowCallback, 0);
#endif
			return 0;
		}

		if (m_pCommandLine->HasSwitch(CCommandLine::version)) {
			wxString out = wxString::Format(_T("TabFTP %s"), GetFileZillaVersion());
			if (!CBuildInfo::GetBuildType().empty()) {
				out += _T(" ") + CBuildInfo::GetBuildType() + _T(" build");
			}
			out += _T(", compiled on ") + CBuildInfo::GetBuildDateString();

			printf("%s\n", (const char*)out.mb_str());
			return 0;
		}
	}

	return res;
}

void CFileZillaApp::AddStartupProfileRecord(std::string_view const& msg)
{
	if (!m_profile_start) {
		return;
	}

	m_startupProfile.emplace_back(fz::monotonic_clock::now(), msg);
}

void CFileZillaApp::ShowStartupProfile()
{
	if (m_profile_start && m_pCommandLine && m_pCommandLine->HasSwitch(CCommandLine::debug_startup)) {
		AddStartupProfileRecord("CFileZillaApp::ShowStartupProfile"sv);
		wxString msg = _T("Profile:\n");

		size_t const max_digits = fz::to_string((m_startupProfile.back().first - m_profile_start).get_milliseconds()).size();

		int64_t prev{};
		for (auto const& p : m_startupProfile) {
			auto const diff = p.first - m_profile_start;
			auto absolute = std::to_wstring(diff.get_milliseconds());
			if (absolute.size() < max_digits) {
				msg.append(max_digits - absolute.size(), wchar_t(0x2007)); // FIGURE SPACE
			}
			msg += absolute;
			msg += L" ";

			auto relative = std::to_wstring(diff.get_milliseconds() - prev);
			if (relative.size() < max_digits) {
				msg.append(max_digits - relative.size(), wchar_t(0x2007)); // FIGURE SPACE
			}
			msg += relative;
			msg += L" ";

			msg += fz::to_wstring(p.second);
			msg += L"\n";

			prev = diff.get_milliseconds();
		}
		wxMessageBoxEx(msg);
	}

	m_profile_start = fz::monotonic_clock();
	m_startupProfile.clear();
}

std::wstring CFileZillaApp::GetSettingsFile(std::wstring const& name) const
{
	return options_->get_string(OPTION_DEFAULT_SETTINGSDIR) + name + _T(".xml");
}

// ---------------------------------------------------------------------------
// Single-instance IPC: forwards the command line of a newly started instance to
// the already running one. Bound to loopback only. Framing is a 4-byte
// little-endian payload length followed by NUL-separated UTF-8 argv entries;
// an empty payload asks the existing instance to just raise its window.
// ---------------------------------------------------------------------------

namespace {
constexpr unsigned short kIpcPort = 14148;
constexpr size_t kIpcMaxPayload = 256 * 1024;
constexpr unsigned int kIpcTimeoutSeconds = 2;

std::string EncodeIpcCommandLine(int argc, wxChar** argv)
{
	std::string payload;
	for (int i = 1; i < argc; ++i) {
		payload += fz::to_utf8(std::wstring(argv[i]));
		payload.push_back('\0');
	}
	return payload;
}

std::vector<std::wstring> DecodeIpcCommandLine(std::string const& payload)
{
	std::vector<std::wstring> args;
	size_t start = 0;
	while (start < payload.size()) {
		size_t end = payload.find('\0', start);
		if (end == std::string::npos) {
			end = payload.size();
		}
		if (end > start) {
			args.push_back(fz::to_wstring_from_utf8(payload.substr(start, end - start)));
		}
		start = end + 1;
	}
	return args;
}
}

bool CFileZillaApp::StartIPCServer()
{
	wxIPV4address addr;
	addr.Hostname(_T("127.0.0.1"));
	addr.Service(kIpcPort);

	m_ipcServer = std::make_unique<wxSocketServer>(addr);
	if (!m_ipcServer->Ok()) {
		// Port unavailable (usually an unrelated program). Keep running: the
		// single-instance mutex still works, only command forwarding is disabled.
		m_ipcServer.reset();
		return true;
	}

	m_ipcServer->SetEventHandler(static_cast<wxEvtHandler&>(*this));
	m_ipcServer->SetNotify(wxSOCKET_CONNECTION_FLAG);
	m_ipcServer->Notify(true);

	return true;
}

void CFileZillaApp::StopIPCServer()
{
	if (m_ipcServer) {
		m_ipcServer->Notify(false);
		m_ipcServer->Destroy();
		m_ipcServer.reset();
	}
}

bool CFileZillaApp::SendCommandLineToExistingInstance()
{
	wxIPV4address addr;
	addr.Hostname(_T("127.0.0.1"));
	addr.Service(kIpcPort);

	wxSocketClient client;
	client.SetTimeout(kIpcTimeoutSeconds);
	// Blocking connect: the peer is a local process, so this either succeeds in
	// microseconds or fails immediately (connection refused). The previous
	// non-blocking Connect()+WaitOnConnect() path returned false before the
	// loopback handshake completed, so forwarding never reached the main instance.
	if (!client.Connect(addr, true)) {
		return false;
	}

	std::string const payload = EncodeIpcCommandLine(argc, argv);
	unsigned char const header[4] = {
		static_cast<unsigned char>(payload.size() & 0xff),
		static_cast<unsigned char>((payload.size() >> 8) & 0xff),
		static_cast<unsigned char>((payload.size() >> 16) & 0xff),
		static_cast<unsigned char>((payload.size() >> 24) & 0xff),
	};

	client.SetFlags(wxSOCKET_BLOCK | wxSOCKET_WAITALL);
	client.Write(header, sizeof(header));
	if (client.LastCount() != sizeof(header)) {
		client.Close();
		return false;
	}
	if (!payload.empty()) {
		client.Write(payload.data(), static_cast<wxUint32>(payload.size()));
		if (client.LastCount() != payload.size()) {
			client.Close();
			return false;
		}
	}
	// wxSOCKET_WAITALL + blocking mode already waited until all bytes were written.
	client.Close();
	return true;
}

void CFileZillaApp::HandleForwardedCommandLine(std::vector<std::wstring> const& args)
{
	CMainFrame* frame = dynamic_cast<CMainFrame*>(GetTopWindow());
	if (!frame) {
		return;
	}

	if (frame->IsIconized()) {
		frame->Iconize(false);
	}
	frame->Show();
	frame->Raise();
	frame->RequestUserAttention(wxUSER_ATTENTION_INFO);

	// A forwarded command line with arguments opens a new tab in the running
	// instance; a bare relaunch (no arguments) only raises the window.
	if (!args.empty()) {
		frame->HandleForwardedCommandLine(args);
	}
}

void CFileZillaApp::OnSocketEvent(wxSocketEvent& event)
{
	if (event.GetSocketEvent() != wxSOCKET_CONNECTION || !m_ipcServer) {
		return;
	}

	wxSocketBase* client = m_ipcServer->Accept(false);
	if (!client) {
		return;
	}

	// The payload comes from a local process and is only a few bytes, so a short
	// blocking read with a timeout is safe and avoids partial-frame handling.
	client->SetTimeout(kIpcTimeoutSeconds);
	client->SetFlags(wxSOCKET_BLOCK | wxSOCKET_WAITALL);

	unsigned char header[4] = {};
	client->Read(header, sizeof(header));
	if (client->LastCount() == sizeof(header)) {
		uint32_t const len = uint32_t(header[0])
			| (uint32_t(header[1]) << 8)
			| (uint32_t(header[2]) << 16)
			| (uint32_t(header[3]) << 24);
		if (len <= kIpcMaxPayload) {
			std::string payload(len, '\0');
			bool ok = true;
			if (len > 0) {
				client->Read(&payload[0], len);
				ok = static_cast<size_t>(client->LastCount()) == static_cast<size_t>(len);
			}
			if (ok) {
				HandleForwardedCommandLine(DecodeIpcCommandLine(payload));
			}
		}
	}

	client->Close();
	client->Destroy();
}

#if defined(__MINGW32__)
extern "C" {
__declspec(dllexport) // This forces ld to not strip relocations so that ASLR can work on MSW.
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR, int nCmdShow)
{
	wxDISABLE_DEBUG_SUPPORT();
	return wxEntry(hInstance, hPrevInstance, NULL, nCmdShow);
}
}
#endif
