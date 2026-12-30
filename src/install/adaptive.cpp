#include "gamma/install/adaptive.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace gamma {
namespace fs = std::filesystem;
namespace {

std::string readFile(const fs::path& path) {
    std::ifstream input(path);
    if (!input) return {};
    return std::string(std::istreambuf_iterator<char>(input),
                       std::istreambuf_iterator<char>());
}

bool safeUsername(std::string_view name) {
    if (name.empty() || name.size() > 32 ||
        !(std::isalpha(static_cast<unsigned char>(name.front())) || name.front() == '_'))
        return false;
    for (const unsigned char c : name)
        if (!(std::isalnum(c) || c == '_' || c == '-')) return false;
    return true;
}

bool targetHasPackage(const fs::path& root, const std::string& package) {
    const std::string status = readFile(root / "var/lib/dpkg/status");
    std::istringstream input(status);
    std::string line;
    bool nameMatches = false;
    bool installed = false;
    while (std::getline(input, line)) {
        if (line.empty()) {
            if (nameMatches && installed) return true;
            nameMatches = false;
            installed = false;
            continue;
        }
        if (line.rfind("Package: ", 0) == 0)
            nameMatches = line.substr(9) == package;
        else if (line.rfind("Status: ", 0) == 0)
            installed = line.find("install ok installed") != std::string::npos;
    }
    return nameMatches && installed;
}

bool targetHasService(const fs::path& root, const std::string& service) {
    for (const auto* base : {"lib/systemd/system", "usr/lib/systemd/system",
                             "etc/systemd/system"}) {
        std::error_code ec;
        if (fs::is_regular_file(root / base / service, ec) && !ec) return true;
    }
    return false;
}

bool writeFileAtomic(const fs::path& path, const std::string& content,
                     unsigned mode, std::string& error) {
    std::error_code ec;
    const auto status = fs::symlink_status(path, ec);
    if (!ec && fs::is_symlink(status)) {
        error = "Refusing to replace a symbolic link: " + path.string();
        return false;
    }
    ec.clear();
    fs::create_directories(path.parent_path(), ec);
    if (ec) {
        error = "Cannot create " + path.parent_path().string() + ": " + ec.message();
        return false;
    }
    const fs::path temporary = path.string() + ".gamma-tmp-" + std::to_string(getpid());
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) {
            error = "Cannot write temporary file: " + temporary.string();
            return false;
        }
        output << content;
        output.flush();
        if (!output) {
            error = "Failed while writing: " + temporary.string();
            output.close();
            fs::remove(temporary, ec);
            return false;
        }
    }
    if (chmod(temporary.c_str(), static_cast<mode_t>(mode)) != 0) {
        error = "Cannot set permissions on " + temporary.string();
        fs::remove(temporary, ec);
        return false;
    }
    fs::rename(temporary, path, ec);
    if (ec) {
        error = "Cannot replace " + path.string() + ": " + ec.message();
        fs::remove(temporary, ec);
        return false;
    }
    return true;
}

int runSystemctlRoot(const fs::path& root, const char* action,
                     const std::string& service) {
    const std::string rootArg = "--root=" + root.string();
    const pid_t child = fork();
    if (child < 0) return 125;
    if (child == 0) {
        execlp("systemctl", "systemctl", rootArg.c_str(), action,
               service.c_str(), static_cast<char*>(nullptr));
        _exit(errno == ENOENT ? 127 : 126);
    }
    int status = 0;
    while (waitpid(child, &status, 0) < 0) {
        if (errno == EINTR) continue;
        return 125;
    }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return 125;
}

void setServiceState(const fs::path& root, const std::string& service,
                     bool enabled) {
    if (!targetHasService(root, service)) {
        std::cout << "[Gamma Adaptive] " << service << " is not installed; skipping.\n";
        return;
    }
    if (runSystemctlRoot(root, enabled ? "enable" : "disable", service) != 0)
        std::cout << "[Gamma Adaptive] Could not "
                  << (enabled ? "enable " : "disable ") << service
                  << "; leaving the remaining tuning steps intact.\n";
}

bool readTargetUser(const fs::path& root, const std::string& username,
                    uid_t& uid, gid_t& gid) {
    std::ifstream input(root / "etc/passwd");
    std::string line;
    while (std::getline(input, line)) {
        std::istringstream fields(line);
        std::string name, password, uidText, gidText;
        if (!std::getline(fields, name, ':') ||
            !std::getline(fields, password, ':') ||
            !std::getline(fields, uidText, ':') ||
            !std::getline(fields, gidText, ':') || name != username) continue;
        try {
            uid = static_cast<uid_t>(std::stoul(uidText));
            gid = static_cast<gid_t>(std::stoul(gidText));
            return true;
        } catch (...) {
            return false;
        }
    }
    return false;
}

void migrateMokshaConfig(const fs::path& root, const std::string& username) {
    const fs::path source("/home/gamma/.e");
    if (!fs::is_directory(source)) {
        std::cout << "[Gamma Adaptive] No live Moksha profile found; migration skipped.\n";
        return;
    }
    const fs::path home = root / "home" / username;
    std::error_code ec;
    if (!fs::is_directory(home, ec) || ec || fs::is_symlink(fs::symlink_status(home, ec))) {
        std::cout << "[Gamma Adaptive] Target home directory is unavailable; migration skipped.\n";
        return;
    }
    const fs::path destination = home / ".e";
    if (fs::exists(destination, ec) || ec) {
        std::cout << "[Gamma Adaptive] Target .e already exists; preserving it.\n";
        return;
    }
    uid_t uid = 0;
    gid_t gid = 0;
    if (!readTargetUser(root, username, uid, gid)) {
        std::cout << "[Gamma Adaptive] Target user was not found in /etc/passwd; migration skipped.\n";
        return;
    }
    fs::copy(source, destination,
             fs::copy_options::recursive | fs::copy_options::copy_symlinks, ec);
    if (ec) {
        std::cout << "[Gamma Adaptive] Moksha migration failed: " << ec.message() << '\n';
        return;
    }
    if (lchown(destination.c_str(), uid, gid) != 0)
        std::cout << "[Gamma Adaptive] Could not set ownership on " << destination << '\n';
    for (fs::recursive_directory_iterator it(destination,
             fs::directory_options::none, ec), end; !ec && it != end; it.increment(ec)) {
        const auto path = it->path();
        const int result = fs::is_symlink(it->symlink_status(ec))
            ? lchown(path.c_str(), uid, gid) : chown(path.c_str(), uid, gid);
        if (result != 0)
            std::cout << "[Gamma Adaptive] Could not set ownership on " << path << '\n';
    }
    if (ec)
        std::cout << "[Gamma Adaptive] Could not fully walk the copied Moksha profile: "
                  << ec.message() << '\n';
    else
        std::cout << "[Gamma Adaptive] Moksha profile migrated to " << username << ".\n";
}

} // namespace

AdaptiveHardware detectAdaptiveHardware() {
    AdaptiveHardware hardware;
    const std::string meminfo = readFile("/proc/meminfo");
    const auto marker = meminfo.find("MemTotal:");
    if (marker != std::string::npos) {
        std::istringstream line(meminfo.substr(marker + 9));
        std::uint64_t kb = 0;
        if (line >> kb) hardware.ramMb = kb / 1024;
    }
    const long processors = sysconf(_SC_NPROCESSORS_ONLN);
    hardware.cpuThreads = processors > 0 ? static_cast<unsigned>(processors) : 1U;

    std::error_code ec;
    const fs::path powerSupply("/sys/class/power_supply");
    if (fs::is_directory(powerSupply, ec) && !ec) {
        for (fs::directory_iterator it(powerSupply, ec), end;
             !ec && it != end; it.increment(ec)) {
            if (it->path().filename().string().rfind("BAT", 0) == 0 &&
                fs::is_directory(it->path(), ec)) {
                hardware.hasBattery = true;
                break;
            }
        }
    }

    std::vector<bool> rotational;
    const fs::path block("/sys/block");
    ec.clear();
    if (fs::is_directory(block, ec) && !ec) {
        for (fs::directory_iterator it(block, ec), end;
             !ec && it != end; it.increment(ec)) {
            const std::string name = it->path().filename().string();
            if (name.rfind("loop", 0) == 0 || name.rfind("ram", 0) == 0 ||
                name.rfind("zram", 0) == 0 || name.rfind("dm-", 0) == 0)
                continue;
            const std::string value = readFile(it->path() / "queue/rotational");
            const auto first = value.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) continue;
            const std::string clean = value.substr(first);
            if (clean.rfind("0", 0) == 0) rotational.push_back(false);
            else if (clean.rfind("1", 0) == 0) rotational.push_back(true);
        }
    }
    if (rotational.empty()) hardware.storage = "unknown";
    else if (std::all_of(rotational.begin(), rotational.end(), [](bool value) { return value; }))
        hardware.storage = "hdd";
    else if (std::none_of(rotational.begin(), rotational.end(), [](bool value) { return value; }))
        hardware.storage = "ssd";
    else hardware.storage = "mixed";
    return hardware;
}

AdaptiveTuningDecision makeAdaptiveTuningDecision(const AdaptiveHardware& hardware) {
    AdaptiveTuningDecision decision;
    if (hardware.ramMb == 0) {
        decision.profile = "unknown";
        decision.zramPercent = 0;
        return decision;
    }
    if (hardware.ramMb <= 512) {
        decision.profile = "ultra_low";
        decision.zramPercent = 300;
    } else if (hardware.ramMb <= 1024) {
        decision.profile = "low";
        decision.zramPercent = 150;
    } else if (hardware.ramMb <= 2048) {
        decision.profile = "balanced";
        decision.zramPercent = 100;
    } else {
        decision.profile = "standard";
        decision.zramPercent = hardware.ramMb <= 4096 ? 75 : 50;
    }
    decision.enableTlp = hardware.hasBattery;
    decision.disablePreload = hardware.ramMb <= 1024;
    decision.configureEarlyoom = hardware.ramMb <= 1024;
    return decision;
}

std::string renderAdaptiveTuningConfig(
    const AdaptiveHardware& hardware, const AdaptiveTuningDecision& decision) {
    std::ostringstream out;
    out << "GAMMA_TUNING=adaptive\n"
        << "GAMMA_COMPATIBILITY=aggressive-safe\n"
        << "GAMMA_APPLICATION=both\n"
        << "PROFILE=" << decision.profile << '\n'
        << "RAM_MB=" << hardware.ramMb << '\n'
        << "CPU_THREADS=" << hardware.cpuThreads << '\n'
        << "BATTERY=" << (hardware.hasBattery ? "yes" : "no") << '\n'
        << "STORAGE=" << hardware.storage << '\n';
    return out.str();
}

bool applyGammaAdaptiveTuning(std::string_view targetRoot,
                              std::string_view username,
                              const AdaptiveHardware& hardware,
                              std::string& error) {
    if (geteuid() != 0) {
        error = "Gamma Adaptive Tuning requires root privileges.";
        return false;
    }
    if (!safeUsername(username)) {
        error = "Gamma Adaptive Tuning received an invalid target username.";
        return false;
    }
    const fs::path input{std::string(targetRoot)};
    if (!input.is_absolute()) {
        error = "Gamma Adaptive Tuning target must be an absolute path.";
        return false;
    }
    std::error_code ec;
    if (fs::is_symlink(fs::symlink_status(input, ec)) || ec) {
        error = "Gamma Adaptive Tuning target must not be a symbolic link.";
        return false;
    }
    const fs::path root = fs::canonical(input, ec);
    if (ec || !fs::is_directory(root, ec) || ec || root == root.root_path()) {
        error = "Gamma Adaptive Tuning target root is invalid.";
        return false;
    }
    const auto decision = makeAdaptiveTuningDecision(hardware);
    if (!writeFileAtomic(root / "etc/gamma/adaptive-tuning.conf",
                         renderAdaptiveTuningConfig(hardware, decision), 0644, error))
        return false;

    if (decision.zramPercent > 0 &&
        (targetHasPackage(root, "zram-tools") || targetHasService(root, "zramswap.service"))) {
        const std::string config = "ALGO=lz4\nPERCENT=" +
            std::to_string(decision.zramPercent) + "\nPRIORITY=100\n";
        if (!writeFileAtomic(root / "etc/default/zramswap", config, 0644, error))
            return false;
        setServiceState(root, "zramswap.service", true);
    }

    const bool hasPowerProfiles =
        targetHasPackage(root, "power-profiles-daemon") ||
        targetHasService(root, "power-profiles-daemon.service");
    if (decision.enableTlp && !hasPowerProfiles &&
        (targetHasPackage(root, "tlp") || targetHasService(root, "tlp.service")))
        setServiceState(root, "tlp.service", true);

    if (targetHasPackage(root, "preload") || targetHasService(root, "preload.service"))
        setServiceState(root, "preload.service", !decision.disablePreload);

    if (targetHasPackage(root, "earlyoom") || targetHasService(root, "earlyoom.service")) {
        if (decision.configureEarlyoom &&
            !writeFileAtomic(root / "etc/default/earlyoom",
                             "EARLYOOM_ARGS=\"-m 5 -s 5\"\n", 0644, error))
            return false;
        setServiceState(root, "earlyoom.service", true);
    }

    migrateMokshaConfig(root, std::string(username));
    std::cout << "[Gamma Adaptive] Profile " << decision.profile
              << " applied (" << hardware.ramMb << " MiB RAM, "
              << hardware.cpuThreads << " CPU threads, storage "
              << hardware.storage << ").\n";
    return true;
}

} // namespace gamma
