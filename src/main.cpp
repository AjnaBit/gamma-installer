#include "gamma/runtime/detector.hpp"
#include "gamma/distro/adapter.hpp"
#include "gamma/source/source.hpp"
#include "gamma/install/bootstrap.hpp"
#include "gamma/ui/wizard.hpp"
#include <iostream>
#include <string>
#include <string_view>
#include <unistd.h>

namespace {
constexpr std::string_view version = "1.0.0";
void printPlan(const gamma::BootstrapPlan& plan) {
    std::cout << "Distribution: " << plan.distribution << '\n'
              << "Backend: " << plan.backend << '\n'
              << "Target: " << plan.targetRoot << '\n'
              << "Mode: base-system bootstrap only\nCommands:\n";
    for (const auto& command : plan.commands)
        std::cout << "  " << command.purpose << '\n'
                  << "  $ " << gamma::renderBootstrapCommand(command) << '\n';
    std::cout << "Notes:\n";
    for (const auto& note : plan.notes) std::cout << "  - " << note << '\n';
}
int handleBootstrap(int argc, char* argv[]) {
    const bool execute = std::string_view(argv[1]) == "--execute-bootstrap";
    gamma::BootstrapRequest request;
    std::string confirmation;
    for (int i = 2; i < argc; ++i) {
        const std::string_view option(argv[i]);
        if (option == "--distro" || option == "--release" || option == "--target" ||
            option == "--repository" || option == "--package" || option == "--confirm-target") {
            if (i + 1 >= argc) {
                std::cerr << "Missing value for " << option << '\n';
                return 2;
            }
            const std::string value(argv[++i]);
            if (option == "--distro") request.distribution = value;
            else if (option == "--release") request.release = value;
            else if (option == "--target") request.targetRoot = value;
            else if (option == "--repository") request.repository = value;
            else if (option == "--package") request.packages.push_back(value);
            else confirmation = value;
        } else {
            std::cerr << "Unknown bootstrap option: " << option << '\n';
            return 2;
        }
    }
    if (request.distribution.empty() || request.targetRoot.empty()) {
        std::cerr << "Required: --distro ID --target ABSOLUTE_EMPTY_DIRECTORY\n";
        return 2;
    }
    std::string error;
    auto plan = gamma::createBootstrapPlan(request, error);
    if (!plan) {
        std::cerr << "Cannot create bootstrap plan: " << error << '\n';
        return 2;
    }
    printPlan(*plan);
    if (!execute) return 0;
    if (confirmation.empty()) {
        std::cerr << "Execution requires --confirm-target with the exact canonical target path.\n";
        return 2;
    }
    std::cout << "\nWARNING: the native package manager will write to the target filesystem.\n";
    const int status = gamma::executeBootstrapPlan(*plan, confirmation, error);
    if (status != 0) {
        std::cerr << "Bootstrap stopped: " << error << '\n';
        return status;
    }
    std::cout << "Base-system bootstrap completed.\n"
              << "The target is NOT yet a complete bootable installation. Configure fstab, "
                 "users, networking, initramfs, and a bootloader before rebooting.\n";
    return 0;
}
void printHelp() {
    std::cout << "Gamma Installer " << version << '\n'
              << "Universal Linux base-system bootstrap framework\n\n"
              << "Interactive mode:\n"
              << "  --wizard   Launch the lightweight TTY interface\n\n"
              << "Read-only commands:\n"
              << "  --version\n  --help\n  --list-backends\n  --detect-runtime\n"
              << "  --inspect-source PATH\n  --identify-distro DIR\n\n"
              << "Bootstrap commands:\n"
              << "  --plan-bootstrap --distro ID --release VERSION --target ABSOLUTE_PATH\n"
              << "      [--repository URL] [--package NAME ...]\n"
              << "  --execute-bootstrap --distro ID --release VERSION --target ABSOLUTE_PATH\n"
              << "      --confirm-target CANONICAL_PATH [--repository URL] [--package NAME ...]\n\n"
              << "Execution requires root and an empty mounted target filesystem. It does not\n"
              << "partition, format, mount, configure users/fstab, or install a bootloader.\n";
}
}

int main(int argc, char* argv[]) {
    if (argc == 1 && isatty(STDIN_FILENO) && isatty(STDOUT_FILENO))
        return gamma::ui::runWizard();
    if (argc > 1 && std::string_view(argv[1]) == "--wizard")
        return gamma::ui::runWizard();
    if (argc > 1 && std::string_view(argv[1]) == "--version") {
        std::cout << "Gamma Installer " << version << '\n';
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--help") {
        printHelp();
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--list-backends") {
        std::cout << "Bootstrap backends:\n"
                  << "  debian   (debootstrap)\n  ubuntu   (debootstrap)\n"
                  << "  arch     (pacstrap)\n  fedora   (dnf --installroot)\n"
                  << "  alpine   (apk --root)\n  void     (xbps-install -r)\n"
                  << "Detection-only IDs: opensuse, gentoo, nixos\n";
        return 0;
    }
    if (argc > 1 && (std::string_view(argv[1]) == "--plan-bootstrap" ||
                     std::string_view(argv[1]) == "--execute-bootstrap"))
        return handleBootstrap(argc, argv);
    if (argc > 1 && std::string_view(argv[1]) == "--detect-runtime") {
        const gamma::LinuxRuntimeProbe probe;
        const auto d = gamma::detectRuntime(probe);
        std::cout << "Runtime: " << gamma::toString(d.kind) << '\n'
                  << "Confidence: " << d.confidence << "%\nEvidence:\n";
        for (const auto& item : d.evidence) std::cout << "  - " << item << '\n';
        return d.kind == gamma::RuntimeKind::Unknown ? 2 : 0;
    }
    if (argc > 2 && std::string_view(argv[1]) == "--identify-distro") {
        const gamma::LinuxSourceProbe probe;
        const auto p = gamma::identifyDistribution(probe, argv[2]);
        std::cout << "Distribution: " << gamma::toString(p.distribution) << '\n'
                  << "Family: " << (p.family.empty() ? "unknown" : p.family) << '\n'
                  << "Confidence: " << p.confidence << "%\nEvidence:\n";
        for (const auto& item : p.evidence) std::cout << "  - " << item << '\n';
        return p.recognized() ? 0 : 2;
    }
    if (argc > 2 && std::string_view(argv[1]) == "--inspect-source") {
        const gamma::LinuxSourceProbe probe;
        const auto r = gamma::inspectSource(probe, argv[2]);
        std::cout << "Source: " << r.path << '\n'
                  << "Type: " << gamma::toString(r.kind) << '\n'
                  << "Valid: " << (r.valid ? "yes" : "no") << '\n';
        if (!r.format.empty()) std::cout << "Format: " << r.format << '\n';
        std::cout << "Evidence:\n";
        for (const auto& item : r.evidence) std::cout << "  - " << item << '\n';
        return r.valid ? 0 : 2;
    }
    std::cout << "Gamma Installer " << version << '\n'
              << "Independent Universal Linux Bootstrap Framework\n"
              << "Runtime detection: available (--detect-runtime)\n"
              << "Interactive TUI: available (--wizard)\n"
              << "Source inspection: available (--inspect-source PATH)\n"
              << "Distribution detection: Debian, Ubuntu, Arch, Fedora, Alpine, Void, openSUSE, Gentoo, NixOS\n"
              << "Bootstrap backends: Debian, Ubuntu, Arch, Fedora, Alpine, Void\n"
              << "Run --help for safe bootstrap planning and execution.\n";
    return 0;
}
