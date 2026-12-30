#include "gamma/install/adaptive.hpp"

#include <iostream>
#include <string>

namespace {
bool check(bool condition, const char* label) {
    std::cout << (condition ? "[PASS] " : "[FAIL] ") << label << '\n';
    return condition;
}
}

int main() {
    int failures = 0;
    gamma::AdaptiveHardware hardware{512, 1, false, "hdd"};
    auto decision = gamma::makeAdaptiveTuningDecision(hardware);
    failures += !check(decision.profile == "ultra_low", "512 MiB selects ultra-low profile");
    failures += !check(decision.zramPercent == 300, "ultra-low profile uses Gamma ZRAM ratio");
    failures += !check(decision.disablePreload && decision.configureEarlyoom,
                       "low-memory profile disables preload and configures EarlyOOM");

    hardware = {1024, 2, true, "hdd"};
    decision = gamma::makeAdaptiveTuningDecision(hardware);
    failures += !check(decision.profile == "low" && decision.zramPercent == 150,
                       "1 GiB selects low profile");
    failures += !check(decision.enableTlp, "battery detection enables the TLP policy");

    hardware = {2048, 4, false, "ssd"};
    decision = gamma::makeAdaptiveTuningDecision(hardware);
    failures += !check(decision.profile == "balanced" && decision.zramPercent == 100,
                       "2 GiB selects balanced profile");

    hardware = {8192, 8, false, "ssd"};
    decision = gamma::makeAdaptiveTuningDecision(hardware);
    failures += !check(decision.profile == "standard" && decision.zramPercent == 50,
                       "standard profile reduces ZRAM allocation");

    hardware = {0, 1, false, "unknown"};
    decision = gamma::makeAdaptiveTuningDecision(hardware);
    failures += !check(decision.profile == "unknown" && decision.zramPercent == 0,
                       "unknown RAM does not trigger memory tuning");
    const auto config = gamma::renderAdaptiveTuningConfig(hardware, decision);
    failures += !check(config.find("GAMMA_TUNING=adaptive") != std::string::npos &&
                       config.find("GAMMA_COMPATIBILITY=aggressive-safe") != std::string::npos &&
                       config.find("GAMMA_APPLICATION=both") != std::string::npos,
                       "Gamma Adaptive configuration records project policy");
    return failures == 0 ? 0 : 1;
}
