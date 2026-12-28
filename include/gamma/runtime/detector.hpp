#pragma once

#include "gamma/runtime/environment.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace gamma {

// Abstract system access so detection can be tested without touching the host.
class RuntimeProbe {
public:
    virtual ~RuntimeProbe() = default;

    [[nodiscard]] virtual bool exists(std::string_view path) const = 0;
    [[nodiscard]] virtual std::optional<std::string> readFile(
        std::string_view path) const = 0;
};

class LinuxRuntimeProbe final : public RuntimeProbe {
public:
    [[nodiscard]] bool exists(std::string_view path) const override;
    [[nodiscard]] std::optional<std::string> readFile(
        std::string_view path) const override;
};

[[nodiscard]] RuntimeDetection detectRuntime(const RuntimeProbe& probe);

} // namespace gamma
