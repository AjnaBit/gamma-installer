#include "gamma/ui/wizard.hpp"

#include "gamma/distro/adapter.hpp"
#include "gamma/install/bootstrap.hpp"
#include "gamma/install/finalize.hpp"
#include "gamma/install/adaptive.hpp"
#include "gamma/runtime/detector.hpp"
#include "gamma/source/source.hpp"

#include <array>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/sysmacros.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace gamma::ui {
namespace fs = std::filesystem;
namespace {

constexpr const char* purple = "\033[95m";
constexpr const char* cyan = "\033[96m";
constexpr const char* reset = "\033[0m";

bool colorEnabled() {
    return isatty(STDOUT_FILENO) && std::getenv("NO_COLOR") == nullptr;
}

void heading() {
    const bool color = colorEnabled();
    if (color) std::cout << purple;
    std::cout
        << "   ____    _    __  __ __  __    _\n"
        << "  / ___|  / \\  |  \\/  |  \\/  |  / \\n"
        << " | |  _  / _ \\ | |\\/| | |\\/| | / _ \\n"
        << " | |_| / ___ \\| |  | | |  | |/ ___ \\n"
        << "  \\____/_/   \\_\\_|  |_|_|  |_/_/   \\_\\n";
    if (color) std::cout << reset << cyan;
    std::cout << "\n              GAMMA INSTALLER\n"
              << "          One Core. Every Distro.\n";
    if (color) std::cout << reset;
    std::cout << "  Universal Linux bootstrap · v1.0.0\n"
              << "  -------------------------------------\n\n";
}

std::string ask(const std::string& prompt) {
    std::cout << prompt << std::flush;
    std::string value;
    std::getline(std::cin, value);
    return value;
}

bool commandAvailable(const std::string& name) {
    const char* path = std::getenv("PATH");
    if (!path) return false;
    std::istringstream paths(path);
    std::string directory;
    while (std::getline(paths, directory, ':')) {
        if (directory.empty()) directory = ".";
        if (access((fs::path(directory) / name).c_str(), X_OK) == 0) return true;
    }
    return false;
}

bool runProgram(const std::vector<std::string>& arguments) {
    if (arguments.empty()) return false;
    const pid_t child = fork();
    if (child < 0) {
        std::cerr << "Cannot fork process: " << errno << '\n';
        return false;
    }
    if (child == 0) {
        std::vector<char*> argv;
        argv.reserve(arguments.size() + 1);
        for (const auto& item : arguments)
            argv.push_back(const_cast<char*>(item.c_str()));
        argv.push_back(nullptr);
        execvp(argv.front(), argv.data());
        std::cerr << "Cannot execute " << arguments.front()
                  << ": " << errno << '\n';
        _exit(errno == ENOENT ? 127 : 126);
    }
    int status = 0;
    while (waitpid(child, &status, 0) < 0) {
        if (errno == EINTR) continue;
        std::cerr << "waitpid failed: " << errno << '\n';
        return false;
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

void showRuntime() {
    const gamma::LinuxRuntimeProbe runtimeProbe;
    const auto runtime = gamma::detectRuntime(runtimeProbe);
    const gamma::LinuxSourceProbe sourceProbe;
    const auto distro = gamma::identifyDistribution(sourceProbe, "/");

    std::cout << "Runtime: " << gamma::toString(runtime.kind)
              << " (" << runtime.confidence << "% confidence)\n";
    for (const auto& evidence : runtime.evidence)
        std::cout << "  - " << evidence << '\n';

    std::cout << "Live host distribution: " << gamma::toString(distro.distribution)
              << " (" << distro.confidence << "% confidence)\n";
    for (const auto& evidence : distro.evidence)
        std::cout << "  - " << evidence << '\n';

    std::cout << "Architecture: ";
    struct utsname info {};
    if (uname(&info) == 0) std::cout << info.machine << '\n';
    else std::cout << "unknown\n";
}

void inspectSource() {
    const std::string path = ask("ISO file or mounted media directory: ");
    if (path.empty()) return;
    const gamma::LinuxSourceProbe probe;
    const auto result = gamma::inspectSource(probe, path);
    std::cout << "\nSource: " << result.path
              << "\nType: " << gamma::toString(result.kind)
              << "\nRecognized: " << (result.valid ? "yes" : "no") << '\n';
    if (!result.format.empty()) std::cout << "Format: " << result.format << '\n';
    for (const auto& evidence : result.evidence)
        std::cout << "  - " << evidence << '\n';
    if (result.valid && result.kind == gamma::SourceKind::IsoImage) {
        std::cout << "Note: ISO 9660 was detected. This does not yet prove that "
                     "the image is a supported package repository or install source.\n";
    }
}

void openCfdisk() {
    if (geteuid() != 0) {
        std::cout << "Disk editing requires root. Start Gamma Installer with sudo.\n";
        return;
    }

    std::cout << "\nDetected whole disks (read-only listing):\n";
    if (!runProgram({"lsblk", "-d", "-o", "PATH,SIZE,MODEL,TRAN"})) {
        std::cout << "lsblk is unavailable or failed. Install util-linux in the live environment.\n";
        return;
    }

    const std::string entered = ask(
        "\nWhole-disk device path (example: /dev/sda or /dev/nvme0n1): ");
    if (entered.empty() || entered.rfind("/dev/", 0) != 0 ||
        entered.find("..") != std::string::npos ||
        entered.find_first_of(" \t\r\n") != std::string::npos) {
        std::cout << "Rejected: enter a direct /dev whole-disk path.\n";
        return;
    }

    std::error_code ec;
    const fs::path device = fs::canonical(entered, ec);
    struct stat st {};
    if (ec || device.string().rfind("/dev/", 0) != 0 ||
        stat(device.c_str(), &st) != 0 || !S_ISBLK(st.st_mode)) {
        std::cout << "Rejected: path is not an accessible block device.\n";
        return;
    }

    const std::string name = device.filename().string();
    if (fs::exists(fs::path("/sys/class/block") / name / "partition")) {
        std::cout << "Rejected: this is a partition, not a whole disk.\n";
        return;
    }

    std::cout << "\nWARNING: cfdisk can change the partition table on this disk.\n"
              << "Back up important data and ensure none of its partitions are mounted.\n"
              << "Gamma will not format filesystems or mount partitions in this mode.\n";
    if (ask("Type the exact device path to launch cfdisk: ") != device.string()) {
        std::cout << "Cancelled.\n";
        return;
    }

    (void)runProgram({"cfdisk", device.string()});
    std::cout << "\nReturned from cfdisk. Re-check the layout with lsblk.\n"
              << "Filesystem creation and mounting are still manual in v1.0.0.\n";
}


bool isMountPoint(const std::string& path) {
    std::ifstream input("/proc/self/mountinfo");
    std::string line;
    while (std::getline(input, line)) {
        std::istringstream fields(line);
        std::string id, parent, device, root, mountPath;
        if (fields >> id >> parent >> device >> root >> mountPath) {
            if (mountPath == path) return true;
        }
    }
    return false;
}

bool validatePartition(const std::string& entered, std::string& canonical,
                       std::string& error) {
    if (entered.rfind("/dev/", 0) != 0 || entered.find("..") != std::string::npos ||
        entered.find_first_of(" \t\r\n") != std::string::npos) {
        error = "Enter a direct /dev partition path.";
        return false;
    }
    std::error_code ec;
    const auto device = fs::canonical(entered, ec);
    struct stat st {};
    if (ec || device.string().rfind("/dev/", 0) != 0 ||
        stat(device.c_str(), &st) != 0 || !S_ISBLK(st.st_mode)) {
        error = "Selected path is not an accessible block device.";
        return false;
    }
    if (!fs::exists(fs::path("/sys/class/block") / device.filename() / "partition")) {
        error = "Select a partition, not the entire disk.";
        return false;
    }
    const std::string majorMinor = std::to_string(major(st.st_rdev)) + ":" +
                                   std::to_string(minor(st.st_rdev));
    std::ifstream mounts("/proc/self/mountinfo");
    std::string line;
    while (std::getline(mounts, line)) {
        std::istringstream fields(line);
        std::string id, parent, mountedDevice;
        if (fields >> id >> parent >> mountedDevice && mountedDevice == majorMinor) {
            error = "Selected partition is already mounted. Refusing to format it.";
            return false;
        }
    }
    canonical = device.string();
    return true;
}

bool directoryIsEmpty(const fs::path& path) {
    std::error_code ec;
    if (!fs::exists(path, ec)) return !ec;
    if (!fs::is_directory(path, ec) || ec || fs::is_symlink(fs::symlink_status(path, ec)))
        return false;
    return fs::directory_iterator(path, ec) == fs::directory_iterator();
}

void prepareStorage() {
    if (geteuid() != 0) {
        std::cout << "Storage preparation requires root. Start Gamma Installer with sudo.\n";
        return;
    }

    std::cout << "\nCurrent block devices and partitions:\n";
    if (!runProgram({"lsblk", "-rpo", "NAME,TYPE,SIZE,FSTYPE,MOUNTPOINT"})) {
        std::cout << "lsblk is missing or failed.\n";
        return;
    }

    std::string error;
    std::string rootDevice = ask("\nRoot partition device (example /dev/sda2): ");
    std::string canonicalRoot;
    if (!validatePartition(rootDevice, canonicalRoot, error)) {
        std::cout << "Root partition rejected: " << error << '\n';
        return;
    }

    const std::string firmware = ask("Firmware layout: 1=UEFI (ESP), 2=BIOS: ");
    if (firmware != "1" && firmware != "2") {
        std::cout << "Invalid firmware selection.\n";
        return;
    }
    const bool uefi = firmware == "1";

    std::string canonicalEsp;
    if (uefi) {
        const std::string espDevice = ask("EFI System Partition device (example /dev/sda1): ");
        if (!validatePartition(espDevice, canonicalEsp, error)) {
            std::cout << "EFI partition rejected: " << error << '\n';
            return;
        }
        if (canonicalEsp == canonicalRoot) {
            std::cout << "Root and EFI partitions must be different.\n";
            return;
        }
    }

    std::string rootFs = ask("Root filesystem [ext4/xfs] (default ext4): ");
    if (rootFs.empty()) rootFs = "ext4";
    if (rootFs != "ext4" && rootFs != "xfs") {
        std::cout << "Only ext4 and xfs formatting are currently supported.\n";
        return;
    }

    std::string target = ask("Target mount directory (default /mnt/gamma-root): ");
    if (target.empty()) target = "/mnt/gamma-root";
    if (target.empty() || target.front() != '/' || target == "/" ||
        target.find("..") != std::string::npos ||
        target.find_first_of(" \t\r\n") != std::string::npos) {
        std::cout << "Target must be a simple absolute path without spaces or '..'.\n";
        return;
    }
    if (isMountPoint(target) || !directoryIsEmpty(target)) {
        std::cout << "Target directory is already mounted or is not empty.\n";
        return;
    }

    const std::string espMount = uefi
        ? (ask("ESP mount point inside target [ /boot/efi or /boot ] (default /boot/efi): "))
        : "";
    const std::string selectedEspMount = uefi ? (espMount.empty() ? "/boot/efi" : espMount) : "";
    if (uefi && selectedEspMount != "/boot/efi" && selectedEspMount != "/boot") {
        std::cout << "Only /boot and /boot/efi are supported ESP mount points.\n";
        return;
    }

    std::cout << "\n--- STORAGE PLAN ---\n"
              << "Root partition: " << canonicalRoot << "\n"
              << "Root filesystem: " << rootFs << "\n"
              << "Firmware: " << (uefi ? "UEFI" : "BIOS") << "\n";
    if (uefi)
        std::cout << "EFI partition: " << canonicalEsp << "\n"
                  << "EFI mount point: " << selectedEspMount << "\n";
    std::cout << "Target: " << target << "\n\n"
              << "Formatting permanently erases the selected partitions.\n";

    if (ask("Type exactly FORMAT " + canonicalRoot + " to format the root partition: ")
        != "FORMAT " + canonicalRoot) {
        std::cout << "Cancelled. No partitions were formatted.\n";
        return;
    }
    if (uefi && ask("Type exactly FORMAT " + canonicalEsp + " to format the EFI partition: ")
        != "FORMAT " + canonicalEsp) {
        std::cout << "Cancelled before formatting the EFI partition.\n";
        return;
    }

    const std::string mkfs = rootFs == "ext4" ? "mkfs.ext4" : "mkfs.xfs";
    if (!commandAvailable(mkfs) ||
        (uefi && !commandAvailable("mkfs.fat")) ||
        !commandAvailable("mount") || !commandAvailable("umount")) {
        std::cout << "Required formatting or mount tools are missing from the Live Session.\n";
        return;
    }

    const std::vector<std::string> rootFormat = rootFs == "ext4"
        ? std::vector<std::string>{mkfs, "-F", canonicalRoot}
        : std::vector<std::string>{mkfs, "-f", canonicalRoot};
    if (!runProgram(rootFormat)) {
        std::cout << "Root filesystem formatting failed. No mount was attempted.\n";
        return;
    }
    if (uefi && !runProgram({"mkfs.fat", "-F", "32", canonicalEsp})) {
        std::cout << "EFI formatting failed. The root partition was formatted but not mounted.\n";
        return;
    }

    std::error_code ec;
    fs::create_directories(target, ec);
    if (ec || !runProgram({"mount", canonicalRoot, target})) {
        std::cout << "Cannot mount the new root filesystem.\n";
        return;
    }
    if (uefi) {
        const fs::path espPath = fs::path(target) / selectedEspMount.substr(1);
        fs::create_directories(espPath, ec);
        if (ec || !runProgram({"mount", "-t", "vfat", canonicalEsp, espPath.string()})) {
            std::cout << "Cannot mount the EFI System Partition. Unmounting the root target.\n";
            (void)runProgram({"umount", target});
            return;
        }
    }

    std::string uuidError;
    const auto uuid = gamma::readBlockUuid(canonicalRoot, uuidError);
    std::cout << "\nStorage prepared and mounted.\n"
              << "Target root: " << target << "\n"
              << "Root UUID: " << (uuid ? *uuid : "read failed: " + uuidError) << '\n';
    if (uefi) {
        const auto espUuid = gamma::readBlockUuid(canonicalEsp, uuidError);
        std::cout << "ESP mount: " << selectedEspMount << "\n"
                  << "ESP UUID: " << (espUuid ? *espUuid : "read failed: " + uuidError) << '\n';
    }
    std::cout << "\nNext: choose Netinstall and select this exact target directory.\n";
}

void bootstrap() {
    constexpr std::array<const char*, 8> distributions{
        "debian", "ubuntu", "arch", "fedora", "alpine", "void", "rocky", "almalinux"
    };
    std::cout << "\nNative Netinstall bootstrap backends:\n";
    for (std::size_t i = 0; i < distributions.size(); ++i)
        std::cout << "  " << (i + 1) << ". " << distributions[i] << '\n';

    const std::string choice = ask("Select distribution [1-8]: ");
    if (choice.size() != 1 || choice[0] < '1' || choice[0] > '8') {
        std::cout << "Invalid selection.\n";
        return;
    }

    gamma::BootstrapRequest request;
    request.distribution = distributions[static_cast<std::size_t>(choice[0] - '1')];
    const std::string requiredTool =
        request.distribution == "debian" || request.distribution == "ubuntu" ? "debootstrap" :
        request.distribution == "arch" ? "pacstrap" :
        request.distribution == "fedora" || request.distribution == "rocky" ||
            request.distribution == "almalinux" ? "dnf" :
        request.distribution == "alpine" ? "apk" : "xbps-install";
    if (!commandAvailable(requiredTool)) {
        std::cout << "Cannot start " << request.distribution << " bootstrap: required host tool '"
                  << requiredTool << "' is not available in this Live Session.\n"
                  << "Use a matching native Live environment or install the host tool first.\n"
                  << "No target changes were made.\n";
        return;
    }
    if (request.distribution != "arch" && request.distribution != "void") {
        request.release = ask("Release/branch (e.g. trixie, noble, 45, v3.25, 10): ");
        if (request.release.empty() &&
            (request.distribution == "rocky" || request.distribution == "almalinux"))
            request.release = "10";
    }
    request.targetRoot = ask("Existing empty mounted target path (e.g. /mnt/gamma-root): ");
    if (request.targetRoot.empty()) {
        std::cout << "Target path is required.\n";
        return;
    }

    std::string error;
    const auto plan = gamma::createBootstrapPlan(request, error);
    if (!plan) {
        std::cout << "Cannot create plan: " << error << '\n';
        return;
    }

    std::cout << "\n--- READ-ONLY INSTALLATION PLAN ---\n"
              << "Distribution: " << plan->distribution << '\n'
              << "Backend: " << plan->backend << '\n'
              << "Target: " << plan->targetRoot << '\n';
    for (const auto& command : plan->commands)
        std::cout << "\n" << command.purpose << "\n$ "
                  << gamma::renderBootstrapCommand(command) << '\n';
    for (const auto& file : plan->files)
        std::cout << "Target config preview: /" << file.relativePath << " ("
                  << file.content.size() << " bytes, mode " << std::oct
                  << file.mode << std::dec << ")\n";
    for (const auto& note : plan->notes)
        std::cout << " - " << note << '\n';

    std::cout << "\nThis deploys only the base root filesystem. It does not "
                 "partition, format, mount, configure users/fstab, generate "
                 "initramfs, or install a bootloader.\n";
    std::cout << "Execution requires root and an exact mounted empty target.\n";
    const std::string confirmation = ask(
        "To execute, type the exact target path shown above; anything else cancels: ");
    if (confirmation != plan->targetRoot) {
        std::cout << "Cancelled. No package installation was started.\n";
        return;
    }

    const int status = gamma::executeBootstrapPlan(*plan, confirmation, error);
    if (status != 0) {
        std::cout << "Bootstrap stopped: " << error << '\n';
        return;
    }
    std::cout << "\nBase-system bootstrap completed. This is not yet a bootable installation.\n";
}


void finalizeSystem() {
    constexpr std::array<const char*, 8> distributions{
        "debian", "ubuntu", "arch", "fedora", "alpine", "void", "rocky", "almalinux"
    };
    std::cout << "\nComplete an existing base-system deployment:\n";
    for (std::size_t i = 0; i < distributions.size(); ++i)
        std::cout << "  " << (i + 1) << ". " << distributions[i] << '\n';

    const std::string choice = ask("Select target distribution [1-8]: ");
    if (choice.size() != 1 || choice[0] < '1' || choice[0] > '8') {
        std::cout << "Invalid selection.\n";
        return;
    }

    gamma::FinalizeRequest request;
    request.distribution = distributions[static_cast<std::size_t>(choice[0] - '1')];
    if (request.distribution == "fedora" || request.distribution == "rocky" ||
        request.distribution == "almalinux") {
        request.release = ask("Release number (Fedora 45, Rocky/Alma 10): ");
        if (request.release.empty() && request.distribution != "fedora")
            request.release = "10";
    }

    request.targetRoot = ask("Mounted target root (for example /mnt/gamma-root): ");
    if (request.targetRoot.empty()) return;

    const std::string rootDevice = ask("Mounted root partition device (for example /dev/sda2): ");
    std::string error;
    const auto rootUuid = gamma::readBlockUuid(rootDevice, error);
    if (!rootUuid) {
        std::cout << "Cannot identify root partition: " << error << '\n';
        return;
    }
    request.rootUuid = *rootUuid;

    request.rootFilesystem = ask("Root filesystem [ext4/xfs] (default ext4): ");
    if (request.rootFilesystem.empty()) request.rootFilesystem = "ext4";

    const bool detectedUefi = fs::exists("/sys/firmware/efi");
    std::cout << "Live firmware detection: " << (detectedUefi ? "UEFI" : "BIOS") << '\n';
    const std::string firmware = ask("Firmware mode: 1=UEFI, 2=BIOS: ");
    if (firmware == "1") {
        request.firmware = gamma::FirmwareMode::Uefi;
        const std::string defaultEspMount =
            request.distribution == "arch" || request.distribution == "alpine" ? "/boot" : "/boot/efi";
        request.espMount = ask("ESP mount path in target (default " + defaultEspMount + "): ");
        if (request.espMount.empty()) request.espMount = defaultEspMount;

        const std::string espDevice = ask("Mounted EFI System Partition device (for example /dev/sda1): ");
        const auto espUuid = gamma::readBlockUuid(espDevice, error);
        if (!espUuid) {
            std::cout << "Cannot identify EFI partition: " << error << '\n';
            return;
        }
        request.espUuid = *espUuid;
    } else if (firmware == "2") {
        request.firmware = gamma::FirmwareMode::Bios;
        request.bootDisk = ask("Whole target disk (for example /dev/sda): ");
    } else {
        std::cout << "Invalid firmware selection.\n";
        return;
    }

    request.hostname = ask("Hostname (default gamma): ");
    if (request.hostname.empty()) request.hostname = "gamma";
    request.fullName = ask("Full name (optional): ");
    request.username = ask("Username (default user): ");
    if (request.username.empty()) request.username = "user";

    std::cout << "\nKeyboard layout: 1=US, 2=French, 3=Arabic, 4=German, 5=Spanish\n";
    const std::string layout = ask("Select layout [1-5] (default 1): ");
    if (layout.empty() || layout == "1") request.keyboardLayout = "us";
    else if (layout == "2") request.keyboardLayout = "fr";
    else if (layout == "3") request.keyboardLayout = "ara";
    else if (layout == "4") request.keyboardLayout = "de";
    else if (layout == "5") request.keyboardLayout = "es";
    else {
        std::cout << "Invalid keyboard layout.\n";
        return;
    }
    std::cout << "Layout switching: 1=Alt+Shift, 2=Ctrl+Shift, 3=Super+Space, 4=None\n";
    const std::string toggle = ask("Select switch shortcut [1-4] (default 1): ");
    if (toggle.empty() || toggle == "1") request.keyboardToggle = "grp:alt_shift_toggle";
    else if (toggle == "2") request.keyboardToggle = "grp:ctrl_shift_toggle";
    else if (toggle == "3") request.keyboardToggle = "grp:win_space_toggle";
    else if (toggle == "4") request.keyboardToggle = "none";
    else {
        std::cout << "Invalid keyboard shortcut.\n";
        return;
    }
    request.timezone = ask("Timezone (default Africa/Algiers): ");
    if (request.timezone.empty()) request.timezone = "Africa/Algiers";

    const bool liveMokshaProfile = fs::is_directory("/home/gamma/.e");
    const std::string adaptiveChoice = ask(
        liveMokshaProfile
            ? "Apply Gamma Adaptive Tuning and migrate Moksha settings? [Y/n]: "
            : "Apply optional Gamma Adaptive Tuning? [y/N]: ");
    request.enableGammaAdaptive = liveMokshaProfile
        ? (adaptiveChoice.empty() || adaptiveChoice == "y" || adaptiveChoice == "Y")
        : (adaptiveChoice == "y" || adaptiveChoice == "Y");

    const auto plan = gamma::createFinalizePlan(request, error);
    if (!plan) {
        std::cout << "Cannot create finalization plan: " << error << '\n';
        return;
    }

    std::cout << "\n--- FINALIZATION PLAN ---\n"
              << "Distribution: " << request.distribution << '\n'
              << "Target: " << plan->canonicalTarget << '\n'
              << "Firmware: " << gamma::toString(request.firmware) << '\n'
              << "Hostname: " << request.hostname << '\n'
              << "Full name: " << (request.fullName.empty() ? "(not set)" : request.fullName) << '\n'
              << "Username: " << request.username << '\n'
              << "Keyboard: " << request.keyboardLayout << " (" << request.keyboardToggle << ")\n"
              << "Timezone: " << request.timezone << "\n";
    if (request.enableGammaAdaptive) {
        const auto decision = gamma::makeAdaptiveTuningDecision(plan->adaptiveHardware);
        std::cout << "Gamma Adaptive: " << decision.profile
                  << " (RAM " << plan->adaptiveHardware.ramMb << " MiB, CPU threads "
                  << plan->adaptiveHardware.cpuThreads << ", battery "
                  << (plan->adaptiveHardware.hasBattery ? "yes" : "no")
                  << ", storage " << plan->adaptiveHardware.storage << ")\n";
    }
    std::cout << '\n';
    for (const auto& note : plan->notes) std::cout << " - " << note << '\n';
    std::cout << "\nCommands to execute:\n";
    for (const auto& command : plan->commands)
        std::cout << "  " << command.purpose << "\n  $ "
                  << gamma::renderFinalizeCommand(command) << '\n';

    std::cout << "\nThe administrator password will be entered twice with terminal echo disabled.\n"
              << "It is passed to the target password utility through stdin, never command arguments or logs.\n"
              << "\nWARNING: this writes the target system and installs a bootloader.\n";
    const std::string confirmation = ask("Type exactly \"" + plan->confirmation + "\" to proceed: ");
    auto password = gamma::readConfirmedPassword(error);
    if (!password) {
        std::cout << "Cannot read administrator password: " << error << '\n';
        return;
    }
    const int status = gamma::executeFinalizePlan(*plan, confirmation, std::move(*password), error);
    if (status != 0) {
        std::cout << "Finalization stopped (status " << status << "): " << error << '\n';
        return;
    }
    std::cout << "\nFinalization completed. Check the VM/firmware boot before removing the installer media.\n";
}

void diagnostics() {
    showRuntime();
    std::cout << "\nHost tools and backend prerequisites:\n";
    const std::array<const char*, 17> tools{{
        "cfdisk", "lsblk", "blkid", "findmnt", "mount", "umount",
        "mkfs.ext4", "mkfs.xfs", "mkfs.fat", "chroot", "systemctl",
        "debootstrap", "pacstrap", "dnf", "apk", "xbps-install", "script"
    }};
    for (const char* name : tools) {
        std::cout << "  " << name << ": "
                  << (commandAvailable(name) ? "available" : "not found") << '\n';
    }
    std::cout << "\nA backend can run only when its native host package tool and required "
                 "repository/key configuration are available in this Live Session.\n";
}

} // namespace

int runWizard() {
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        std::cerr << "The interactive wizard needs a TTY. Use --help for command-line mode.\n";
        return 2;
    }

    for (;;) {
        heading();
        std::cout
            << "  1. Partition disk (cfdisk)\n"
            << "  2. Format and mount partitions\n"
            << "  3. Install base system (Netinstall)\n"
            << "  4. Configure user, keyboard and boot\n"
            << "  5. Inspect ISO or installation media\n"
            << "  6. Runtime and tool diagnostics\n"
            << "  0. Exit\n\n";
        const std::string choice = ask("gamma-installer> ");
        std::cout << '\n';
        if (choice == "0" || choice == "q" || choice == "Q") return 0;
        if (choice == "1") openCfdisk();
        else if (choice == "2") prepareStorage();
        else if (choice == "3") bootstrap();
        else if (choice == "4") finalizeSystem();
        else if (choice == "5") inspectSource();
        else if (choice == "6") diagnostics();
        else std::cout << "Unknown option.\n";
        (void)ask("\nPress Enter to return to the main menu...");
        std::cout << "\n";
    }
}

} // namespace gamma::ui
