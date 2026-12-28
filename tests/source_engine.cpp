#include "gamma/source/source.hpp"

#include <iostream>
#include <map>
#include <string>
#include <string_view>

namespace {
class FakeProbe final : public gamma::SourceProbe {
public:
    std::map<std::string, std::string> files;
    std::map<std::string, bool> directories;
    std::map<std::string, bool> paths;
    bool isRegularFile(std::string_view p) const override { return files.contains(std::string(p)); }
    bool isDirectory(std::string_view p) const override {
        const auto it = directories.find(std::string(p));
        return it != directories.end() && it->second;
    }
    bool exists(std::string_view p) const override {
        const auto it = paths.find(std::string(p));
        return it != paths.end() && it->second;
    }
    std::optional<std::string> readAt(std::string_view p, std::uint64_t offset,
                                      std::size_t size) const override {
        const auto it = files.find(std::string(p));
        if (it == files.end() || offset > it->second.size()) return std::nullopt;
        return it->second.substr(static_cast<std::size_t>(offset), size);
    }
};
bool check(bool condition, const char* name) {
    std::cout << (condition ? "[PASS] " : "[FAIL] ") << name << '\n';
    return condition;
}
}

int main() {
    int failed = 0;
    FakeProbe probe;
    std::string iso(32769, '\0');
    iso += "CD001";
    probe.files["/images/debian.iso"] = iso;
    auto result = gamma::inspectSource(probe, "/images/debian.iso");
    failed += !check(result.valid && result.kind == gamma::SourceKind::IsoImage,
                     "ISO 9660 image recognized");

    probe.files["/images/not-iso.bin"] = "not an ISO";
    result = gamma::inspectSource(probe, "/images/not-iso.bin");
    failed += !check(!result.valid && result.kind == gamma::SourceKind::IsoImage,
                     "unrecognized regular file rejected");

    probe.directories["/sources/debian"] = true;
    probe.paths["/sources/debian/.disk/info"] = true;
    result = gamma::inspectSource(probe, "/sources/debian");
    failed += !check(result.valid && result.kind == gamma::SourceKind::Directory,
                     "Debian source directory recognized");

    probe.directories["/sources/fedora"] = true;
    probe.paths["/sources/fedora/images/install.img"] = true;
    result = gamma::inspectSource(probe, "/sources/fedora");
    failed += !check(result.valid, "Fedora-style source directory recognized");

    probe.directories["/sources/arch"] = true;
    probe.paths["/sources/arch/arch/x86_64/airootfs.sfs"] = true;
    result = gamma::inspectSource(probe, "/sources/arch");
    failed += !check(result.valid, "Arch-style source directory recognized");

    probe.directories["/sources/empty"] = true;
    result = gamma::inspectSource(probe, "/sources/empty");
    failed += !check(!result.valid, "empty directory rejected");

    result = gamma::inspectSource(probe, "/missing");
    failed += !check(result.kind == gamma::SourceKind::Unknown,
                     "unknown path rejected");

    return failed == 0 ? 0 : 1;
}
