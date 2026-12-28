#include "gamma/source/source.hpp"

#include <array>
#include <filesystem>
#include <fstream>

namespace gamma {
namespace fs = std::filesystem;

const char* toString(SourceKind kind) noexcept {
    switch (kind) {
    case SourceKind::IsoImage: return "ISO image";
    case SourceKind::Directory: return "source directory";
    case SourceKind::Unknown: return "unknown";
    }
    return "unknown";
}

bool LinuxSourceProbe::isRegularFile(std::string_view path) const {
    std::error_code ec;
    return fs::is_regular_file(fs::path(path), ec) && !ec;
}

bool LinuxSourceProbe::isDirectory(std::string_view path) const {
    std::error_code ec;
    return fs::is_directory(fs::path(path), ec) && !ec;
}

bool LinuxSourceProbe::exists(std::string_view path) const {
    std::error_code ec;
    return fs::exists(fs::path(path), ec) && !ec;
}

std::optional<std::string> LinuxSourceProbe::readAt(
    std::string_view path, std::uint64_t offset, std::size_t size) const {
    std::ifstream file{std::string(path), std::ios::binary};
    if (!file) return std::nullopt;
    file.seekg(static_cast<std::streamoff>(offset));
    if (!file) return std::nullopt;
    std::string data(size, '\0');
    file.read(data.data(), static_cast<std::streamsize>(size));
    data.resize(static_cast<std::size_t>(file.gcount()));
    if (data.empty()) return std::nullopt;
    return data;
}

bool IsoImageProvider::accepts(const SourceProbe& probe,
                               std::string_view path) const {
    return probe.isRegularFile(path);
}

SourceInspection IsoImageProvider::inspect(
    const SourceProbe& probe, std::string_view path) const {
    SourceInspection result;
    result.kind = SourceKind::IsoImage;
    result.path = std::string(path);
    const auto descriptor = probe.readAt(path, 32769, 5);
    if (descriptor && *descriptor == "CD001") {
        result.valid = true;
        result.format = "ISO 9660";
        result.evidence.emplace_back("ISO 9660 primary volume descriptor identifier found at sector 16");
    } else {
        result.evidence.emplace_back("regular file is not recognized as an ISO 9660 image");
    }
    return result;
}

bool DirectoryProvider::accepts(const SourceProbe& probe,
                                std::string_view path) const {
    return probe.isDirectory(path);
}

SourceInspection DirectoryProvider::inspect(
    const SourceProbe& probe, std::string_view path) const {
    SourceInspection result;
    result.kind = SourceKind::Directory;
    result.path = std::string(path);
    struct Marker { const char* relative; const char* label; };
    constexpr std::array markers{
        Marker{".disk/info", "Debian-family .disk/info metadata"},
        Marker{"live/filesystem.squashfs", "Debian live filesystem image"},
        Marker{"casper/filesystem.squashfs", "Ubuntu-family Casper filesystem image"},
        Marker{"images/install.img", "Fedora-style install image"},
        Marker{"arch/x86_64/airootfs.sfs", "Arch-style live root filesystem"}
    };
    for (const auto& marker : markers) {
        const auto candidate = (fs::path(path) / marker.relative).string();
        if (probe.exists(candidate)) {
            result.valid = true;
            result.evidence.emplace_back(marker.label);
        }
    }
    if (!result.valid) {
        result.evidence.emplace_back("directory contains no recognized Linux installation-source markers");
    }
    result.format = result.valid ? "recognized Linux source layout" : "unrecognized directory";
    return result;
}

SourceRegistry::SourceRegistry() {
    providers_.emplace_back(std::make_unique<IsoImageProvider>());
    providers_.emplace_back(std::make_unique<DirectoryProvider>());
}

SourceInspection SourceRegistry::inspect(const SourceProbe& probe,
                                         std::string_view path) const {
    for (const auto& provider : providers_) {
        if (provider->accepts(probe, path)) return provider->inspect(probe, path);
    }
    SourceInspection result;
    result.path = std::string(path);
    result.evidence.emplace_back("path is neither a regular file nor a directory");
    return result;
}

SourceInspection inspectSource(const SourceProbe& probe, std::string_view path) {
    return SourceRegistry{}.inspect(probe, path);
}

} // namespace gamma
