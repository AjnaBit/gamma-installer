#include "gamma/runtime/detector.hpp"
#include "gamma/distro/adapter.hpp"
#include "gamma/source/source.hpp"

#include <iostream>
#include <string_view>

namespace {
constexpr std::string_view version = "0.4.0";
}

int main(int argc, char* argv[]) {
    if (argc > 1 && std::string_view(argv[1]) == "--version") {
        std::cout << "Gamma Installer " << version << '\n';
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--help") {
        std::cout << "Gamma Installer " << version << '\n'
                  << "Usage: gamma-installer [--version] [--help] [--detect-runtime]"
                     " [--inspect-source PATH] [--identify-distro DIR]\n";
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--detect-runtime") {
        const gamma::LinuxRuntimeProbe probe;
        const auto detection = gamma::detectRuntime(probe);
        std::cout << "Runtime: " << gamma::toString(detection.kind) << '\n'
                  << "Confidence: " << detection.confidence << "%\n"
                  << "Evidence:\n";
        for (const auto& item : detection.evidence) std::cout << "  - " << item << '\n';
        return detection.kind == gamma::RuntimeKind::Unknown ? 2 : 0;
    }
    if (argc > 2 && std::string_view(argv[1]) == "--identify-distro") {
        const gamma::LinuxSourceProbe probe;
        const auto profile = gamma::identifyDistribution(probe, argv[2]);
        std::cout << "Distribution: " << gamma::toString(profile.distribution) << '\n'
                  << "Family: " << (profile.family.empty() ? "unknown" : profile.family) << '\n'
                  << "Confidence: " << profile.confidence << "%\\n"
                  << "Evidence:\\n";
        for (const auto& item : profile.evidence) std::cout << "  - " << item << '\n';
        return profile.recognized() ? 0 : 2;
    }
    if (argc > 2 && std::string_view(argv[1]) == "--inspect-source") {
        const gamma::LinuxSourceProbe probe;
        const auto result = gamma::inspectSource(probe, argv[2]);
        std::cout << "Source: " << result.path << '\n'
                  << "Type: " << gamma::toString(result.kind) << '\n'
                  << "Valid: " << (result.valid ? "yes" : "no") << '\n';
        if (!result.format.empty()) std::cout << "Format: " << result.format << '\n';
        std::cout << "Evidence:\n";
        for (const auto& item : result.evidence) std::cout << "  - " << item << '\n';
        return result.valid ? 0 : 2;
    }
    std::cout << "Gamma Installer " << version << '\n'
              << "Independent Linux Installation Framework\n"
              << "Runtime detection: available (--detect-runtime)\n"
              << "Source inspection: available (--inspect-source PATH)\n"
              << "Distribution adapters: Debian, Ubuntu, Arch Linux, Fedora (--identify-distro DIR)\n"
              << "Mode: read-only; no disk changes\n";
    return 0;
}
