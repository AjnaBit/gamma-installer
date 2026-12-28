#include "gamma/distro/adapter.hpp"

#include <filesystem>
#include <memory>

namespace gamma {
namespace fs = std::filesystem;

const char* toString(Distribution d) noexcept {
    switch (d) {
    case Distribution::Debian: return "Debian";
    case Distribution::Ubuntu: return "Ubuntu";
    case Distribution::ArchLinux: return "Arch Linux";
    case Distribution::Fedora: return "Fedora";
    case Distribution::Unknown: return "Unknown";
    }
    return "Unknown";
}

namespace {
class MarkerAdapter final : public DistributionAdapter {
public:
    MarkerAdapter(Distribution distro, std::string family,
                  std::vector<std::pair<std::string, std::string>> markers,
                  int confidence)
        : distro_(distro), family_(std::move(family)),
          markers_(std::move(markers)), confidence_(confidence) {}

    Distribution distribution() const noexcept override { return distro_; }

    DistributionProfile inspect(const SourceProbe& probe,
                                std::string_view root) const override {
        DistributionProfile result;
        result.distribution = Distribution::Unknown;
        const fs::path base{std::string(root)};
        for (const auto& [relative, label] : markers_) {
            if (probe.exists((base / relative).string())) {
                result.distribution = distro_;
                result.family = family_;
                result.confidence = confidence_;
                result.evidence.push_back(label);
                return result;
            }
        }
        return result;
    }
private:
    Distribution distro_;
    std::string family_;
    std::vector<std::pair<std::string, std::string>> markers_;
    int confidence_;
};
}

DistributionRegistry::DistributionRegistry() {
    // Order matters: Ubuntu's Casper marker is more specific than Debian's .disk metadata.
    adapters_.emplace_back(std::make_unique<MarkerAdapter>(
        Distribution::Ubuntu, "Debian family",
        std::vector<std::pair<std::string, std::string>>{
            {"casper/filesystem.squashfs", "Ubuntu Casper live filesystem"},
            {"casper/filesystem.manifest", "Ubuntu Casper package manifest"}}, 95));
    adapters_.emplace_back(std::make_unique<MarkerAdapter>(
        Distribution::ArchLinux, "Arch family",
        std::vector<std::pair<std::string, std::string>>{
            {"arch/x86_64/airootfs.sfs", "ArchISO x86_64 root filesystem"},
            {"arch/aarch64/airootfs.sfs", "ArchISO aarch64 root filesystem"}}, 95));
    adapters_.emplace_back(std::make_unique<MarkerAdapter>(
        Distribution::Fedora, "Fedora family",
        std::vector<std::pair<std::string, std::string>>{
            {"images/install.img", "Fedora Anaconda installation image"},
            {".treeinfo", "Fedora tree metadata"}}, 90));
    adapters_.emplace_back(std::make_unique<MarkerAdapter>(
        Distribution::Debian, "Debian family",
        std::vector<std::pair<std::string, std::string>>{
            {".disk/info", "Debian .disk release metadata"},
            {"dists/stable/Release", "Debian stable repository metadata"}}, 90));
}

DistributionProfile DistributionRegistry::inspect(
    const SourceProbe& probe, std::string_view root) const {
    if (!probe.isDirectory(root)) return {};
    for (const auto& adapter : adapters_) {
        auto result = adapter->inspect(probe, root);
        if (result.recognized()) return result;
    }
    return {};
}

DistributionProfile identifyDistribution(const SourceProbe& probe,
                                         std::string_view root) {
    return DistributionRegistry{}.inspect(probe, root);
}

} // namespace gamma
