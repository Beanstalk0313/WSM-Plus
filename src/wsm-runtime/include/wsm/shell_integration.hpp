#pragma once
#include <filesystem>
#include <string>

namespace wsm::runtime {

// Extracts the highest-resolution PNG chunk (ic10/ic09/ic08/ic07) from an Apple .icns file
// and writes a valid Windows .ico file (PNG-in-ICO format supported since Windows Vista).
bool convert_icns_to_ico(const std::string& icns_path, const std::string& ico_out_path);

// Adds an installed Mac app to the Start menu (top level) and the Desktop with its own icon and
// taskbar identity. The shortcuts run wsmlaunch.exe <bundle_id>, which wakes the runtime if needed.
// WSM+ Settings can switch off either shortcut (see below); a shortcut that already exists is
// left as it is.
bool create_app_start_menu_shortcut(const std::string& app_name,
                                    const std::string& bundle_id,
                                    const std::string& ico_path,
                                    std::string& out_lnk_path);

// The same, with each shortcut chosen by the caller. A shortcut that already exists is skipped.
// An empty folder means "don't create that shortcut".
bool create_app_shortcuts_with(const std::string& app_name,
                               const std::string& bundle_id,
                               const std::string& ico_path,
                               const std::filesystem::path& programs,
                               const std::filesystem::path& desktop,
                               std::string& out_lnk_path,
                               bool start_menu,
                               bool desktop_shortcut);

// Settings > "Group Mac apps in a Start menu folder" (#183): runtime\config\start-menu-folder
// puts new shortcuts in Programs\WSM Apps instead of the top level.
inline constexpr const wchar_t* kStartMenuFolder = L"WSM Apps";
bool start_menu_folder_enabled();

// WSM+ Settings > Runtime > "Start menu entry" and "Desktop shortcut". Each marker file
// (runtime\config\no-start-menu-shortcut, no-desktop-shortcut) switches its shortcut off for
// new Mac apps; no marker means on, so an existing runtime keeps WSM's behaviour.
bool start_menu_shortcuts_enabled();
bool desktop_shortcuts_enabled();
// Saves both switches; false when a marker file can't be written or removed.
bool set_shortcut_settings(bool start_menu, bool desktop);

// WSM+ Settings > "Hide the Windows taskbar": Windows' own auto-hide for the taskbar. The state
// read back is Windows' (Settings > Personalisation > Taskbar), not a WSM+ marker file, so the
// switch shows what the taskbar really does.
bool windows_taskbar_autohide();
// False when the taskbar window is not found or the state does not change.
bool set_windows_taskbar_autohide(bool on);

// WSM+ Settings > "Mac menu bar at the top": keeps a strip at the top of the primary screen
// free for the Mac menu bar, so maximised Windows windows stop below the bar instead of going
// under it. height_px = 0 gives the space back. True when Windows took the request; a request
// that fails leaves the screen as it was.
bool reserve_screen_top(int height_px);

// Registers HKCU\Software\Classes file associations for .dmg, .pkg, and .app
// so double-clicking them in Windows Explorer invokes `wsm.exe open "%1"` (no admin required).
// Removes the Start menu and Desktop shortcuts of an app.
void remove_app_shortcuts(const std::string& app_name, const std::string& bundle_id);

bool register_windows_shell_associations(const std::string& wsm_exe_path, std::string& err);

} // namespace wsm::runtime
