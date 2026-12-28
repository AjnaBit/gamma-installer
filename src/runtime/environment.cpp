#include "gamma/runtime/environment.hpp"

namespace gamma {

const char* toString(RuntimeKind kind) noexcept {
    switch (kind) {
    case RuntimeKind::EarlyBoot: return "Early Boot / initramfs";
    case RuntimeKind::LiveSession: return "Linux Live Session";
    case RuntimeKind::InstalledSystem: return "Installed Linux";
    case RuntimeKind::Recovery: return "Recovery Environment";
    case RuntimeKind::Unknown: return "Unknown";
    }
    return "Unknown";
}

} // namespace gamma
