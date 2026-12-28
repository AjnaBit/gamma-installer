#include "gamma/runtime/detector.hpp"

#include <iostream>
#include <string_view>

namespace {
constexpr std::string_view version = "0.2.0";
}

int main(int argc, char* argv[]) {
    if (argc > 1 && std::string_view(argv[1]) == "--version") {
        std::cout << "Gamma Installer " << version << '\n';
        return 0;
    }

    if (argc > 1 && std::string_view(argv[1]) == "--help") {
        std::cout
            << "Gamma Installer " << version << '\n'
            << "Independent Linux installation framework\n\n"
            << "Usage: gamma-installer [--version] [--help] [--detect-runtime]\n";
        return 0;
    }

    if (argc > 1 && std::string_view(argv[1]) == "--detect-runtime") {
        const gamma::LinuxRuntimeProbe probe;
        const auto detection = gamma::detectRuntime(probe);

        std::cout << "Runtime: " << gamma::toString(detection.kind) << '\n'
                  << "Confidence: " << detection.confidence << "%\n"
                  << "Evidence:\n";

        for (const auto& item : detection.evidence) {
            std::cout << "  - " << item << '\n';
        }
        return detection.kind == gamma::RuntimeKind::Unknown ? 2 : 0;
    }

    std::cout
        << "Gamma Installer " << version << '\n'
        << "Independent Linux Installation Framework\n"
        << "Runtime detection: available (--detect-runtime)\n"
        << "Installation mode: detection-only; no disk changes\n";

    return 0;
}
