#pragma once
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace gamma {
struct BootstrapRequest {
    std::string distribution;
    std::string release;
    std::string targetRoot;
    std::string repository;
    std::vector<std::string> packages;
};
struct BootstrapCommand {
    std::string executable;
    std::vector<std::string> arguments;
    std::string purpose;
};
struct BootstrapFile {
    std::string relativePath;
    std::string content;
    unsigned mode{0644};
};
struct BootstrapPlan {
    std::string distribution;
    std::string backend;
    std::string targetRoot;
    std::vector<BootstrapCommand> commands;
    std::vector<BootstrapFile> files;
    std::vector<std::string> notes;
};
class BootstrapBackend {
public:
    virtual ~BootstrapBackend() = default;
    [[nodiscard]] virtual std::string_view id() const noexcept = 0;
    [[nodiscard]] virtual std::optional<BootstrapPlan> makePlan(
        const BootstrapRequest& request, std::string& error) const = 0;
};
class BootstrapRegistry {
public:
    bool registerBackend(std::unique_ptr<BootstrapBackend> backend);
    [[nodiscard]] const BootstrapBackend* find(std::string_view id) const noexcept;
    [[nodiscard]] std::vector<std::string> ids() const;
private:
    std::vector<std::unique_ptr<BootstrapBackend>> backends_;
};
[[nodiscard]] BootstrapRegistry makeDefaultBootstrapRegistry();
[[nodiscard]] std::optional<BootstrapPlan> createBootstrapPlan(
    const BootstrapRequest& request, std::string& error);
[[nodiscard]] std::string renderBootstrapCommand(const BootstrapCommand& command);
[[nodiscard]] bool validateBootstrapTarget(
    std::string_view target, std::string& canonicalTarget, std::string& error);
[[nodiscard]] int executeBootstrapPlan(
    const BootstrapPlan& plan, std::string_view confirmation, std::string& error);
} // namespace gamma
