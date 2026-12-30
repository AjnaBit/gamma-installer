#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace gamma {

struct AdaptiveHardware {
    std::uint64_t ramMb{0};
    unsigned cpuThreads{1};
    bool hasBattery{false};
    std::string storage{"unknown"};
};

struct AdaptiveTuningDecision {
    std::string profile{"unknown"};
    unsigned zramPercent{0};
    bool enableTlp{false};
    bool disablePreload{false};
    bool configureEarlyoom{false};
};

[[nodiscard]] AdaptiveHardware detectAdaptiveHardware();
[[nodiscard]] AdaptiveTuningDecision makeAdaptiveTuningDecision(
    const AdaptiveHardware& hardware);
[[nodiscard]] std::string renderAdaptiveTuningConfig(
    const AdaptiveHardware& hardware,
    const AdaptiveTuningDecision& decision);
[[nodiscard]] bool applyGammaAdaptiveTuning(
    std::string_view targetRoot,
    std::string_view username,
    const AdaptiveHardware& hardware,
    std::string& error);

} // namespace gamma
