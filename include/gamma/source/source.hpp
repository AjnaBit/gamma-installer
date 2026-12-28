#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gamma {

enum class SourceKind { Unknown, IsoImage, Directory };

[[nodiscard]] const char* toString(SourceKind kind) noexcept;

struct SourceInspection {
    SourceKind kind{SourceKind::Unknown};
    std::string path;
    bool valid{false};
    std::string format;
    std::vector<std::string> evidence;
};

class SourceProbe {
public:
    virtual ~SourceProbe() = default;
    [[nodiscard]] virtual bool isRegularFile(std::string_view path) const = 0;
    [[nodiscard]] virtual bool isDirectory(std::string_view path) const = 0;
    [[nodiscard]] virtual bool exists(std::string_view path) const = 0;
    [[nodiscard]] virtual std::optional<std::string> readAt(
        std::string_view path, std::uint64_t offset, std::size_t size) const = 0;
};

class LinuxSourceProbe final : public SourceProbe {
public:
    [[nodiscard]] bool isRegularFile(std::string_view path) const override;
    [[nodiscard]] bool isDirectory(std::string_view path) const override;
    [[nodiscard]] bool exists(std::string_view path) const override;
    [[nodiscard]] std::optional<std::string> readAt(
        std::string_view path, std::uint64_t offset, std::size_t size) const override;
};

class SourceProvider {
public:
    virtual ~SourceProvider() = default;
    [[nodiscard]] virtual bool accepts(const SourceProbe& probe,
                                       std::string_view path) const = 0;
    [[nodiscard]] virtual SourceInspection inspect(
        const SourceProbe& probe, std::string_view path) const = 0;
};

class IsoImageProvider final : public SourceProvider {
public:
    [[nodiscard]] bool accepts(const SourceProbe& probe,
                               std::string_view path) const override;
    [[nodiscard]] SourceInspection inspect(
        const SourceProbe& probe, std::string_view path) const override;
};

class DirectoryProvider final : public SourceProvider {
public:
    [[nodiscard]] bool accepts(const SourceProbe& probe,
                               std::string_view path) const override;
    [[nodiscard]] SourceInspection inspect(
        const SourceProbe& probe, std::string_view path) const override;
};

class SourceRegistry {
public:
    SourceRegistry();
    [[nodiscard]] SourceInspection inspect(const SourceProbe& probe,
                                           std::string_view path) const;
private:
    std::vector<std::unique_ptr<SourceProvider>> providers_;
};

[[nodiscard]] SourceInspection inspectSource(const SourceProbe& probe,
                                             std::string_view path);

} // namespace gamma
