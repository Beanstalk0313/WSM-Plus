#include "wsm/runtime_locator.hpp"
#include "wsm/paths.hpp"

#include <windows.h>
#include <shlobj.h>

#include <cctype>
#include <filesystem>
#include <iterator>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace wsm::runtime {

namespace {

// A path written by a person or a registry value: quotes, spaces and trailing separators go.
std::string trimmed(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '"')) ++start;
    if (start) s.erase(0, start);
    while (!s.empty() && (s.back() == '"' || s.back() == '\\' || s.back() == '/')) s.pop_back();
    return s;
}

std::string read_first_line(const fs::path& file) {
    std::ifstream f(file);
    std::string line;
    return std::getline(f, line) ? trimmed(line) : std::string();
}

std::string environment(const char* name) {
    char buf[32768]{};
    const DWORD n = GetEnvironmentVariableA(name, buf, sizeof(buf));
    return n > 0 && n < sizeof(buf) ? trimmed(std::string(buf, n)) : std::string();
}

std::string from_wide(const std::wstring& w) {
    if (w.empty()) return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), len, nullptr, nullptr);
    return out;
}

// What actually starts macOS: reims-ctl (it builds the QEMU command line) and the QEMU build it
// runs. A macOS disk without them cannot be started, and neither can a copy of wsmd.exe alone.
bool has_runtime_owner(const fs::path& root) {
    std::error_code ec;
    return fs::exists(root / "cache" / "cargo" / "bin" / "reims-ctl.exe", ec) && !ec;
}

bool has_qemu(const fs::path& root) {
    std::error_code ec;
    return fs::exists(root / "runtime" / "reims-ctl" / "qemu" / "current" / "bin" / "qemu-system-x86_64.exe", ec) && !ec;
}

bool has_wsm_programs(const fs::path& root) {
    std::error_code ec;
    return fs::exists(root / "bin" / "wsmd.exe", ec) && !ec;
}

// A folder WSM+ can start macOS from: the runtime owner and its QEMU are both there.
bool has_engine(const fs::path& root) { return has_runtime_owner(root) && has_qemu(root); }

// Why a folder cannot be used, in the words of what is missing.
std::string missing_engine(const fs::path& root) {
    std::error_code ec;
    if (has_runtime_owner(root) && !has_qemu(root))
        return "That folder has the program that starts macOS, but not the macOS engine (QEMU): "
               "runtime\\reims-ctl\\qemu\\current\\bin\\qemu-system-x86_64.exe is missing. Copy WSM's "
               "runtime\\reims-ctl\\qemu folder here, or choose the WSM installation folder.";
    if (has_wsm_programs(root) || fs::exists(root / "runtime" / "reims-ctl", ec))
        return "That folder has WSM's files, but not the program that starts macOS: "
               "cache\\cargo\\bin\\reims-ctl.exe is missing. Copy WSM's cache folder here (a copy of "
               "bin\\wsmd.exe alone does not do it), or choose the WSM installation folder.";
    return "That folder holds no WSM installation. Choose the WSM folder, the one with "
           "cache\\cargo\\bin\\reims-ctl.exe and runtime\\reims-ctl\\qemu.";
}

// The runtime definition: runtime\reims-ctl\vms\<vm>\vm.toml, for any runtime folder name.
bool has_runtime(const fs::path& root, std::string* vm_dir_out) {
    std::error_code ec;
    const fs::path vms = root / "runtime" / "reims-ctl" / "vms";
    if (!fs::is_directory(vms, ec) || ec) return false;
    for (const auto& entry : fs::directory_iterator(vms, ec)) {
        if (ec) return false;
        if (!entry.is_directory(ec) || ec) continue;
        if (!fs::exists(entry.path() / "vm.toml", ec) || ec) continue;
        if (vm_dir_out) *vm_dir_out = entry.path().string();
        return true;
    }
    return false;
}

void add_candidate(std::vector<std::string>& roots, std::vector<std::string>& seen, const std::string& candidate) {
    const std::string root = trimmed(candidate);
    if (root.empty()) return;
    std::string key = root;
    for (auto& c : key) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (c == '/') c = '\\';
    }
    for (const auto& k : seen) if (k == key) return;
    std::error_code ec;
    if (!fs::is_directory(root, ec) || ec) return;   // an empty or disconnected drive costs nothing
    seen.push_back(key);
    roots.push_back(root);
}

// Lower case, '/' as '\\', no trailing separators: two ways of writing one folder compare equal.
std::string normalised_path(std::string s) {
    for (auto& c : s) {
        if (c == '/') c = '\\';
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    while (!s.empty() && s.back() == '\\') s.pop_back();
    return s;
}

// reims-ctl's registry of runtimes. Each entry is `name = "x"` and `dir = '<full path>'`, and the
// path is where the runtime was when reims-ctl last wrote it: a copied or moved folder leaves it
// pointing at a folder that is gone, and every start then fails with "broken".
std::string repair_reims_registry(const fs::path& root) {
    const fs::path file = root / "runtime" / "config" / "reims-ctl" / "vms.toml";
    std::error_code ec;
    if (!fs::is_regular_file(file, ec) || ec) return {};
    std::string text;
    {
        std::ifstream in(file, std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    std::string out, vm_name, moved;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        const bool last = end == std::string::npos;
        std::string line = text.substr(pos, last ? std::string::npos : end - pos);
        pos = last ? text.size() : end + 1;
        const std::string ending = (!line.empty() && line.back() == '\r') ? "\r\n" : "\n";
        if (ending == "\r\n") line.pop_back();
        const auto eq = line.find('=');
        if (eq != std::string::npos) {
            std::string key = line.substr(0, eq);
            key.erase(0, key.find_first_not_of(" \t"));
            key.erase(key.find_last_not_of(" \t") + 1);
            const std::string value = trimmed(line.substr(eq + 1));
            if (key == "name") vm_name = value;
            else if (key == "dir" && !vm_name.empty()) {
                const fs::path here = root / "runtime" / "reims-ctl" / "vms" / vm_name;
                if (fs::exists(here / "vm.toml", ec) && !ec &&
                    normalised_path(value) != normalised_path(here.string())) {
                    const size_t first = line.find_first_not_of(" \t");
                    const std::string indent = first == std::string::npos ? std::string() : line.substr(0, first);
                    if (moved.empty()) moved = "reims-ctl knew this runtime as " + value + "; it is now " + here.string() + "\n";
                    line = indent + "dir = '" + here.string() + "'";
                }
            }
        }
        out += line + ending;
    }
    if (moved.empty()) return {};
    // Keep the old file once, so the change can be seen and undone.
    const fs::path backup = file.string() + ".wsmplus-before";
    if (!fs::exists(backup, ec)) fs::copy_file(file, backup, ec);
    std::ofstream write(file, std::ios::binary | std::ios::trunc);
    write << out;
    write.close();
    return moved;
}

// WSM's uninstall entry: InstallLocation names the folder setup installed into.
std::string uninstall_location(HKEY hive, const char* uninstall_key) {
    HKEY key = nullptr;
    if (RegOpenKeyExA(hive, uninstall_key, 0, KEY_READ, &key) != ERROR_SUCCESS) return {};
    std::string found;
    for (DWORD index = 0; found.empty(); ++index) {
        char name[512]{};
        DWORD name_len = sizeof(name);
        if (RegEnumKeyExA(key, index, name, &name_len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        HKEY sub = nullptr;
        if (RegOpenKeyExA(key, name, 0, KEY_READ, &sub) != ERROR_SUCCESS) continue;
        auto value = [&](const char* value_name) {
            char data[32768]{};
            DWORD size = sizeof(data), type = 0;
            return RegQueryValueExA(sub, value_name, nullptr, &type, reinterpret_cast<BYTE*>(data), &size) == ERROR_SUCCESS &&
                   (type == REG_SZ || type == REG_EXPAND_SZ) ? trimmed(data) : std::string();
        };
        const std::string display = value("DisplayName");
        if (display.find("WSM") != std::string::npos) found = value("InstallLocation");
        RegCloseKey(sub);
    }
    RegCloseKey(key);
    return found;
}

} // namespace

std::vector<std::string> find_runtime_roots() {
    std::vector<std::string> roots, seen;
    // The runtime WSM+ already uses comes first, so "find" never points at another copy.
    add_candidate(roots, seen, wsm::core::resolve_wsm_root());
    add_candidate(roots, seen, environment("WSM_ROOT"));
    char local_app[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, local_app))) {
        const fs::path base(local_app);
        add_candidate(roots, seen, read_first_line(base / "WSMPlus" / "root.txt"));
        add_candidate(roots, seen, read_first_line(base / "WSM" / "root.txt"));
        // WSM's own setup installs to %LOCALAPPDATA%\Programs\WSM (packaging\wsm-setup.iss).
        add_candidate(roots, seen, (base / "Programs" / "WSM").string());
        add_candidate(roots, seen, (base / "Programs" / "WSMPlus").string());
        add_candidate(roots, seen, (base / "WSM").string());
        add_candidate(roots, seen, (base / "WSM").string() + "\\root");
    }
    add_candidate(roots, seen, environment("ProgramFiles") + "\\WSM");
    add_candidate(roots, seen, environment("ProgramFiles(x86)") + "\\WSM");
    add_candidate(roots, seen, environment("ProgramData") + "\\WSM");
    add_candidate(roots, seen, uninstall_location(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall"));
    add_candidate(roots, seen, uninstall_location(HKEY_CURRENT_USER, "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall"));
    // A portable copy: next to this program, and at the root of every drive with one.
    wchar_t exe[32768]{};
    if (GetModuleFileNameW(nullptr, exe, 32768) > 0) {
        const fs::path beside = fs::path(exe).parent_path() / "WSM";
        add_candidate(roots, seen, from_wide(beside.wstring()));
    }
    const DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; ++i)
        if (drives & (1u << i)) add_candidate(roots, seen, std::string(1, static_cast<char>('A' + i)) + ":\\WSM");
    return roots;
}

RuntimeLocation describe_runtime(const std::string& root) {
    RuntimeLocation r;
    r.root = trimmed(root);
    if (r.root.empty()) { r.problem = "No WSM folder was chosen."; return r; }
    std::error_code ec;
    // A person can pick <WSM folder>\runtime by mistake: the WSM folder is its parent. Only when
    // that parent really has the engine, so a storage folder (vms, installers, tmp) is unchanged.
    if (!has_engine(r.root) && fs::path(r.root).filename() == "runtime" &&
        has_engine(fs::path(r.root).parent_path())) {
        r.root = fs::path(r.root).parent_path().string();
    }
    r.wsm_folder = has_engine(r.root);
    std::string vm_dir;
    r.installed = has_runtime(r.root, &vm_dir);
    r.vm_dir = vm_dir;
    if (!r.wsm_folder) {
        r.problem = missing_engine(r.root);
        return r;
    }
    if (!r.installed) {
        r.problem = "WSM is installed there, but macOS is not set up yet.";
        return r;
    }
    r.running = fs::exists(fs::path(vm_dir) / "qemu.pid", ec) && !ec;
    if (!r.running) r.running = fs::exists(fs::path(vm_dir) / "qmp.sock", ec) && !ec;
    return r;
}

RuntimeLocation locate_existing_runtime() {
    const auto roots = find_runtime_roots();
    RuntimeLocation program_folder;   // a WSM folder whose macOS was never set up
    for (const auto& root : roots) {
        auto location = describe_runtime(root);
        if (location.installed && location.wsm_folder) {
            location.problem.clear();
            return location;
        }
        if (!program_folder.wsm_folder && location.wsm_folder) program_folder = location;
    }
    // WSM is there but has no macOS: still useful, because setup can run in that folder.
    if (program_folder.wsm_folder) return program_folder;
    // No folder is named here: the user never picked one, and the folder that was checked last
    // says nothing useful about why there is no runtime.
    RuntimeLocation none;
    none.problem = roots.empty() ? "No WSM folders were found on this PC."
                                 : "No WSM runtime was found in the " + std::to_string(roots.size()) +
                                       " WSM folders on this PC. Choose the folder yourself.";
    return none;
}

std::string repair_runtime_folder(const std::string& root) {
    std::error_code ec;
    fs::create_directories(fs::path(root) / "logs", ec);   // runtime.log, window-stream.log
    return repair_reims_registry(root);
}

bool adopt_runtime_root(const std::string& root, std::string& err) {
    const auto location = describe_runtime(root);
    // The tools decide: without reims-ctl (or WSM's programs) nothing can be started there.
    if (!location.wsm_folder) { err = location.problem; return false; }
    // A folder that was copied or moved carries the old place in reims-ctl's registry: point it at
    // this one now, so macOS starts without the user editing files by hand.
    repair_runtime_folder(location.root);
    if (!wsm::core::save_wsmplus_root(location.root)) {
        err = "WSM+ couldn't save the runtime location.";
        return false;
    }
    return true;
}

std::string adopted_runtime_root() {
    char local_app[MAX_PATH]{};
    if (FAILED(SHGetFolderPathA(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, local_app))) return {};
    return read_first_line(fs::path(local_app) / "WSMPlus" / "root.txt");
}

} // namespace wsm::runtime
