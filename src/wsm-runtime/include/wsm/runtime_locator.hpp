#pragma once
// WSM+ — finds a macOS runtime that is already installed, so WSM+ can use it instead of asking
// for another 45-minute setup.
//
// A runtime lives inside a WSM root:
//   <root>\runtime\reims-ctl\vms\<vm>\vm.toml   the runtime definition (one runtime per folder)
//   <root>\runtime\reims-ctl\vms\<vm>\disk.qcow2  its macOS disk
// WSM+ looks for roots WSM has used before (its own root.txt, WSM's root.txt, %WSM_ROOT%, the
// usual install folders, WSM's uninstall entry, and <drive>:\WSM on every fixed drive).
// Adopting one writes %LOCALAPPDATA%\WSMPlus\root.txt, which wsm::core::resolve_wsm_root reads
// before WSM's own pointer, so WSM+ then runs on that runtime. Nothing in it is moved or copied.
#include <string>
#include <vector>

namespace wsm::runtime {

struct RuntimeLocation {
    bool installed = false;   // vm.toml found: the folder holds a macOS runtime WSM can start
    // A WSM program folder: the runtime tools are there (reims-ctl, QEMU) or WSM's own programs.
    // Adopting one is useful without a macOS disk too: WSM+ can run its setup there.
    bool wsm_folder = false;
    bool running = false;     // a qemu.pid or qmp.sock is there: macOS is (or was) up
    std::string root;         // WSM root that holds the runtime
    std::string vm_dir;       // <root>\runtime\reims-ctl\vms\<vm>
    std::string problem;      // why the folder can't be used, for the user
};

// Every folder on this PC that looks like a WSM installation, best first (the current root
// first). Folders without a runtime are included so Settings can say "this one has no macOS".
std::vector<std::string> find_runtime_roots();

// Reads one folder. Never changes anything.
RuntimeLocation describe_runtime(const std::string& root);

// The first installed runtime among the candidates; installed is false when there is none.
RuntimeLocation locate_existing_runtime();

// Makes the runtime in `root` WSM+'s runtime. Fails when that folder holds no runtime.
bool adopt_runtime_root(const std::string& root, std::string& err);

// Fixes the parts of a copied or moved WSM folder that still name their old place. reims-ctl keeps
// each runtime's folder as a full path in runtime\config\reims-ctl\vms.toml, so after a copy to
// another drive it calls the runtime "broken" and macOS does not start. This points it at the
// folder the runtime now sits in, and creates <root>\logs (the daemon's log folder). Returns a line
// to log when something had to change, or an empty string when the folder was already right.
std::string repair_runtime_folder(const std::string& root);

// The runtime WSM+ was pointed at, or empty. This is what resolve_wsm_root uses.
std::string adopted_runtime_root();

} // namespace wsm::runtime
