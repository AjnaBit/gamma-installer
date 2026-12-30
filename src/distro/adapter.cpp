#include "gamma/distro/adapter.hpp"
#include <filesystem>
#include <memory>
#include <utility>
#include <sstream>
namespace gamma {
namespace fs = std::filesystem;
const char* toString(Distribution d) noexcept {
    switch (d) {
    case Distribution::Debian: return "Debian";
    case Distribution::Ubuntu: return "Ubuntu";
    case Distribution::ArchLinux: return "Arch Linux";
    case Distribution::Fedora: return "Fedora";
    case Distribution::Alpine: return "Alpine Linux";
    case Distribution::VoidLinux: return "Void Linux";
    case Distribution::OpenSUSE: return "openSUSE";
    case Distribution::Gentoo: return "Gentoo";
    case Distribution::NixOS: return "NixOS";
    case Distribution::LinuxMint: return "Linux Mint";
    case Distribution::PopOS: return "Pop!_OS";
    case Distribution::ZorinOS: return "Zorin OS";
    case Distribution::ElementaryOS: return "elementary OS";
    case Distribution::MXLinux: return "MX Linux";
    case Distribution::Manjaro: return "Manjaro";
    case Distribution::EndeavourOS: return "EndeavourOS";
    case Distribution::ArtixLinux: return "Artix Linux";
    case Distribution::RockyLinux: return "Rocky Linux";
    case Distribution::AlmaLinux: return "AlmaLinux";
    case Distribution::CentOSStream: return "CentOS Stream";
    case Distribution::OracleLinux: return "Oracle Linux";
    case Distribution::Mageia: return "Mageia";
    case Distribution::OpenMandriva: return "OpenMandriva";
    case Distribution::Solus: return "Solus";
    case Distribution::ClearLinux: return "Clear Linux";
    case Distribution::PCLinuxOS: return "PCLinuxOS";
    case Distribution::Unknown: return "Unknown";
    }
    return "Unknown";
}
namespace {
class MarkerAdapter final : public DistributionAdapter {
public:
    MarkerAdapter(Distribution distro, std::string family,
                  std::vector<std::pair<std::string, std::string>> markers, int confidence)
        : distro_(distro), family_(std::move(family)),
          markers_(std::move(markers)), confidence_(confidence) {}
    Distribution distribution() const noexcept override { return distro_; }
    DistributionProfile inspect(const SourceProbe& probe, std::string_view root) const override {
        DistributionProfile result;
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
class OsReleaseAdapter final : public DistributionAdapter {
public:
    Distribution distribution() const noexcept override { return Distribution::Unknown; }
    DistributionProfile inspect(const SourceProbe& probe, std::string_view root) const override {
        const auto data = probe.readAt(
            (fs::path(std::string(root)) / "etc/os-release").string(), 0, 8192);
        if (!data) return {};
        std::string id;
        std::string name;
        std::istringstream lines(*data);
        std::string line;
        while (std::getline(lines, line)) {
            if (line.rfind("ID=", 0) == 0) id = line.substr(3);
            else if (line.rfind("NAME=", 0) == 0) name = line.substr(5);
        }
        const auto unquote = [](std::string& value) {
            if (value.size() >= 2 &&
                ((value.front() == '"' && value.back() == '"') ||
                 (value.front() == '\'' && value.back() == '\'')))
                value = value.substr(1, value.size() - 2);
        };
        unquote(id);
        unquote(name);
        Distribution distro = Distribution::Unknown;
        std::string family;
        if (id == "debian") { distro = Distribution::Debian; family = "Debian family"; }
        else if (id == "ubuntu") { distro = Distribution::Ubuntu; family = "Debian family"; }
        else if (id == "arch") { distro = Distribution::ArchLinux; family = "Arch family"; }
        else if (id == "fedora") { distro = Distribution::Fedora; family = "Fedora family"; }
        else if (id == "alpine") { distro = Distribution::Alpine; family = "Alpine family"; }
        else if (id == "void") { distro = Distribution::VoidLinux; family = "Void family"; }
        else if (id == "opensuse" || id == "opensuse-leap" ||
                 id == "opensuse-tumbleweed" || id == "sles") {
            distro = Distribution::OpenSUSE; family = "SUSE family";
        }
        else if (id == "gentoo") { distro = Distribution::Gentoo; family = "Gentoo family"; }
        else if (id == "nixos") { distro = Distribution::NixOS; family = "Nix family"; }
        else if (id == "linuxmint") { distro = Distribution::LinuxMint; family = "Debian family"; }
        else if (id == "pop") { distro = Distribution::PopOS; family = "Debian family"; }
        else if (id == "zorin") { distro = Distribution::ZorinOS; family = "Debian family"; }
        else if (id == "elementary") { distro = Distribution::ElementaryOS; family = "Debian family"; }
        else if (id == "mx") { distro = Distribution::MXLinux; family = "Debian family"; }
        else if (id == "manjaro") { distro = Distribution::Manjaro; family = "Arch family"; }
        else if (id == "endeavouros") { distro = Distribution::EndeavourOS; family = "Arch family"; }
        else if (id == "artix") { distro = Distribution::ArtixLinux; family = "Arch family"; }
        else if (id == "rocky") { distro = Distribution::RockyLinux; family = "RHEL family"; }
        else if (id == "almalinux") { distro = Distribution::AlmaLinux; family = "RHEL family"; }
        else if (id == "centos" && name.find("Stream") != std::string::npos) {
            distro = Distribution::CentOSStream; family = "RHEL family";
        }
        else if (id == "ol" || id == "oracle") { distro = Distribution::OracleLinux; family = "RHEL family"; }
        else if (id == "mageia") { distro = Distribution::Mageia; family = "RPM family"; }
        else if (id == "openmandriva") { distro = Distribution::OpenMandriva; family = "RPM family"; }
        else if (id == "solus") { distro = Distribution::Solus; family = "Independent"; }
        else if (id == "clear-linux-os") { distro = Distribution::ClearLinux; family = "Independent"; }
        else if (id == "pclinuxos") { distro = Distribution::PCLinuxOS; family = "RPM family"; }
        if (distro == Distribution::Unknown) return {};
        return {distro, family, 100, {"Exact ID field in /etc/os-release"}};
    }
};
DistributionRegistry::DistributionRegistry() {
    adapters_.emplace_back(std::make_unique<OsReleaseAdapter>());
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
DistributionProfile identifyDistribution(const SourceProbe& probe, std::string_view root) {
    return DistributionRegistry{}.inspect(probe, root);
}
} // namespace gamma
