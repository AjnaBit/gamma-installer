#pragma once

#include <string>
#include <vector>

namespace gamma {

enum class RuntimeKind {
    EarlyBoot,
    LiveSession,
    InstalledSystem,
    Recovery,
    Unknown
};

[[nodiscard]] const char* toString(RuntimeKind kind) noexcept;

// Runtime abstraction shared by all Gamma Installer frontends.
class RuntimeEnvironment {
public:
    virtual ~RuntimeEnvironment() = default;

    [[nodiscard]] virtual RuntimeKind kind() const noexcept = 0;
    virtual bool initialize() = 0;
};

struct RuntimeDetection {
    RuntimeKind kind{RuntimeKind::Unknown};
    int confidence{0};
    std::vector<std::string> evidence;
};

} // namespace gamma
