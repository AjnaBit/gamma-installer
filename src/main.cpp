#include "gamma/runtime/detector.hpp"
#include "gamma/distro/adapter.hpp"
#include "gamma/source/source.hpp"
#include <iostream>
#include <string_view>
namespace { constexpr std::string_view version = "0.5.0"; }
int main(int argc, char* argv[]) {
    if (argc > 1 && std::string_view(argv[1]) == "--version") {
        std::cout << "Gamma Installer " << version << '\n'; return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--help") {
        std::cout << "Gamma Installer " << version << '\n'
                  << "Usage: gamma-installer [--version] [--help] [--detect-runtime]"
                     " [--inspect-source PATH] [--identify-distro DIR]\n";
        return 0;
    }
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
              << "Independent Linux Installation Framework\n"
              << "Runtime detection: available (--detect-runtime)\n"
              << "Source inspection: available (--inspect-source PATH)\n"
              << "Distribution adapters: Debian, Ubuntu, Arch Linux, Fedora (--identify-distro DIR)\n"
              << "Mode: read-only; no disk changes\n";
    return 0;
}
