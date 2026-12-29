#include "gamma/ui/wizard.hpp"

#include "gamma/distro/adapter.hpp"
#include "gamma/install/bootstrap.hpp"
#include "gamma/runtime/detector.hpp"
#include "gamma/source/source.hpp"

#include <array>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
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
        << "  / ___|  / \\  |  \\/  |  \\/  |  / \\\n"
        << " | |  _  / _ \\ | |\\/| | |\\/| | / _ \\\n"
        << " | |_| / ___ \\| |  | | |  | |/ ___ \\\n"
        << "  \\____/_/   \\_\\_|  |_|_|  |_/_/   \\_\\\n";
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

void bootstrap() {
    constexpr std::array<const char*, 6> distributions{
        "debian", "ubuntu", "arch", "fedora", "alpine", "void"
    };
    std::cout << "\nNative Netinstall bootstrap backends:\n";
    for (std::size_t i = 0; i < distributions.size(); ++i)
        std::cout << "  " << (i + 1) << ". " << distributions[i] << '\n';

    const std::string choice = ask("Select distribution [1-6]: ");
    if (choice.size() != 1 || choice[0] < '1' || choice[0] > '6') {
        std::cout << "Invalid selection.\n";
        return;
    }

    gamma::BootstrapRequest request;
    request.distribution = distributions[static_cast<std::size_t>(choice[0] - '1')];
    if (request.distribution != "arch" && request.distribution != "void") {
        request.release = ask("Release/branch (e.g. trixie, noble, 45, v3.23): ");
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

void diagnostics() {
    showRuntime();
    std::cout << "\nRequired/optional host tools:\n";
    const std::array<std::pair<const char*, const char*>, 4> tools{{
        {"cfdisk", "/usr/bin/cfdisk"},
        {"lsblk", "/usr/bin/lsblk"},
        {"blkid", "/usr/sbin/blkid"},
        {"mount", "/usr/bin/mount"}
    }};
    for (const auto& [name, path] : tools) {
        const bool found = access(path, X_OK) == 0;
        std::cout << "  " << name << ": ";
        if (found) std::cout << "available\n";
        else std::cout << "not found at " << path << '\n';
    }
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
            << "  1. Netinstall / base-system bootstrap\n"
            << "  2. Manual disk partitioning (cfdisk)\n"
            << "  3. Inspect ISO or mounted installation media\n"
            << "  4. Runtime and tool diagnostics\n"
            << "  0. Exit\n\n";
        const std::string choice = ask("gamma-installer> ");
        std::cout << '\n';
        if (choice == "0" || choice == "q" || choice == "Q") return 0;
        if (choice == "1") bootstrap();
        else if (choice == "2") openCfdisk();
        else if (choice == "3") inspectSource();
        else if (choice == "4") diagnostics();
        else std::cout << "Unknown option.\n";
        (void)ask("\nPress Enter to return to the main menu...");
        std::cout << "\n";
    }
}

} // namespace gamma::ui
