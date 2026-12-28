#pragma once

namespace gamma {

enum class RuntimeKind {
    EarlyBoot,
    LiveSession,
    InstalledSystem,
    Recovery,
    Unknown
};

// Runtime abstraction shared by all Gamma Installer frontends.
// Concrete environment detection will be added in a later milestone.
class RuntimeEnvironment {
public:
    virtual ~RuntimeEnvironment() = default;

    [[nodiscard]] virtual RuntimeKind kind() const noexcept = 0;
    virtual bool initialize() = 0;
};

} // namespace gamma
