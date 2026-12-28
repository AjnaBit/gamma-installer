#include "gamma/runtime/detector.hpp"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iterator>
#include <system_error>

namespace gamma {
namespace fs = std::filesystem;
namespace {
bool hasToken(const std::string& line, const std::string& expected) {
    std::istringstream stream(line);
    std::string token;
    while (stream >> token) if (token == expected) return true;
    return false;
}
bool hasRecoveryToken(const std::string& line) {
    std::istringstream stream(line);
    std::string token;
    while (stream >> token) {
        if (token == "single" || token == "rescue" || token == "emergency" ||
            token == "rd.break" || token == "rd.emergency" ||
            token == "systemd.unit=rescue.target" ||
            token == "systemd.unit=emergency.target" ||
            token == "rd.systemd.unit=rescue.target" ||
            token == "rd.systemd.unit=emergency.target") return true;
    }
    return false;
}
void addEvidence(RuntimeDetection& result, const char* evidence) {
    result.evidence.emplace_back(evidence);
}
}

bool LinuxRuntimeProbe::exists(std::string_view path) const {
    std::error_code error;
    return fs::exists(fs::path(std::string(path)), error) && !error;
}
std::optional<std::string> LinuxRuntimeProbe::readFile(std::string_view path) const {
    std::ifstream file{std::string(path)};
    if (!file) return std::nullopt;
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

RuntimeDetection detectRuntime(const RuntimeProbe& probe) {
    RuntimeDetection result;
    const auto cmdline = probe.readFile("/proc/cmdline").value_or("");
    if (probe.exists("/run/recovery-mode") || probe.exists("/etc/recovery-release") ||
        hasRecoveryToken(cmdline)) {
        result.kind = RuntimeKind::Recovery;
        result.confidence = 95;
        if (probe.exists("/run/recovery-mode")) addEvidence(result, "recovery marker: /run/recovery-mode");
        if (probe.exists("/etc/recovery-release")) addEvidence(result, "recovery marker: /etc/recovery-release");
        if (hasRecoveryToken(cmdline)) addEvidence(result, "recovery-related kernel command-line option");
        return result;
    }
    if (probe.exists("/etc/initrd-release") || probe.exists("/run/initramfs")) {
        result.kind = RuntimeKind::EarlyBoot;
        result.confidence = 95;
        if (probe.exists("/etc/initrd-release")) addEvidence(result, "initramfs marker: /etc/initrd-release");
        if (probe.exists("/run/initramfs")) addEvidence(result, "initramfs runtime directory: /run/initramfs");
        return result;
    }

    const bool liveBoot = hasToken(cmdline, "boot=live") || hasToken(cmdline, "rd.live.image");
    const bool liveRoot = cmdline.find("root=live:") != std::string::npos;
    const bool liveMedium = probe.exists("/run/live/medium") ||
        probe.exists("/lib/live/mount/medium") || probe.exists("/run/casper") ||
        probe.exists("/run/archiso/bootmnt") || probe.exists("/run/initramfs/live") ||
        probe.exists("/run/LiveOS");
    if (liveBoot || liveRoot || liveMedium) {
        result.kind = RuntimeKind::LiveSession;
        result.confidence = ((liveBoot || liveRoot) && liveMedium) ? 98 : 82;
        if (hasToken(cmdline, "boot=live")) addEvidence(result, "kernel command line contains boot=live");
        if (hasToken(cmdline, "rd.live.image")) addEvidence(result, "kernel command line contains rd.live.image");
        if (liveRoot) addEvidence(result, "kernel command line contains a live root source");
        if (probe.exists("/run/live/medium")) addEvidence(result, "live medium marker: /run/live/medium");
        if (probe.exists("/lib/live/mount/medium")) addEvidence(result, "live medium marker: /lib/live/mount/medium");
        if (probe.exists("/run/casper")) addEvidence(result, "Casper runtime marker: /run/casper");
        if (probe.exists("/run/archiso/bootmnt")) addEvidence(result, "Arch ISO runtime marker: /run/archiso/bootmnt");
        if (probe.exists("/run/initramfs/live")) addEvidence(result, "Fedora-style live image marker: /run/initramfs/live");
        if (probe.exists("/run/LiveOS")) addEvidence(result, "LiveOS runtime marker: /run/LiveOS");
        return result;
    }

    if (probe.exists("/etc/os-release") || probe.exists("/usr/lib/os-release")) {
        result.kind = RuntimeKind::InstalledSystem;
        result.confidence = 70;
        if (probe.exists("/etc/os-release")) addEvidence(result, "operating-system marker: /etc/os-release");
        else addEvidence(result, "operating-system marker: /usr/lib/os-release");
        return result;
    }
    result.evidence.emplace_back("no recognized runtime markers were found");
    return result;
}
} // namespace gamma
