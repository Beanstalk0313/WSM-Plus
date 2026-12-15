# WSM+ (Windows Subsystem for macOS Plus)

WSM+ is a fork of **WSM** by mxhm11cr. It keeps WSM's engine and adds desktop-level options.

- Upstream: https://github.com/mxhm11cr/WSM
- Base version: **WSM 0.2.7** (source release `WSM-0.2.7-source.zip`, commit `06f0a5f71a079054ab63daaa3201e6a33c93bef9`)
- License: **Apache License 2.0** (unchanged; see `LICENSE` and `NOTICE`). Every modified file
  carries a `WSM+` comment that points here.

This document is the **change list**. It describes every WSM+ change on top of WSM 0.2.7 so the
same changes can be re-applied to a newer WSM quickly. The same changes are in
[wsplus/wsplus-0.2.7.patch](wsplus/wsplus-0.2.7.patch), which `git apply` accepts against a
pristine 0.2.7 tree.

## Updating WSM+ to a newer WSM

1. Download the source zip of the new WSM version and unpack it into an empty folder.
2. Try the patch first: `git apply -3 wsplus/wsplus-0.2.7.patch`.
   With `-3` git merges each hunk and leaves only real conflicts.
3. If a hunk conflicts, open the file at the anchors named in the change list below and make the
   change by hand. The list gives the function, the constant and the API name for each one.
4. Build with WSM's own steps (`CMakeLists.txt`, `packaging/build-release.ps1`). WSM+ adds no
   dependency: only `windows.h`, `shlobj.h` and the standard library are used.
5. Test the three features (section "Checks after an update").

## Change list: WSM 0.2.7 -> WSM+

### 1. Settings: switch off new Desktop shortcuts and Start menu entries

Files: `src/wsm-runtime/include/wsm/shell_integration.hpp`, `src/wsm-runtime/src/shell_integration.cpp`

- New marker files in `<WSM root>\runtime\config\`:
  `no-desktop-shortcut` and `no-start-menu-shortcut`. The file exists = that shortcut is off.
  No file = on, so an existing runtime keeps WSM's behaviour.
- New functions: `start_menu_shortcuts_enabled()`, `desktop_shortcuts_enabled()`,
  `set_shortcut_settings(bool start_menu, bool desktop)`.
- New function `create_app_shortcuts_with(...)` takes both folders and two switches. An empty
  folder means "do not create that shortcut"; `create_app_shortcuts_in(...)` keeps its old
  signature and calls it with both switches on (the tests use that one).
- `create_app_start_menu_shortcut(...)` reads the two switches and passes empty folders for the
  switched-off shortcut.
- New helper `ensure_link(...)`: a shortcut that already exists is left alone (the user may have
  renamed or moved it). A name that belongs to another program is still never touched.
- Effect: only **new** Mac apps are affected. Existing shortcuts stay until
  `wsm relink-shortcuts`, which also respects the switches.

### 2. Find and use an already-installed macOS runtime

Files: `src/wsm-core/include/wsm/paths.hpp`, `src/wsm-runtime/include/wsm/runtime_locator.hpp` (new),
`src/wsm-runtime/src/runtime_locator.cpp` (new), `src/wsm-runtime/CMakeLists.txt`,
`src/wsm-runtime/src/wsmd.cpp`

- `resolve_wsm_root()` (paths.hpp) has a new step **1b**: it reads
  `%LOCALAPPDATA%\WSMPlus\root.txt` before WSM's own `%LOCALAPPDATA%\WSM\root.txt`. `%WSM_ROOT%`
  still wins over both. New helper `save_wsmplus_root()` writes that file.
- New `runtime_locator.hpp/.cpp`:
  - `find_runtime_roots()`: candidate WSM roots, in order: the current root, `%WSM_ROOT%`,
    `%LOCALAPPDATA%\WSMPlus\root.txt`, `%LOCALAPPDATA%\WSM\root.txt`,
    `%LOCALAPPDATA%\Programs\WSM` (WSM's own setup folder), `%LOCALAPPDATA%\Programs\WSMPlus`,
    `%LOCALAPPDATA%\WSM`, `%ProgramFiles%\WSM`, `%ProgramFiles(x86)%\WSM`, `%ProgramData%\WSM`,
    WSM's uninstall entry (`InstallLocation`), `<folder of the exe>\WSM`, and `<drive>:\WSM` on
    every drive. `locate_existing_runtime()` names no folder when it finds nothing, so the user
    never sees "that folder" for a folder they did not choose.
  - `describe_runtime(root)`: a macOS runtime is installed when
    `<root>\runtime\reims-ctl\vms\<vm>\vm.toml` exists (any runtime folder name). A folder is a
    **WSM folder** only when it has **both** parts that start macOS:
    `cache\cargo\bin\reims-ctl.exe` and
    `runtime\reims-ctl\qemu\current\bin\qemu-system-x86_64.exe`. A macOS disk without them cannot
    be started, so such a folder is refused, and `missing_engine()` names the part that is absent
    (a copy of `bin\wsmd.exe` alone is not enough). Picking `<WSM folder>\runtime` is corrected to
    its parent when the parent has the engine. Also reports whether a runtime is running
    (`qemu.pid` or `qmp.sock`).
  - `locate_existing_runtime()`: the first installed runtime in a WSM folder; with none, the first
    WSM folder (so setup can run with that folder's tools); with neither, a message that names no
    folder.
  - `repair_runtime_folder(root)`: reims-ctl keeps each runtime's folder as a **full path** in
    `runtime\config\reims-ctl\vms.toml`. A WSM folder that was copied or moved to another drive
    therefore left that entry naming the old folder, and reims-ctl then called the runtime
    "broken" (`read D:\...\vm.toml: The system cannot find the path specified`) so macOS never
    started. This writes the folder the runtime now sits in (backup:
    `vms.toml.wsmplus-before`), and creates `<root>\logs`, the folder the daemon writes
    `runtime.log` and `window-stream.log` to. Runs at every `wsmd` start and on adoption.
  - `adopt_runtime_root(root, err)`: accepts a WSM folder, repairs it as above, then
    `save_wsmplus_root()`. Nothing is copied, moved or deleted.
- `wsmd.cpp` endpoints (inserted before `/api/settings/resources`):
  - `GET /api/settings/runtime-location` -> current root, whether a runtime is installed, whether
    it was adopted, and the candidate list.
  - `POST /api/settings/runtime-location` with body `scan` (find the first installed runtime) or a
    folder path (use that one). Answers `restart:true`: `wsmd` keeps the root it started with.
- The setup wizard (`src/wsm-manager/setup.js`, step 2 "Runtime") adds the button **Use the WSM
  runtime already on this PC** (same `scan` endpoint) and a text field with **Use this folder**,
  which sends the typed folder to the same endpoint. A folder WSM+ does not know (portable copy,
  moved runtime) can be chosen that way. A hint above the field says which folder to pick (the
  one holding `bin\wsmd.exe` or `runtime\reims-ctl`). A folder that WSM+ cannot use is refused with
  the reason. After a folder is accepted, **Continue** is disabled and says **Close WSM+ and open it
  again**, because the running `wsmd` keeps the root it started with; going on would run setup in
  the old folder.

### 6. The setup plan reports the real free space

File: `src/wsm-runtime/src/provisioner.cpp`

`plan()` measured free space with `GetDiskFreeSpaceExW(<root>\runtime\reims-ctl)`. That folder does
not exist before the first setup, and the call fails on a missing path, so the plan showed **0 GB
free** on a drive with a terabyte of room. New helper `free_bytes_at()` walks up to the nearest
folder that exists and measures that drive; `runtime_free_bytes()` uses it too, and still reports
"unknown" instead of "full" when the drive cannot be measured.

### 3. Full macOS desktop in one window, windowed or full screen

Files: `src/wsm-runtime/include/wsm/window_streamer.hpp`, `src/wsm-runtime/src/window_streamer.cpp`,
`src/wsm-runtime/src/wsmd.cpp`

The desktop is a **pseudo window** on the streamer's existing pipeline: QEMU's VNC framebuffer,
screendumps as fallback, and `input-send-event` for input. No new capture path.

- New constant `kDesktopWid = 0xFFFFFF02u` (beside `kMenuBarWid`).
- New public API: `open_desktop(bool fullscreen, std::string&)`, `close_desktop()`,
  `desktop_open()`, `desktop_fullscreen()`.
- `apply_window_list()`: while the desktop is open, the list is replaced by one entry that covers
  the whole Mac screen. Per-app windows are therefore not shown beside the desktop; their Mac
  windows show inside it.
- `sync_host_window()`: creates the desktop window at the top left with the size of the Mac screen
  (points; the compositor applies the UI scale) and asks for full screen when asked.
- `hit_caption()`: returns 0 for the desktop, so every point goes to macOS (no Windows drag area
  over the Mac menu bar).
- `on_mouse_button()`, `on_scroll()`: no window-raise for the desktop.
- `on_window_action()`: Windows' close button closes the desktop, not macOS.
- `fit_offscreen_windows()`: skips the desktop window.
- `wsmd.cpp` endpoints:
  - `GET /api/desktop` -> `{"open":bool,"fullscreen":bool}`
  - `POST /api/desktop/open` with body `windowed` or `fullscreen` (wakes the runtime first)
  - `POST /api/desktop/close`

### 4. Where WSM+ finds its own page

Files: `src/wsm-core/include/wsm/paths.hpp`, `src/wsm-runtime/src/wsmd.cpp`

Without this, a Visual Studio build showed a black window with **Setup not found**.

- `resolve_wsm_root()` step 3 looks **six** folders up from the program, not four. A Visual Studio
  build puts the programs at `<root>\build\native\bin\Release`, five folders below the source
  root; with four, the root fell back to `%LOCALAPPDATA%\WSM`, which has no `ui` folder.
- `wsmd.cpp` (`ui_dir`, just after the root is resolved) finds the page next to the program first:
  `<exe dir>\ui`, then `src\wsm-manager` or `ui` up to seven folders above the program; only then
  `wsm_root\src\wsm-manager` and `wsm_root\ui`. The page therefore belongs to this build, even
  when Settings points WSM+ at another WSM installation's runtime (change 2).

### 5. Manager interface (the settings panel)

Files: `src/wsm-manager/index.html`, `src/wsm-manager/app.js`

- Runtime group, after "Start menu folder": **Desktop shortcut** (`#desktop-shortcut-toggle`) and
  **Start menu entry** (`#start-menu-shortcut-toggle`) switches, plus **Mac desktop** with
  `#desktop-windowed`, `#desktop-fullscreen` and `#desktop-close`, **Hide the Windows taskbar**
  (`#windows-taskbar-toggle`), **Mac menu bar at the top** (`#mac-menu-bar-toggle`), plus
  **Existing macOS runtime** with `#runtime-location-find` and the note `#runtime-location-note`.
- `app.js`: `refreshShortcutSettings()`, the two toggle handlers, `refreshDesktop()`,
  `openDesktop()`, `refreshRuntimeLocation()` and the Find handler. `setSettings(true)` refreshes
  all three new groups.

### 7. Pinned Mac menu bar at the top of the screen

Files: `src/wsm-runtime/include/wsm/window_streamer.hpp`, `src/wsm-runtime/src/window_streamer.cpp`,
`src/wsm-runtime/src/wsmd.cpp`, `src/wsm-manager/index.html`, `src/wsm-manager/app.js`

WSM shows an app's menu bar only while the mouse is in the strip above that app's window
(`menubar_loop`, issue #141 logic). WSM+ adds a switch that keeps the bar at the top edge of the
Windows screen instead: the "hybrid" look, with the Mac menus one click away above any window.

- `WindowStreamer::set_pinned_menubar()` writes `runtime\config\mac-menu-bar`; the constructor
  reads it, so the setting survives a restart of WSM+.
- `menubar_loop()`: with the switch on, the app is the focused WSM window, or the app whose bar is
  already up, or the frontmost Mac app. With no Mac window open at all the bar stays up anyway
  (`GuestWin no_app`): it is cut live from the runtime's screen, so it shows Finder's menus, as a
  Mac does. The bar is the whole Mac bar: `show_bar()` is given crop x 0 in pinned mode, so the
  picture runs from the Apple menu to the status icons. It is placed at the top of the primary
  monitor (`MONITORINFO.rcMonitor`, so a taskbar at the top stays usable), as wide as that monitor
  in points (at most `screen_w_`, so it fills the screen at any scaling), and it stays up. The menu
  windows (`menubar_child`) follow it, so a click opens the real Mac menu under it. On hover the
  bar is still the app's menus only.
- `shell_integration.cpp` `reserve_screen_top()`: an AppBar (`SHAppBarMessage` `ABM_NEW`,
  `ABM_QUERYPOS`, `ABM_SETPOS`, `ABM_REMOVE`) claims a strip as tall as the bar at the top of the
  primary screen, so Windows shrinks the work area and a maximised Windows window stops below the
  bar instead of covering it. The loop claims it before taking `mu_` (`menubar_px_h_`), because a
  settings change makes Windows broadcast messages, and releases it whenever the switch is off,
  the Mac desktop is open, or WSM+ stops. Only the menu bar thread touches the AppBar.
- It hides while the Mac desktop window is open, because that window already shows the real bar.
- `wsmd.cpp`: `GET` and `POST /api/settings/mac-menu-bar` (`on` / `off`, JSON `enabled`).
- Manager: **Mac menu bar at the top** row (`#mac-menu-bar-toggle`), `refreshMacMenuBar()`.

### 8. Desktop picture left to the user, and a Windows taskbar switch

Files: `src/wsm-runtime/src/window_streamer.cpp`, `src/wsm-runtime/src/shell_integration.cpp`,
`src/wsm-runtime/src/wsmd.cpp`, `src/wsm-manager/index.html`, `src/wsm-manager/app.js`

- `window_streamer.cpp`: WSM set the runtime's desktop picture to a flat dark image
  (`~/Library/Application Support/WSM/backdrop.png`) at every session start, so no wallpaper was
  ever visible. WSM+ no longer sets it. A runtime that still shows that image gets the first
  built-in wallpaper in `/System/Library/Desktop Pictures` back.
- `shell_integration.cpp`: `windows_taskbar_autohide()` and `set_windows_taskbar_autohide()` use
  `SHAppBarMessage` (`ABM_GETSTATE`, `ABM_SETSTATE`) on `Shell_TrayWnd` and on every
  `Shell_SecondaryTrayWnd`. This is Windows' own "Automatically hide the taskbar": nothing is
  stored on the WSM+ side, and the switch also shows a change made in Windows.
- `wsmd.cpp`: `GET` and `POST /api/settings/windows-taskbar` (`on` / `off`, JSON `enabled`).
- Manager: **Hide the Windows taskbar** row (`#windows-taskbar-toggle`), `refreshWindowsTaskbar()`,
  refreshed by `setSettings(true)`.

### 9. Mac screen size reaches macOS

Files: `src/wsm-runtime/src/runtime_host.cpp`, `src/wsm-runtime/src/wsmd.cpp`,
`src/wsm-runtime/src/window_streamer.cpp`, `src/wsm-runtime/include/wsm/window_streamer.hpp`,
`src/wsm-manager/app.js`

A size chosen in Settings stayed at 1920 × 1080 inside macOS, which also kept the pinned menu bar
short of the right edge of a 2560 × 1440 screen.

- `RuntimeHost::set_display_resolution()` now sets the two places separately (`--resolution` and
  `--env REIMS_VGPU_HEADLESS_MODE=<w>x<h>`), reads both back, and writes whichever one reims-ctl
  did not save straight into `vm.toml` (`set_vm_toml_value()`, every other line untouched). The
  result goes to `logs\runtime.log` as `Mac screen size <w>x<h> saved` or `NOT saved`.
- `WindowStreamer::guest_screen()` returns the size macOS reports (its screen in points).
- `GET /api/settings/display` adds `mac_width` / `mac_height`; the Settings note says what macOS
  is using and asks for a restart when it does not match the saved size.

## Checks after an update

1. Settings shows both switches. A new Mac app gets only the shortcut that is on.
2. **Find** in Settings shows the runtime WSM+ uses; on a PC with WSM already installed it reports
   that runtime instead of asking for setup.
3. **Mac desktop > Windowed** shows the whole macOS screen. F11 (or the window's green button)
   goes full screen, Escape comes back. **Close** returns to per-app windows.
5. **Hide the Windows taskbar** turns Windows' own auto-hide on and off. The switch shows Windows'
   real state, so it also follows a change made in Windows' taskbar settings.
6. **Mac menu bar at the top**: with it on, the whole Mac menu bar of the frontmost Mac app spans
   the top of the screen above Windows apps, from the Apple menu to the status icons. A click opens
   the real Mac menu. It stays when every Mac window is closed. A maximised Windows window stops
   below it. With the switch off, the top strip comes back. The right end is only short of the
   edge when macOS' screen is narrower than the PC screen (see check 7).
7. **Mac screen size**: Settings says what macOS is using. After choosing 2560 × 1440 and
   restarting macOS, macOS is 2560 × 1440 and the pinned bar reaches the right edge of a
   2560 × 1440 screen. `logs\runtime.log` ends with `Mac screen size 2560x1440 saved`.
4. `wsm relink-shortcuts` still works, and no Mac app shortcut for another program is touched.

## Known limits of this first build

- The desktop window shows what the Mac screen shows. Windows of Mac apps are streamed session-wide
  and appear inside it, but they are not separate Windows windows while the desktop is open.
- Changing the runtime location needs a restart of WSM+ (the daemon keeps its own root).
- Nothing here was built or run yet: this tree is source only, for a Windows build.
