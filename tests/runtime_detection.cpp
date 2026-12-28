#include "gamma/runtime/detector.hpp"

#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace {

class FakeProbe final : public gamma::RuntimeProbe {
public:
    std::map<std::string, std::string> files;
    std::map<std::string, bool> markers;

    [[nodiscard]] bool exists(std::string_view path) const override {
        const auto key = std::string(path);
        return files.contains(key) ||
               (markers.contains(key) && markers.at(key));
    }

    [[nodiscard]] std::optional<std::string> readFile(
        std::string_view path) const override {
        const auto it = files.find(std::string(path));
        if (it == files.end()) {
            return std::nullopt;
        }
        return it->second;
    }
};

bool expect(gamma::RuntimeKind actual, gamma::RuntimeKind expected,
            const char* testName) {
    if (actual == expected) {
        std::cout << "[PASS] " << testName << '\n';
        return true;
    }
    std::cerr << "[FAIL] " << testName << '\n';
    return false;
}

} // namespace

int main() {
    int failures = 0;

    {
        FakeProbe probe;
        probe.markers["/etc/initrd-release"] = true;
        const auto result = gamma::detectRuntime(probe);
        failures += !expect(result.kind, gamma::RuntimeKind::EarlyBoot,
                            "initramfs marker");
    }

    {
        FakeProbe probe;
        probe.files["/proc/cmdline"] = "quiet splash boot=live";
        probe.markers["/run/live/medium"] = true;
        const auto result = gamma::detectRuntime(probe);
        failures += !expect(result.kind, gamma::RuntimeKind::LiveSession,
                            "live boot and medium markers");
        if (result.confidence != 98) {
            std::cerr << "[FAIL] combined live confidence\n";
            ++failures;
        }
    }

    {
        FakeProbe probe;
        probe.files["/etc/os-release"] = "ID=example\n";
        const auto result = gamma::detectRuntime(probe);
        failures += !expect(result.kind, gamma::RuntimeKind::InstalledSystem,
                            "installed system marker");
    }

    {
        FakeProbe probe;
        probe.files["/proc/cmdline"] = "quiet systemd.unit=rescue.target";
        const auto result = gamma::detectRuntime(probe);
        failures += !expect(result.kind, gamma::RuntimeKind::Recovery,
                            "recovery kernel option");
    }

    {
        FakeProbe probe;
        probe.markers["/run/recovery-mode"] = true;
        probe.markers["/etc/initrd-release"] = true;
        const auto result = gamma::detectRuntime(probe);
        failures += !expect(result.kind, gamma::RuntimeKind::Recovery,
                            "recovery priority over initramfs");
    }


    {
        FakeProbe probe;
        probe.files["/proc/cmdline"] = "quiet archisobasedir=arch archisolabel=ARCH_2026";
        probe.markers["/run/archiso/bootmnt"] = true;
        const auto result = gamma::detectRuntime(probe);
        failures += !expect(result.kind, gamma::RuntimeKind::LiveSession,
                            "Arch ISO live marker");
    }

    {
        FakeProbe probe;
        probe.files["/proc/cmdline"] = "quiet rd.live.image";
        probe.markers["/run/initramfs/live"] = true;
        const auto result = gamma::detectRuntime(probe);
        failures += !expect(result.kind, gamma::RuntimeKind::LiveSession,
                            "Fedora live image markers");
    }

    {
        FakeProbe probe;
        const auto result = gamma::detectRuntime(probe);
        failures += !expect(result.kind, gamma::RuntimeKind::Unknown,
                            "unknown environment fallback");
    }

    return failures == 0 ? 0 : 1;
}
