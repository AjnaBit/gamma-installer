#pragma once

#include "gamma/install/bootstrap.hpp"
#include "gamma/install/adaptive.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gamma {

enum class FirmwareMode { Bios, Uefi };

struct FinalizeRequest {
    std::string distribution;
    std::string release;
    std::string targetRoot;
    std::string rootUuid;
    std::string rootFilesystem{"ext4"};
    std::string espUuid;
    std::string espMount{"/boot/efi"};
    std::string bootDisk;
    std::string hostname{"gamma"};
    std::string fullName;
    std::string username{"user"};
    std::string keyboardLayout{"us"};
    std::string keyboardVariant;
    std::string keyboardToggle{"grp:alt_shift_toggle"};
    std::string timezone{"Etc/UTC"};
    FirmwareMode firmware{FirmwareMode::Uefi};
    bool enableGammaAdaptive{false};
};

struct FinalizeCommand {
    std::string executable;
    std::vector<std::string> arguments;
    std::string purpose;
    bool sensitiveStdin{false};
};

struct FinalizePlan {
    FinalizeRequest request;
    std::string canonicalTarget;
    std::string confirmation;
    std::string fstab;
    std::string keyboardConfig;
    AdaptiveHardware adaptiveHardware;
    std::vector<FinalizeCommand> commands;
    std::vector<std::string> notes;
};

[[nodiscard]] const char* toString(FirmwareMode mode) noexcept;
[[nodiscard]] std::optional<std::string> readBlockUuid(
    std::string_view device, std::string& error);
[[nodiscard]] std::optional<FinalizePlan> createFinalizePlan(
    const FinalizeRequest& request, std::string& error);
[[nodiscard]] std::string renderFinalizeCommand(const FinalizeCommand& command);
[[nodiscard]] std::optional<std::string> readConfirmedPassword(std::string& error);
[[nodiscard]] int executeFinalizePlan(
    const FinalizePlan& plan, std::string_view confirmation,
    std::string password, std::string& error);

} // namespace gamma
