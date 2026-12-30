#pragma once
#include "gamma/source/source.hpp"
#include <memory>
#include <string>
#include <string_view>
#include <vector>
namespace gamma {
enum class Distribution {
    Unknown, Debian, Ubuntu, ArchLinux, Fedora, Alpine, VoidLinux,
    OpenSUSE, Gentoo, NixOS,
    LinuxMint, PopOS, ZorinOS, ElementaryOS, MXLinux,
    Manjaro, EndeavourOS, ArtixLinux,
    RockyLinux, AlmaLinux, CentOSStream, OracleLinux,
    Mageia, OpenMandriva, Solus, ClearLinux, PCLinuxOS
};
[[nodiscard]] const char* toString(Distribution distribution) noexcept;
struct DistributionProfile {
    Distribution distribution{Distribution::Unknown};
    std::string family;
    int confidence{0};
    std::vector<std::string> evidence;
    [[nodiscard]] bool recognized() const noexcept {
        return distribution != Distribution::Unknown;
    }
};
class DistributionAdapter {
public:
    virtual ~DistributionAdapter() = default;
    [[nodiscard]] virtual Distribution distribution() const noexcept = 0;
    [[nodiscard]] virtual DistributionProfile inspect(
        const SourceProbe& probe, std::string_view root) const = 0;
};
class DistributionRegistry {
public:
    DistributionRegistry();
    [[nodiscard]] DistributionProfile inspect(
        const SourceProbe& probe, std::string_view root) const;
private:
    std::vector<std::unique_ptr<DistributionAdapter>> adapters_;
};
[[nodiscard]] DistributionProfile identifyDistribution(
    const SourceProbe& probe, std::string_view root);
} // namespace gamma
