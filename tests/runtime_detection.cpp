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
    bool exists(std::string_view p) const override {
        const auto k = std::string(p);
        return files.contains(k) || (markers.contains(k) && markers.at(k));
    }
    std::optional<std::string> readFile(std::string_view p) const override {
        const auto it = files.find(std::string(p));
        if (it == files.end()) return std::nullopt;
        return it->second;
    }
};
bool expect(gamma::RuntimeKind actual, gamma::RuntimeKind expected, const char* name) {
    const bool ok = actual == expected;
    std::cout << (ok ? "[PASS] " : "[FAIL] ") << name << '\n';
    return ok;
}
}
int main() {
    int failures = 0;
    {
        FakeProbe p; p.markers["/etc/initrd-release"] = true;
        failures += !expect(gamma::detectRuntime(p).kind, gamma::RuntimeKind::EarlyBoot, "initramfs marker");
    }
    {
        FakeProbe p; p.files["/etc/os-release"] = "ID=debian\n";
        p.markers["/run/initramfs"] = true;
        failures += !expect(gamma::detectRuntime(p).kind, gamma::RuntimeKind::InstalledSystem, "persistent initramfs directory on installed system");
    }
    {
        FakeProbe p; p.files["/proc/cmdline"] = "quiet splash boot=live";
        p.markers["/run/live/medium"] = true;
        const auto r = gamma::detectRuntime(p);
        failures += !expect(r.kind, gamma::RuntimeKind::LiveSession, "live boot and medium");
        if (r.confidence != 98) { std::cerr << "[FAIL] combined live confidence\n"; ++failures; }
    }
    {
        FakeProbe p; p.files["/etc/os-release"] = "ID=example\n";
        failures += !expect(gamma::detectRuntime(p).kind, gamma::RuntimeKind::InstalledSystem, "etc os-release");
    }
    {
        FakeProbe p; p.files["/usr/lib/os-release"] = "ID=example\n";
        const auto r = gamma::detectRuntime(p);
        failures += !expect(r.kind, gamma::RuntimeKind::InstalledSystem, "usr lib os-release fallback");
        if (r.evidence.empty() || r.evidence.front().find("/usr/lib/os-release") == std::string::npos) {
            std::cerr << "[FAIL] fallback evidence\n"; ++failures;
        }
    }
    {
        FakeProbe p; p.files["/proc/cmdline"] = "quiet systemd.unit=rescue.target";
        failures += !expect(gamma::detectRuntime(p).kind, gamma::RuntimeKind::Recovery, "recovery kernel option");
    }
    {
        FakeProbe p; p.markers["/run/recovery-mode"] = true; p.markers["/etc/initrd-release"] = true;
        failures += !expect(gamma::detectRuntime(p).kind, gamma::RuntimeKind::Recovery, "recovery priority");
    }
    {
        FakeProbe p; p.files["/proc/cmdline"] = "quiet archisobasedir=arch";
        p.markers["/run/archiso/bootmnt"] = true;
        failures += !expect(gamma::detectRuntime(p).kind, gamma::RuntimeKind::LiveSession, "Arch ISO marker");
    }
    {
        FakeProbe p; p.files["/proc/cmdline"] = "quiet rd.live.image";
        p.markers["/run/initramfs/live"] = true;
        failures += !expect(gamma::detectRuntime(p).kind, gamma::RuntimeKind::LiveSession, "Fedora live marker");
    }
    {
        FakeProbe p;
        failures += !expect(gamma::detectRuntime(p).kind, gamma::RuntimeKind::Unknown, "unknown fallback");
    }
    return failures == 0 ? 0 : 1;
}
