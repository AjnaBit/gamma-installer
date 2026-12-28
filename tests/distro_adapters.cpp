#include "gamma/distro/adapter.hpp"

#include <iostream>
#include <map>
#include <string>
#include <string_view>

namespace {
class FakeProbe final : public gamma::SourceProbe {
public:
    std::map<std::string, bool> dirs, paths;\n    std::map<std::string, std::string> files;
    bool isRegularFile(std::string_view) const override { return false; }
    bool isDirectory(std::string_view p) const override {
        auto it = dirs.find(std::string(p)); return it != dirs.end() && it->second;
    }
    bool exists(std::string_view p) const override {
        auto it = paths.find(std::string(p)); return it != paths.end() && it->second;
    }
    std::optional<std::string> readAt(std::string_view, std::uint64_t,
                                      std::size_t) const override { return std::nullopt; }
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
        p.dirs["/fedora"] = p.dirs["/empty"] = true;
    p.paths["/debian/.disk/info"] = true;
    p.paths["/ubuntu/casper/filesystem.squashfs"] = true;
    p.paths["/ubuntu/.disk/info"] = true; // Ubuntu must win over generic Debian marker.
    p.paths["/arch/arch/x86_64/airootfs.sfs"] = true;
    p.paths["/fedora/images/install.img"] = true;

    failures += !check(gamma::identifyDistribution(p, "/debian").distribution ==
                       gamma::Distribution::Debian, "Debian adapter");
    failures += !check(gamma::identifyDistribution(p, "/ubuntu").distribution ==
                       gamma::Distribution::Ubuntu, "Ubuntu-specific adapter precedence");
    failures += !check(gamma::identifyDistribution(p, "/arch").distribution ==
                       gamma::Distribution::ArchLinux, "Arch Linux adapter");
    failures += !check(gamma::identifyDistribution(p, "/fedora").distribution ==
                       gamma::Distribution::Fedora, "Fedora adapter");
    failures += !check(gamma::identifyDistribution(p, "/installed").distribution ==\n                       gamma::Distribution::Fedora, "installed system os-release detection");\n    failures += !check(!gamma::identifyDistribution(p, "/empty").recognized(),
                       "unknown source remains unknown");
    failures += !check(!gamma::identifyDistribution(p, "/missing").recognized(),
                       "non-directory rejected");
    return failures == 0 ? 0 : 1;
}
