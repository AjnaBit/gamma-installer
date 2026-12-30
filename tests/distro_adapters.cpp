#include "gamma/distro/adapter.hpp"
#include <iostream>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
namespace {
class FakeProbe final : public gamma::SourceProbe {
public:
    std::map<std::string, bool> dirs, paths;
    std::map<std::string, std::string> files;
    bool isRegularFile(std::string_view) const override { return false; }
    bool isDirectory(std::string_view p) const override {
        auto it = dirs.find(std::string(p)); return it != dirs.end() && it->second;
    }
    bool exists(std::string_view p) const override {
        auto it = paths.find(std::string(p)); return it != paths.end() && it->second;
    }
    std::optional<std::string> readAt(std::string_view p, std::uint64_t offset,
                                      std::size_t size) const override {
        auto it = files.find(std::string(p));
        if (it == files.end() || offset > it->second.size()) return std::nullopt;
        return it->second.substr(static_cast<std::size_t>(offset), size);
    }
};
bool check(bool ok, const char* name) {
    std::cout << (ok ? "[PASS] " : "[FAIL] ") << name << '\n';
    return ok;
}
}
int main() {
    FakeProbe p;
    int failures = 0;
    p.dirs["/debian"] = p.dirs["/ubuntu"] = p.dirs["/arch"] =
        p.dirs["/fedora"] = p.dirs["/empty"] = p.dirs["/installed"] =
        p.dirs["/alpine"] = p.dirs["/void"] = p.dirs["/suse"] =
        p.dirs["/gentoo"] = p.dirs["/nixos"] = true;
    p.files["/installed/etc/os-release"] = "NAME=Fedora Linux\nID=fedora\n";
    p.files["/alpine/etc/os-release"] = "ID=alpine\n";
    p.files["/void/etc/os-release"] = "ID=void\n";
    p.files["/suse/etc/os-release"] = "ID=opensuse-tumbleweed\n";
    p.files["/gentoo/etc/os-release"] = "ID=gentoo\n";
    p.files["/nixos/etc/os-release"] = "ID=nixos\n";
    p.paths["/debian/.disk/info"] = true;
    p.paths["/ubuntu/casper/filesystem.squashfs"] = true;
    p.paths["/ubuntu/.disk/info"] = true;
    p.paths["/arch/arch/x86_64/airootfs.sfs"] = true;
    p.paths["/fedora/images/install.img"] = true;
    failures += !check(gamma::identifyDistribution(p, "/debian").distribution == gamma::Distribution::Debian, "Debian adapter");
    failures += !check(gamma::identifyDistribution(p, "/ubuntu").distribution == gamma::Distribution::Ubuntu, "Ubuntu precedence");
    failures += !check(gamma::identifyDistribution(p, "/arch").distribution == gamma::Distribution::ArchLinux, "Arch adapter");
    failures += !check(gamma::identifyDistribution(p, "/fedora").distribution == gamma::Distribution::Fedora, "Fedora adapter");
    failures += !check(gamma::identifyDistribution(p, "/installed").distribution == gamma::Distribution::Fedora, "os-release Fedora detection");
    failures += !check(gamma::identifyDistribution(p, "/alpine").distribution == gamma::Distribution::Alpine, "Alpine detection");
    failures += !check(gamma::identifyDistribution(p, "/void").distribution == gamma::Distribution::VoidLinux, "Void detection");
    failures += !check(gamma::identifyDistribution(p, "/suse").distribution == gamma::Distribution::OpenSUSE, "openSUSE detection");
    failures += !check(gamma::identifyDistribution(p, "/gentoo").distribution == gamma::Distribution::Gentoo, "Gentoo detection");
    failures += !check(gamma::identifyDistribution(p, "/nixos").distribution == gamma::Distribution::NixOS, "NixOS detection");
    failures += !check(!gamma::identifyDistribution(p, "/empty").recognized(), "unknown remains unknown");
    failures += !check(!gamma::identifyDistribution(p, "/missing").recognized(), "non-directory rejected");
    const std::vector<std::pair<std::string, std::pair<std::string, gamma::Distribution>>> extra = {
        {"/mint", {"ID=linuxmint\n", gamma::Distribution::LinuxMint}},
        {"/pop", {"ID=pop\n", gamma::Distribution::PopOS}},
        {"/zorin", {"ID=zorin\n", gamma::Distribution::ZorinOS}},
        {"/elementary", {"ID=elementary\n", gamma::Distribution::ElementaryOS}},
        {"/mx", {"ID=mx\n", gamma::Distribution::MXLinux}},
        {"/manjaro", {"ID=manjaro\n", gamma::Distribution::Manjaro}},
        {"/endeavour", {"ID=endeavouros\n", gamma::Distribution::EndeavourOS}},
        {"/artix", {"ID=artix\n", gamma::Distribution::ArtixLinux}},
        {"/rocky", {"ID=rocky\n", gamma::Distribution::RockyLinux}},
        {"/alma", {"ID=almalinux\n", gamma::Distribution::AlmaLinux}},
        {"/centos-stream", {"NAME=CentOS Stream\nID=centos\n", gamma::Distribution::CentOSStream}},
        {"/oracle", {"ID=ol\n", gamma::Distribution::OracleLinux}},
        {"/mageia", {"ID=mageia\n", gamma::Distribution::Mageia}},
        {"/openmandriva", {"ID=openmandriva\n", gamma::Distribution::OpenMandriva}},
        {"/solus", {"ID=solus\n", gamma::Distribution::Solus}},
        {"/clear", {"ID=clear-linux-os\n", gamma::Distribution::ClearLinux}},
        {"/pclinuxos", {"ID=pclinuxos\n", gamma::Distribution::PCLinuxOS}}
    };
    for (const auto& [path, fixture] : extra) {
        p.dirs[path] = true;
        p.files[path + "/etc/os-release"] = fixture.first;
        failures += !check(gamma::identifyDistribution(p, path).distribution == fixture.second,
                           (path + " adapter").c_str());
    }
    p.dirs["/centos-linux"] = true;
    p.files["/centos-linux/etc/os-release"] = "NAME=CentOS Linux\nID=centos\n";
    failures += !check(!gamma::identifyDistribution(p, "/centos-linux").recognized(),
                       "CentOS Linux is not mislabeled as CentOS Stream");
    return failures == 0 ? 0 : 1;
}
