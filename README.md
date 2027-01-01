# TabFTP

based on FileZilla Client

### Introduction

TabFTP Client is a fast, reliable cross-platform FTP, FTPS, and SFTP client featuring rich functionality and an intuitive graphical user interface. Built upon the renowned open-source FileZilla Client, it inherits all core capabilities of FileZilla while introducing a deep architectural enhancement to the multi-tab interface—specifically engineered for efficient multi-site workflow management.

### Features

1. **One-to-Many Tab Architecture**  
   Global shared local file browser on the left (unified workspace for all tabs); independent remote server sessions in right-side tabs. Switching tabs updates only the remote view while preserving the local workspace context—dramatically streamlining multi-server operations.

2. **Enforced Single-Instance Operation**  
   Launch detection prevents duplicate instances. New connection requests (command line, `.fzs` files, shortcuts) are routed via IPC to the main window and opened in a new remote tab—eliminating redundant windows and optimizing system resources.

3. **Intelligent Tab Management**  
   Drag-and-drop tab reordering, keyboard shortcuts (Ctrl+T/W/Tab), context menu (reconnect/copy connection/open in new tab), status indicators. Session data auto-saved on exit with optional restore on startup.

4. **Batch Upload to All Remote Sites**  
   Context menu item "Upload to All Remote Sites" appears in local file list when ≥1 remote site is connected. Uploads selected items to current directory of every active remote tab with real-time progress tracking, fault-tolerant execution (skips failures without halting), and post-upload summary report (success/failure counts). Configurable serial or parallel transfer mode.

5. **Unified Transfer Queue**  
   Centralized queue displays all transfers across tabs with clear source-tab labeling. Full control: pause/resume/cancel individual or all tasks. Upload/download logic precisely bound to the active remote tab.

6. **Precise State Isolation & Sharing**  
   Local path, selection state, and panel layout shared globally; each remote tab independently maintains connection details, directory path, browsing history, and session state—ensuring continuity without cross-tab interference.

7. **Remote-to-Remote Transfer**  
   The first remote tab is automatically mapped to the left local panel, enabling direct drag-and-drop file transfers between remote server tabs. The system intelligently mediates transfers via a temporary local cache—eliminating manual download-upload cycles and accelerating cross-server file migration.

8. **100% Native Feature Retention**  
   Fully preserves all original FileZilla capabilities: Site Manager, bookmarks, synchronized browsing, FTP/FTPS/SFTP protocols, transfer queue, log windows, and more—zero feature loss, zero learning curve for existing users.

### Reliability & Performance Improvements

* **Robust single-instance command forwarding (IPC)** — the command line of a newly launched instance is forwarded as a length-prefixed, NUL-separated UTF-8 argv frame over `127.0.0.1:14148`, so site names containing spaces/quotes work (`--site=My Site`), partial reads/writes can no longer corrupt or drop requests, and a bare relaunch only raises the existing window instead of opening an empty tab.
* **No more startup failure on port conflict** — if port 14148 is already used by an unrelated program, TabFTP keeps starting (forwarding disabled) and a failed forward falls back to a second instance instead of exiting silently.
* **Per-request remote tab** — every forwarded `--site/-c`, `--local/-a`, `--logontype/-l`, `--site-manager/-s` or URL request opens its own remote tab and applies local-directory/site/URL options to that new tab's context.
* **Window activation** — forwarded requests restore (un-iconize), show, raise and request attention for the running window.

### Build from source

**Linux** (tested on Linux Mint 22.3 / Ubuntu 24.04):

* Dependencies: `build-essential autoconf automake libtool pkg-config gettext`
  `wx3.2-headers libwxgtk3.2-dev` (wxWidgets ≥ 3.2.1), **libfilezilla ≥ 0.51.1** (build from source if your distro ships an older one),
  `libgnutls28-dev nettle-dev libboost-regex-dev libsqlite3-dev libpugixml-dev libdbus-1-dev libgtk-3-dev libnotify-dev`
* Build and package:
  ```bash
  export PKG_CONFIG_PATH=/usr/local/lib/pkgconfig:$PKG_CONFIG_PATH   # if libfilezilla is installed in /usr/local
  ./configure
  make -j$(nproc)
  ./build_full_packages.sh   # produces dist/TabFTP-<ver>-x86_64.AppImage and dist/tabftp_<ver>_amd64.deb
  ```
  (or `./build_deb.sh` / `./build_appimage.sh` individually; `appimagetool` is downloaded on first run;
  RPM is built only when `rpmbuild` is installed.)

**Windows**: use `build-msys2.bat` with MSYS2/MinGW64 (installs the required packages via pacman and runs configure + make),
or build `src/FileZilla.sln` with Visual Studio 2022 + NSIS. See `WINDOWS_BUILD_GUIDE.md` for details and `Dependencies.props`.

> 📌 Note: For complete documentation of original FileZilla features, please refer to the `readme_filezilla` file included in the project distribution.

<img width="1763" height="1243" alt="屏幕截图 2026-02-05 221018" src="https://github.com/user-attachments/assets/e2f456d8-2bc1-4c38-9263-a3aeb3d77ff2" />
