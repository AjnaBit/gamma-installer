#include "gamma/install/bootstrap.hpp"
#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdlib.h>
#include <string>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>
#include <vector>
namespace gamma {
namespace fs = std::filesystem;
namespace {
std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}
bool safeToken(std::string_view value, bool allowColon = false) {
    if (value.empty() || value.size() > 128 || value.front() == '-') return false;
    for (const unsigned char c : value)
        if (!(std::isalnum(c) || c == '_' || c == '-' || c == '.' ||
              c == '+' || c == '@' || (allowColon && c == ':'))) return false;
    return true;
}
bool safeUrl(std::string_view value) {
    if (value.size() > 2048 ||
        !(value.starts_with("https://") || value.starts_with("http://"))) return false;
    for (const unsigned char c : value)
        if (std::isspace(c) || std::iscntrl(c) || c == '\'' || c == '"' ) return false;
    return true;
}
std::string hostMachine() {
    utsname info{};
    return uname(&info) == 0 ? info.machine : "unknown";
}
std::string debianArchitecture() {
    const auto machine = hostMachine();
    if (machine == "x86_64") return "amd64";
    if (machine == "aarch64") return "arm64";
    if (machine == "i386" || machine == "i486" || machine == "i586" || machine == "i686") return "i386";
    if (machine == "armv7l" || machine == "armv8l") return "armhf";
    return {};
}
bool directoryIsEmpty(const fs::path& path, std::string& error) {
    std::error_code ec;
    for (fs::directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec)) {
        const auto name = it->path().filename().string();
        if (name == "lost+found" && it->is_directory(ec)) continue;
        if (name == "boot" && it->is_directory(ec)) {
            bool bootLayoutIsEmpty = true;
            std::error_code bootError;
            const fs::path bootPath = it->path();
            for (fs::directory_iterator child(bootPath, bootError), childEnd;
                 !bootError && child != childEnd; child.increment(bootError)) {
                const auto childName = child->path().filename().string();
                if (childName != "efi" || !child->is_directory(bootError) ||
                    !fs::is_empty(child->path(), bootError) || bootError) {
                    bootLayoutIsEmpty = false;
                    break;
                }
            }
            if (!bootError && bootLayoutIsEmpty) continue;
        }
        error = "Target must be empty (only lost+found and an empty /boot[/efi] mount layout are allowed). Found: " + name;
        return false;
    }
    if (ec) { error = "Cannot inspect target directory: " + ec.message(); return false; }
    return true;
}
std::optional<std::string> canonicalDirectory(std::string_view value, std::string& error) {
    if (value.empty()) { error = "Target path is required."; return std::nullopt; }
    const fs::path input{std::string(value)};
    if (!input.is_absolute()) { error = "Target path must be absolute."; return std::nullopt; }
    std::error_code ec;
    const auto status = fs::symlink_status(input, ec);
    if (ec || fs::is_symlink(status)) {
        error = "Target path must exist and must not itself be a symbolic link.";
        return std::nullopt;
    }
    const auto canonical = fs::canonical(input, ec);
    if (ec || !fs::is_directory(canonical, ec) || ec) {
        error = "Target must be an existing directory."; return std::nullopt;
    }
    if (canonical == canonical.root_path()) {
        error = "Refusing to use the host root directory as an installation target.";
        return std::nullopt;
    }
    if (!directoryIsEmpty(canonical, error)) return std::nullopt;
    return canonical.string();
}
std::string defaultRepository(std::string_view distro, std::string_view release) {
    if (distro == "debian") return "https://deb.debian.org/debian";
    if (distro == "ubuntu")
        return hostMachine() == "aarch64" ? "https://ports.ubuntu.com/ubuntu-ports"
                                          : "https://archive.ubuntu.com/ubuntu";
    if (distro == "alpine")
        return "https://dl-cdn.alpinelinux.org/alpine/" + std::string(release) + "/main";
    if (distro == "void") return "https://repo-default.voidlinux.org/current";
    return {};
}
class FunctionBackend final : public BootstrapBackend {
public:
    using Builder = std::function<std::optional<BootstrapPlan>(const BootstrapRequest&, std::string&)>;
    FunctionBackend(std::string id, Builder builder) : id_(std::move(id)), builder_(std::move(builder)) {}
    std::string_view id() const noexcept override { return id_; }
    std::optional<BootstrapPlan> makePlan(const BootstrapRequest& request, std::string& error) const override {
        return builder_(request, error);
    }
private:
    std::string id_;
    Builder builder_;
};
std::optional<BootstrapPlan> makeNativePlan(
    const BootstrapRequest& request, std::string_view distro, std::string& error) {
    const auto target = canonicalDirectory(request.targetRoot, error);
    if (!target) return std::nullopt;
    const bool needsRelease = distro == "debian" || distro == "ubuntu" ||
                              distro == "fedora" || distro == "alpine" ||
                              distro == "rocky" || distro == "almalinux";
    if (needsRelease && !safeToken(request.release)) {
        error = "A valid --release value is required for " + std::string(distro) + ".";
        return std::nullopt;
    }
    if (!request.release.empty() && !safeToken(request.release)) {
        error = "Release must contain only letters, digits, dot, underscore, or hyphen.";
        return std::nullopt;
    }
    for (const auto& package : request.packages) {
        if (!safeToken(package, true)) { error = "Invalid package name: " + package; return std::nullopt; }
    }
    const auto repository = request.repository.empty()
        ? defaultRepository(distro, request.release) : request.repository;
    if (!repository.empty() && !safeUrl(repository)) {
        error = "Repository must be an http:// or https:// URL without whitespace or quotes.";
        return std::nullopt;
    }
    BootstrapPlan plan;
    plan.distribution = std::string(distro);
    plan.targetRoot = *target;
    plan.notes = {
        "This stage bootstraps a base root filesystem into an already-mounted target.",
        "It does not partition, format, mount, configure users/fstab, or install a bootloader.",
        "The target must be an empty mount point when execution is requested."
    };
    if (distro == "debian" || distro == "ubuntu") {
        const auto arch = debianArchitecture();
        if (arch.empty()) { error = "Unsupported host architecture for debootstrap: " + hostMachine(); return std::nullopt; }
        plan.backend = "debootstrap";
        BootstrapCommand command{"debootstrap", {"--arch=" + arch, "--variant=minbase"}, "Bootstrap the minimal Debian-family base system."};
        if (!request.packages.empty()) {
            std::string include = "--include=";
            for (std::size_t i = 0; i < request.packages.size(); ++i) {
                if (i) include += ',';
                include += request.packages[i];
            }
            command.arguments.push_back(std::move(include));
        }
        command.arguments.insert(command.arguments.end(), {request.release, *target, repository});
        plan.commands.push_back(std::move(command));
        plan.notes.emplace_back("Target architecture follows the running host; cross-architecture installs are not enabled.");
    } else if (distro == "arch") {
        if (!request.repository.empty()) {
            error = "Arch uses the host pacman mirror configuration; repository override is not supported.";
            return std::nullopt;
        }
        plan.backend = "pacstrap";
        BootstrapCommand command{"pacstrap", {"-K", *target, "base", "linux", "linux-firmware"},
                                 "Install the Arch base system and Linux kernel."};
        command.arguments.insert(command.arguments.end(), request.packages.begin(), request.packages.end());
        plan.commands.push_back(std::move(command));
        plan.notes.emplace_back("Arch uses the host pacman mirror configuration and native host architecture.");
    } else if (distro == "fedora") {
        if (!request.repository.empty()) {
            error = "Fedora uses host DNF repository configuration; repository override is not supported.";
            return std::nullopt;
        }
        plan.backend = "dnf --installroot";
        BootstrapCommand command{"dnf", {"-y", "--use-host-config", "--installroot=" + *target,
            "--releasever=" + request.release, "--setopt=install_weak_deps=False",
            "install", "bash", "coreutils", "filesystem", "glibc-minimal-langpack",
            "systemd", "passwd", "shadow-utils", "sudo", "util-linux"},
            "Install Fedora's minimal bootable base package set into the target root."};
        command.arguments.insert(command.arguments.end(), request.packages.begin(), request.packages.end());
        plan.commands.push_back(std::move(command));
        plan.notes.emplace_back("DNF uses the host's configured repositories and native architecture.");
    } else if (distro == "rocky" || distro == "almalinux") {
        plan.backend = "dnf --installroot";
        const bool rocky = distro == "rocky";
        const std::string base = rocky
            ? "https://dl.rockylinux.org/pub/rocky"
            : "https://repo.almalinux.org/almalinux";
        const std::string key = rocky
            ? "https://dl.rockylinux.org/pub/rocky/RPM-GPG-KEY-Rocky-" + request.release
            : "https://repo.almalinux.org/almalinux/RPM-GPG-KEY-AlmaLinux-" + request.release;
        std::ostringstream repoFile;
        repoFile << "[gamma-baseos]\nname=" << distro << " $releasever - BaseOS\n"
                 << "baseurl=" << base << "/$releasever/BaseOS/$basearch/os/\n"
                 << "enabled=1\ngpgcheck=1\ngpgkey=" << key << "\n\n"
                 << "[gamma-appstream]\nname=" << distro << " $releasever - AppStream\n"
                 << "baseurl=" << base << "/$releasever/AppStream/$basearch/os/\n"
                 << "enabled=1\ngpgcheck=1\ngpgkey=" << key << "\n";
        plan.files.push_back({"etc/yum.repos.d/gamma-installer.repo",
                              repoFile.str(), 0644});
        BootstrapCommand command{"dnf", {"-y", "--installroot=" + *target,
            "--releasever=" + request.release,
            "--setopt=reposdir=" + *target + "/etc/yum.repos.d",
            "--disablerepo=*", "--enablerepo=gamma-baseos", "--enablerepo=gamma-appstream",
            "--setopt=install_weak_deps=False", "install", "@core"},
            "Install " + std::string(distro) + " Core packages from official signed repositories."};
        command.arguments.insert(command.arguments.end(), request.packages.begin(), request.packages.end());
        plan.commands.push_back(std::move(command));
        plan.notes.emplace_back("Uses official BaseOS/AppStream repositories with RPM GPG signature checking enabled.");
        plan.notes.emplace_back("The live host must provide a compatible DNF executable; target repo files are written only after explicit execution confirmation.");
    } else if (distro == "alpine") {
        if (!repository.ends_with("/main")) {
            error = "Alpine repository URL must point to the release's /main branch so Gamma can enable its matching /community repository.";
            return std::nullopt;
        }
        const std::string communityRepository =
            repository.substr(0, repository.size() - std::string("/main").size()) + "/community";
        plan.files.push_back({"etc/apk/repositories",
                              repository + "\n" + communityRepository + "\n", 0644});
        plan.backend = "apk --root";
        BootstrapCommand command{"apk", {"--root", *target, "--initdb", "--repository",
            repository, "add", "alpine-base"}, "Initialize the Alpine root and install alpine-base."};
        command.arguments.insert(command.arguments.end(), request.packages.begin(), request.packages.end());
        plan.commands.push_back(std::move(command));
        plan.notes.emplace_back("Writes matching main and community repositories for the selected Alpine release; APK signature verification remains enabled.");
        plan.notes.emplace_back("The community repository is required for the target's shadow package and chpasswd utility.");
    } else if (distro == "void") {
        plan.backend = "xbps-install";
        BootstrapCommand command{"xbps-install", {"-S", "-R", repository, "-r", *target,
            "base-system"}, "Install Void's base-system metapackage into the target root."};
        if (hostMachine() == "aarch64") command.arguments.push_back("linux");
        command.arguments.insert(command.arguments.end(), request.packages.begin(), request.packages.end());
        plan.commands.push_back(std::move(command));
        plan.notes.emplace_back("XBPS bootstrap requires xbps-install on the live host and a repository matching target libc/architecture.");
    } else {
        error = "No bootstrap backend is registered for: " + std::string(distro);
        return std::nullopt;
    }
    return plan;
}
std::string unescapeMountField(std::string value) {
    const std::pair<std::string, std::string> replacements[] = {
        {"\\040", " "}, {"\\011", "\t"}, {"\\012", "\n"}, {"\\134", "\\"}
    };
    for (const auto& [from, to] : replacements) {
        std::size_t pos = 0;
        while ((pos = value.find(from, pos)) != std::string::npos) {
            value.replace(pos, from.size(), to); pos += to.size();
        }
    }
    return value;
}
bool isExactMountPoint(const std::string& target) {
    std::ifstream input("/proc/self/mountinfo");
    std::string line;
    while (std::getline(input, line)) {
        std::istringstream fields(line);
        std::string field;
        for (int i = 0; i < 5 && fields >> field; ++i)
            if (i == 4 && unescapeMountField(field) == target) return true;
    }
    return false;
}
int runCommand(const BootstrapCommand& command) {
    const pid_t child = fork();
    if (child < 0) { std::cerr << "fork failed: " << errno << '\n'; return 125; }
    if (child == 0) {
        std::vector<char*> argv;
        argv.reserve(command.arguments.size() + 2);
        argv.push_back(const_cast<char*>(command.executable.c_str()));
        for (const auto& argument : command.arguments) argv.push_back(const_cast<char*>(argument.c_str()));
        argv.push_back(nullptr);
        execvp(command.executable.c_str(), argv.data());
        std::cerr << "Cannot execute " << command.executable << ": " << errno << '\n';
        _exit(errno == ENOENT ? 127 : 126);
    }
    int status = 0;
    while (waitpid(child, &status, 0) < 0) {
        if (errno == EINTR) continue;
        std::cerr << "waitpid failed: " << errno << '\n'; return 125;
    }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return 125;
}
std::string quoteForDisplay(std::string_view value) {
    if (!value.empty() && value.find_first_of(" \t\n'\"\\$()") == std::string_view::npos)
        return std::string(value);
    std::string result = "'";
    for (const char c : value) {
        if (c == '\'') result += "'\\''";
        else result += c;
    }
    return result + "'";
}
bool safeRelativeFilePath(std::string_view value) {
    if (value.empty() || value.front() == '/' || value.find('\\') != std::string_view::npos)
        return false;
    const fs::path path{std::string(value)};
    for (const auto& component : path)
        if (component == ".." || component == "." || component.empty()) return false;
    return true;
}
bool writeBootstrapFile(const fs::path& root, const BootstrapFile& file,
                        std::string& error) {
    if (!safeRelativeFilePath(file.relativePath) || file.mode > 0777) {
        error = "Unsafe bootstrap target file path or permissions: " + file.relativePath;
        return false;
    }
    const fs::path destination = root / file.relativePath;
    fs::path current = root;
    std::error_code ec;
    for (const auto& component : fs::path(file.relativePath)) {
        current /= component;
        const auto status = fs::symlink_status(current, ec);
        if (!ec && fs::is_symlink(status)) {
            error = "Refusing to write through a symbolic link: " + current.string();
            return false;
        }
        if (ec == std::errc::no_such_file_or_directory) ec.clear();
        else if (ec) {
            error = "Cannot inspect bootstrap target path: " + ec.message();
            return false;
        }
    }
    fs::create_directories(destination.parent_path(), ec);
    if (ec) {
        error = "Cannot create bootstrap target directory: " + ec.message();
        return false;
    }
    // Create the temporary file exclusively in the target directory. Unlike
    // an ofstream with a predictable name, mkstemp cannot follow a planted
    // symlink from an untrusted target filesystem into the live host.
    const std::string pattern = destination.string() + ".gamma-tmp-XXXXXX";
    std::vector<char> temporaryName(pattern.begin(), pattern.end());
    temporaryName.push_back('\0');
    const int fd = ::mkstemp(temporaryName.data());
    if (fd < 0) {
        error = "Cannot safely create bootstrap repository configuration: " +
                std::string(std::strerror(errno));
        return false;
    }
    const fs::path temporary(temporaryName.data());
    bool ok = true;
    std::size_t offset = 0;
    while (offset < file.content.size()) {
        const ssize_t count = ::write(fd, file.content.data() + offset,
                                      file.content.size() - offset);
        if (count > 0) offset += static_cast<std::size_t>(count);
        else if (count < 0 && errno == EINTR) continue;
        else {
            error = "Failed while writing bootstrap repository configuration: " +
                    std::string(std::strerror(errno));
            ok = false;
            break;
        }
    }
    if (ok && ::fchmod(fd, static_cast<mode_t>(file.mode)) != 0) {
        error = "Cannot set bootstrap file permissions: " + std::string(std::strerror(errno));
        ok = false;
    }
    if (ok && ::fsync(fd) != 0) {
        error = "Cannot sync bootstrap repository configuration: " +
                std::string(std::strerror(errno));
        ok = false;
    }
    if (::close(fd) != 0 && ok) {
        error = "Cannot close bootstrap repository configuration: " +
                std::string(std::strerror(errno));
        ok = false;
    }
    if (!ok) {
        (void)::unlink(temporary.c_str());
        return false;
    }
    fs::rename(temporary, destination, ec);
    if (ec) {
        error = "Cannot install bootstrap repository configuration: " + ec.message();
        (void)::unlink(temporary.c_str());
        return false;
    }
    return true;
}
} // namespace

bool BootstrapRegistry::registerBackend(std::unique_ptr<BootstrapBackend> backend) {
    if (!backend || backend->id().empty() || find(backend->id())) return false;
    backends_.push_back(std::move(backend));
    return true;
}
const BootstrapBackend* BootstrapRegistry::find(std::string_view id) const noexcept {
    const auto wanted = lower(std::string(id));
    for (const auto& backend : backends_)
        if (lower(std::string(backend->id())) == wanted) return backend.get();
    return nullptr;
}
std::vector<std::string> BootstrapRegistry::ids() const {
    std::vector<std::string> result;
    for (const auto& backend : backends_) result.emplace_back(backend->id());
    return result;
}
BootstrapRegistry makeDefaultBootstrapRegistry() {
    BootstrapRegistry registry;
    const auto add = [&registry](const std::string& id) {
        registry.registerBackend(std::make_unique<FunctionBackend>(
            id, [id](const BootstrapRequest& request, std::string& error) {
                return makeNativePlan(request, id, error);
            }));
    };
    for (const std::string id : {"debian", "ubuntu", "arch", "fedora", "alpine", "void",
                                 "rocky", "almalinux"}) add(id);
    return registry;
}
std::optional<BootstrapPlan> createBootstrapPlan(
    const BootstrapRequest& request, std::string& error) {
    const auto registry = makeDefaultBootstrapRegistry();
    const auto* backend = registry.find(request.distribution);
    if (!backend) {
        error = "No native backend. Available backends: debian, ubuntu, arch, fedora, alpine, void, rocky, almalinux.";
        return std::nullopt;
    }
    return backend->makePlan(request, error);
}
std::string renderBootstrapCommand(const BootstrapCommand& command) {
    std::string result = quoteForDisplay(command.executable);
    for (const auto& argument : command.arguments) result += " " + quoteForDisplay(argument);
    return result;
}
bool validateBootstrapTarget(
    std::string_view target, std::string& canonicalTarget, std::string& error) {
    const auto canonical = canonicalDirectory(target, error);
    if (!canonical) return false;
    canonicalTarget = *canonical;
    return true;
}
int executeBootstrapPlan(
    const BootstrapPlan& plan, std::string_view confirmation, std::string& error) {
    if (geteuid() != 0) { error = "Execution requires root privileges. Use read-only plan mode first."; return 2; }
    std::string canonical;
    if (!validateBootstrapTarget(plan.targetRoot, canonical, error)) return 2;
    if (canonical != plan.targetRoot) { error = "Target path changed after planning. Rebuild the plan."; return 2; }
    if (confirmation != canonical) {
        error = "Confirmation mismatch. Pass --confirm-target with this exact path: " + canonical;
        return 2;
    }
    if (!isExactMountPoint(canonical)) {
        error = "Target is not an exact mount point. Mount the intended empty filesystem first.";
        return 2;
    }
    if (plan.commands.empty()) { error = "Bootstrap plan contains no commands."; return 2; }
    std::string emptyError;
    if (!directoryIsEmpty(canonical, emptyError)) { error = emptyError; return 2; }

    std::string previousXbpsArch;
    const char* inheritedXbpsArch = std::getenv("XBPS_ARCH");
    const bool hadXbpsArch = inheritedXbpsArch != nullptr;
    if (hadXbpsArch) previousXbpsArch = inheritedXbpsArch;
    if (plan.distribution == "void") {
        const fs::path hostKeys("/var/db/xbps/keys");
        const fs::path targetKeys = fs::path(canonical) / "var/db/xbps/keys";
        std::error_code ec;
        if (!fs::is_directory(hostKeys, ec) || ec) {
            error = "Void bootstrap requires trusted XBPS RSA keys from the live environment at /var/db/xbps/keys.";
            return 2;
        }
        fs::create_directories(targetKeys, ec);
        if (ec) { error = "Cannot create target XBPS key directory: " + ec.message(); return 2; }
        for (fs::directory_iterator it(hostKeys, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            fs::copy_file(it->path(), targetKeys / it->path().filename(),
                          fs::copy_options::overwrite_existing, ec);
            if (ec) { error = "Cannot copy trusted XBPS key: " + ec.message(); return 2; }
        }
        if (ec) { error = "Cannot read trusted XBPS keys: " + ec.message(); return 2; }
        const auto machine = hostMachine();
        if (machine != "x86_64" && machine != "i686" && machine != "aarch64") {
            error = "Unsupported native XBPS host architecture: " + machine;
            return 2;
        }
        if (setenv("XBPS_ARCH", machine.c_str(), 1) != 0) {
            error = "Cannot set XBPS_ARCH for native Void bootstrap.";
            return 2;
        }
    }

    const auto restoreXbpsArch = [&]() {
        if (plan.distribution != "void") return;
        if (hadXbpsArch) (void)setenv("XBPS_ARCH", previousXbpsArch.c_str(), 1);
        else (void)unsetenv("XBPS_ARCH");
    };
    for (const auto& file : plan.files) {
        if (!writeBootstrapFile(canonical, file, error)) {
            restoreXbpsArch();
            return 2;
        }
        std::cout << "[Gamma Installer] Wrote target configuration: /"
                  << file.relativePath << '\n';
    }
    for (const auto& command : plan.commands) {
        std::cout << "[Gamma Installer] " << command.purpose << '\n'
                  << "[Gamma Installer] Running: " << renderBootstrapCommand(command) << '\n';
        const int status = runCommand(command);
        if (status != 0) {
            restoreXbpsArch();
            error = "Bootstrap command failed with exit status " + std::to_string(status) +
                    ": " + command.executable;
            return status;
        }
    }
    restoreXbpsArch();
    return 0;
}
} // namespace gamma
