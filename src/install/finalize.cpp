#include "gamma/install/finalize.hpp"
#include "gamma/install/adaptive.hpp"

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdlib.h>
#include <string>
#include <sys/mount.h>
#include <sys/stat.h>
#include <termios.h>
#include <sys/types.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace gamma {
namespace fs = std::filesystem;
namespace {

bool safeToken(std::string_view value, std::size_t maximum = 128) {
    if (value.empty() || value.size() > maximum || value.front() == '-') return false;
    for (const unsigned char c : value) {
        if (!(std::isalnum(c) || c == '_' || c == '-' || c == '.')) return false;
    }
    return true;
}

bool validUuid(std::string_view value) {
    if (value.size() < 16 || value.size() > 64) return false;
    bool hasHex = false;
    for (const unsigned char c : value) {
        if (std::isxdigit(c)) hasHex = true;
        else if (c != '-') return false;
    }
    return hasHex;
}

bool validHumanName(std::string_view value) {
    if (value.size() > 80) return false;
    for (const unsigned char c : value) {
        if (!(std::isalnum(c) || c == ' ' || c == '-' || c == '_' || c == '.' || c == '\'')) return false;
    }
    return true;
}

bool validTimezone(std::string_view value) {
    if (value.empty() || value.size() > 128 || value.front() == '/' ||
        value.find("..") != std::string_view::npos) return false;
    for (const unsigned char c : value) {
        if (!(std::isalnum(c) || c == '_' || c == '-' || c == '+' || c == '/')) return false;
    }
    return true;
}

bool validRelativeMount(std::string_view value) {
    if (value.empty() || value.front() != '/' || value == "/" ||
        value.find("..") != std::string_view::npos) return false;
    for (const unsigned char c : value) {
        if (!(std::isalnum(c) || c == '_' || c == '-' || c == '.' || c == '/')) return false;
    }
    return true;
}

std::optional<std::string> canonicalTarget(std::string_view value, std::string& error) {
    if (value.empty() || !fs::path(value).is_absolute()) {
        error = "Target root must be an existing absolute directory.";
        return std::nullopt;
    }
    std::error_code ec;
    const auto status = fs::symlink_status(fs::path(value), ec);
    if (ec || fs::is_symlink(status)) {
        error = "Target root must not be a symbolic link.";
        return std::nullopt;
    }
    const auto canonical = fs::canonical(fs::path(value), ec);
    if (ec || !fs::is_directory(canonical, ec) || ec ||
        canonical == canonical.root_path()) {
        error = "Target root is invalid or resolves to the host root.";
        return std::nullopt;
    }
    return canonical.string();
}

std::string trim(std::string value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

void eraseSecret(std::string& value) noexcept {
    if (!value.empty()) {
        volatile char* bytes = value.data();
        for (std::size_t i = 0; i < value.size(); ++i) bytes[i] = '\0';
    }
    value.clear();
}

struct SecretWiper {
    std::string& value;
    ~SecretWiper() { eraseSecret(value); }
};

std::optional<std::string> readHiddenLine(const char* prompt, std::string& error) {
    if (!isatty(STDIN_FILENO)) {
        error = "Password entry requires an interactive terminal.";
        return std::nullopt;
    }
    termios original{};
    if (tcgetattr(STDIN_FILENO, &original) != 0) {
        error = "Cannot read terminal settings for hidden password entry.";
        return std::nullopt;
    }
    termios hidden = original;
    hidden.c_lflag &= static_cast<tcflag_t>(~ECHO);
    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &hidden) != 0) {
        error = "Cannot disable terminal echo for password entry.";
        return std::nullopt;
    }

    std::cout << prompt << std::flush;
    std::string value;
    const bool readOk = static_cast<bool>(std::getline(std::cin, value));
    const int restoreStatus = tcsetattr(STDIN_FILENO, TCSAFLUSH, &original);
    std::cout << '\n' << std::flush;
    if (restoreStatus != 0) {
        eraseSecret(value);
        error = "Cannot restore terminal settings after password entry.";
        return std::nullopt;
    }
    if (!readOk) {
        eraseSecret(value);
        error = "Password input was interrupted or unavailable.";
        return std::nullopt;
    }
    if (value.empty() || value.size() > 256 ||
        value.find('\n') != std::string::npos ||
        value.find('\r') != std::string::npos ||
        value.find('\0') != std::string::npos) {
        eraseSecret(value);
        error = "Password must contain 1 to 256 characters and no line breaks.";
        return std::nullopt;
    }
    return value;
}

int runWithInput(const std::vector<std::string>& args, std::string_view input) {
    if (args.empty() || input.size() > 512) return 2;
    int pipefd[2];
    if (pipe(pipefd) != 0) return 125;

    // The payload is deliberately small and is written before the child is
    // created, so no secret ever enters argv, the environment, or a temp file.
    std::size_t offset = 0;
    while (offset < input.size()) {
        const ssize_t count = write(pipefd[1], input.data() + offset, input.size() - offset);
        if (count > 0) offset += static_cast<std::size_t>(count);
        else if (count < 0 && errno == EINTR) continue;
        else {
            close(pipefd[0]);
            close(pipefd[1]);
            return 125;
        }
    }
    close(pipefd[1]);

    const pid_t child = fork();
    if (child < 0) {
        close(pipefd[0]);
        return 125;
    }
    if (child == 0) {
        if (dup2(pipefd[0], STDIN_FILENO) < 0) _exit(126);
        close(pipefd[0]);
        std::vector<char*> argv;
        argv.reserve(args.size() + 1);
        for (const auto& item : args) argv.push_back(const_cast<char*>(item.c_str()));
        argv.push_back(nullptr);
        execvp(argv.front(), argv.data());
        std::cerr << "Gamma Installer: cannot execute " << args.front()
                  << " (errno " << errno << ")\n";
        _exit(errno == ENOENT ? 127 : 126);
    }
    close(pipefd[0]);
    int status = 0;
    while (waitpid(child, &status, 0) < 0) {
        if (errno == EINTR) continue;
        return 125;
    }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return 125;
}

int run(const std::vector<std::string>& args) {
    if (args.empty()) return 2;
    const pid_t child = fork();
    if (child < 0) return 125;
    if (child == 0) {
        std::vector<char*> argv;
        argv.reserve(args.size() + 1);
        for (const auto& item : args) argv.push_back(const_cast<char*>(item.c_str()));
        argv.push_back(nullptr);
        execvp(argv.front(), argv.data());
        std::cerr << "Gamma Installer: cannot execute " << args.front()
                  << " (errno " << errno << ")\n";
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

std::optional<std::string> capture(const std::vector<std::string>& args, std::string& error) {
    int pipefd[2];
    if (pipe(pipefd) != 0) {
        error = "Cannot create a command-output pipe.";
        return std::nullopt;
    }
    const pid_t child = fork();
    if (child < 0) {
        close(pipefd[0]); close(pipefd[1]);
        error = "Cannot fork a diagnostic command.";
        return std::nullopt;
    }
    if (child == 0) {
        close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[1]);
        std::vector<char*> argv;
        argv.reserve(args.size() + 1);
        for (const auto& item : args) argv.push_back(const_cast<char*>(item.c_str()));
        argv.push_back(nullptr);
        execvp(argv.front(), argv.data());
        _exit(errno == ENOENT ? 127 : 126);
    }
    close(pipefd[1]);
    std::string output;
    char buffer[512];
    for (;;) {
        const auto count = read(pipefd[0], buffer, sizeof(buffer));
        if (count > 0) output.append(buffer, static_cast<std::size_t>(count));
        else if (count == 0) break;
        else if (errno != EINTR) break;
    }
    close(pipefd[0]);
    int status = 0;
    while (waitpid(child, &status, 0) < 0) {
        if (errno == EINTR) continue;
        error = "Cannot wait for a diagnostic command.";
        return std::nullopt;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        error = "Diagnostic command failed: " + args.front();
        return std::nullopt;
    }
    return trim(std::move(output));
}

bool executableAvailable(const std::string& name) {
    if (name.find('/') != std::string::npos) return access(name.c_str(), X_OK) == 0;
    const char* path = std::getenv("PATH");
    if (!path) return false;
    std::istringstream paths(path);
    std::string part;
    while (std::getline(paths, part, ':')) {
        if (part.empty()) part = ".";
        if (access((fs::path(part) / name).c_str(), X_OK) == 0) return true;
    }
    return false;
}

bool isExactMountPoint(const std::string& path, std::string& source, std::string& uuid,
                       std::string& error) {
    auto target = capture({"findmnt", "--noheadings", "--raw", "--output", "TARGET",
                           "--target", path}, error);
    if (!target || *target != path) {
        error = "Path is not an exact mount point: " + path;
        return false;
    }
    auto src = capture({"findmnt", "--noheadings", "--raw", "--output", "SOURCE",
                        "--mountpoint", path}, error);
    if (!src || src->empty()) return false;
    source = *src;
    auto id = capture({"findmnt", "--noheadings", "--raw", "--output", "UUID",
                       "--mountpoint", path}, error);
    if (!id || id->empty()) {
        error = "Cannot resolve a filesystem UUID for mount point: " + path;
        return false;
    }
    uuid = *id;
    return true;
}

bool isWholeDisk(const std::string& device, std::string& error) {
    if (device.rfind("/dev/", 0) != 0 || device.find("..") != std::string::npos ||
        device.find_first_of(" \t\r\n") != std::string::npos) {
        error = "Boot target must be a direct /dev whole-disk path.";
        return false;
    }
    std::error_code ec;
    const auto canonical = fs::canonical(device, ec);
    struct stat st {};
    if (ec || canonical.string().rfind("/dev/", 0) != 0 ||
        stat(canonical.c_str(), &st) != 0 || !S_ISBLK(st.st_mode)) {
        error = "Boot target is not an accessible block device.";
        return false;
    }
    if (fs::exists(fs::path("/sys/class/block") / canonical.filename() / "partition")) {
        error = "Boot target is a partition. Select the whole disk instead.";
        return false;
    }
    return true;
}

void add(std::vector<FinalizeCommand>& commands, std::string exe,
         std::vector<std::string> args, std::string purpose) {
    commands.push_back({std::move(exe), std::move(args), std::move(purpose)});
}

void chrootAdd(std::vector<FinalizeCommand>& commands, const std::string& root,
               std::vector<std::string> args, std::string purpose,
               bool sensitiveStdin = false) {
    std::vector<std::string> full{"chroot", root};
    full.insert(full.end(), args.begin(), args.end());
    commands.push_back({full.front(), std::vector<std::string>(full.begin() + 1, full.end()),
                        std::move(purpose), sensitiveStdin});
}

std::string fstabMount(const FinalizeRequest& r) {
    std::ostringstream out;
    out << "UUID=" << r.rootUuid << " / " << r.rootFilesystem
        << " defaults,noatime 0 1\n";
    if (r.firmware == FirmwareMode::Uefi) {
        out << "UUID=" << r.espUuid << ' ' << r.espMount
            << " vfat umask=0077 0 2\n";
    }
    return out.str();
}

bool writeFile(const fs::path& path, const std::string& content, unsigned mode,
               std::string& error) {
    std::error_code ec;
    fs::path current = path.root_path();
    for (const auto& component : path.relative_path()) {
        current /= component;
        const auto status = fs::symlink_status(current, ec);
        if (!ec && fs::is_symlink(status)) {
            error = "Refusing to write through a symbolic link: " + current.string();
            return false;
        }
        if (ec == std::errc::no_such_file_or_directory) ec.clear();
        else if (ec) {
            error = "Cannot inspect target path " + current.string() + ": " + ec.message();
            return false;
        }
    }
    fs::create_directories(path.parent_path(), ec);
    if (ec) {
        error = "Cannot create directory for " + path.string() + ": " + ec.message();
        return false;
    }

    // mkstemp creates a unique file with O_EXCL semantics, so a pre-existing
    // symlink in an untrusted target cannot redirect writes into the host.
    const std::string pattern = path.string() + ".gamma-tmp-XXXXXX";
    std::vector<char> temporaryName(pattern.begin(), pattern.end());
    temporaryName.push_back('\0');
    const int fd = ::mkstemp(temporaryName.data());
    if (fd < 0) {
        error = "Cannot safely create a temporary file for " + path.string() +
                ": " + std::string(std::strerror(errno));
        return false;
    }
    const fs::path temporary(temporaryName.data());
    bool ok = true;
    std::size_t offset = 0;
    while (offset < content.size()) {
        const ssize_t count = ::write(fd, content.data() + offset, content.size() - offset);
        if (count > 0) offset += static_cast<std::size_t>(count);
        else if (count < 0 && errno == EINTR) continue;
        else {
            error = "Cannot write temporary file for " + path.string() +
                    ": " + std::string(std::strerror(errno));
            ok = false;
            break;
        }
    }
    if (ok && ::fchmod(fd, static_cast<mode_t>(mode)) != 0) {
        error = "Cannot set permissions on temporary file for " + path.string() +
                ": " + std::string(std::strerror(errno));
        ok = false;
    }
    if (ok && ::fsync(fd) != 0) {
        error = "Cannot sync temporary file for " + path.string() +
                ": " + std::string(std::strerror(errno));
        ok = false;
    }
    if (::close(fd) != 0 && ok) {
        error = "Cannot close temporary file for " + path.string() +
                ": " + std::string(std::strerror(errno));
        ok = false;
    }
    if (!ok) {
        (void)::unlink(temporary.c_str());
        return false;
    }
    fs::rename(temporary, path, ec);
    if (ec) {
        error = "Cannot replace " + path.string() + ": " + ec.message();
        (void)::unlink(temporary.c_str());
        return false;
    }
    return true;
}

struct BindMounts {
    std::vector<std::string> mounted;
    ~BindMounts() {
        for (auto it = mounted.rbegin(); it != mounted.rend(); ++it)
            (void)umount2(it->c_str(), MNT_DETACH);
    }
    bool bind(const std::string& source, const std::string& target, std::string& error) {
        std::error_code ec;
        fs::create_directories(target, ec);
        if (ec) {
            error = "Cannot prepare target mount directory: " + target;
            return false;
        }
        if (mount(source.c_str(), target.c_str(), nullptr, MS_BIND | MS_REC, nullptr) != 0) {
            error = "Cannot bind mount " + source + " into target: " + std::string(std::strerror(errno));
            return false;
        }
        mounted.push_back(target);
        if (mount(nullptr, target.c_str(), nullptr, MS_SLAVE | MS_REC, nullptr) != 0) {
            error = "Cannot make target bind mount slave: " + target;
            return false;
        }
        return true;
    }
    bool detachSubmount(const std::string& path, std::string& error) {
        // A recursive /sys bind can expose the live host's SELinux mount to
        // shadow-utils running inside an incomplete target chroot. Detach only
        // the cloned target-side mount; the live host's SELinux state is untouched.
        if (umount2(path.c_str(), MNT_DETACH) == 0 || errno == EINVAL || errno == ENOENT)
            return true;
        error = "Cannot isolate the host SELinux filesystem from the target chroot: " +
                std::string(std::strerror(errno));
        return false;
    }
};

struct ResolverBackup {
    fs::path path;
    bool existed{false};
    bool wasSymlink{false};
    fs::path link;
    std::string contents;
    bool active{false};

    bool install(const fs::path& target, std::string& error) {
        path = target / "etc/resolv.conf";
        const fs::path host = "/etc/resolv.conf";
        std::ifstream hostFile(host);
        if (!hostFile) return true;
        std::ostringstream data;
        data << hostFile.rdbuf();
        if (data.str().empty()) return true;

        std::error_code ec;
        const auto status = fs::symlink_status(path, ec);
        existed = !ec && fs::exists(status);
        wasSymlink = existed && fs::is_symlink(status);
        if (wasSymlink) link = fs::read_symlink(path, ec);
        else if (existed) {
            std::ifstream old(path);
            std::ostringstream oldData;
            oldData << old.rdbuf();
            contents = oldData.str();
        }
        fs::remove(path, ec);
        if (!writeFile(path, data.str(), 0644, error)) return false;
        active = true;
        return true;
    }

    void restore() {
        if (!active) return;
        std::error_code ec;
        fs::remove(path, ec);
        if (existed && wasSymlink) fs::create_symlink(link, path, ec);
        else if (existed) {
            std::string ignored;
            (void)writeFile(path, contents, 0644, ignored);
        }
        active = false;
    }
    ~ResolverBackup() { restore(); }
};

bool verifyBootArtifacts(const FinalizePlan& plan, std::string& error) {
    const fs::path boot = fs::path(plan.canonicalTarget) / "boot";
    std::error_code ec;
    bool kernel = false, initrd = false;
    for (fs::directory_iterator it(boot, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (name.find("vmlinuz") != std::string::npos || name.rfind("vmlinux", 0) == 0)
            kernel = true;
        if (name.find("initramfs") != std::string::npos ||
            name.find("initrd") != std::string::npos)
            initrd = true;
    }
    if (!kernel || !initrd) {
        error = "Kernel/initramfs verification failed under target /boot (kernel=" +
                std::string(kernel ? "yes" : "no") + ", initramfs=" +
                std::string(initrd ? "yes" : "no") + ").";
        return false;
    }
    const bool rpmGrub = plan.request.distribution == "fedora" ||
        plan.request.distribution == "rocky" || plan.request.distribution == "almalinux";
    const fs::path grubConfig = rpmGrub ? boot / "grub2/grub.cfg" : boot / "grub/grub.cfg";
    if (!fs::is_regular_file(grubConfig, ec) || ec) {
        error = "GRUB configuration was not created: " + grubConfig.string();
        return false;
    }
    if (plan.request.firmware == FirmwareMode::Uefi) {
        const fs::path esp = fs::path(plan.canonicalTarget) / plan.request.espMount.substr(1);
        bool foundEfi = false;
        const fs::path efiDir = esp / "EFI";
        if (fs::exists(efiDir, ec) && !ec) {
            for (fs::recursive_directory_iterator it(efiDir, ec), end; !ec && it != end; it.increment(ec)) {
                if (it->is_regular_file() && it->path().extension() == ".efi") {
                    foundEfi = true;
                    break;
                }
            }
        }
        if (!foundEfi) {
            error = "No EFI executable was found in the target EFI System Partition.";
            return false;
        }
    }
    return true;
}

} // namespace

const char* toString(FirmwareMode mode) noexcept {
    return mode == FirmwareMode::Uefi ? "UEFI" : "BIOS";
}

std::optional<std::string> readConfirmedPassword(std::string& error) {
    auto first = readHiddenLine("New password: ", error);
    if (!first) return std::nullopt;
    auto second = readHiddenLine("Retype new password: ", error);
    if (!second) {
        eraseSecret(*first);
        return std::nullopt;
    }
    if (*first != *second) {
        eraseSecret(*first);
        eraseSecret(*second);
        error = "The passwords do not match.";
        return std::nullopt;
    }
    eraseSecret(*second);
    return first;
}

std::optional<std::string> readBlockUuid(std::string_view device, std::string& error) {
    const std::string path(device);
    if (path.rfind("/dev/", 0) != 0 || path.find("..") != std::string::npos ||
        path.find_first_of(" \t\r\n") != std::string::npos) {
        error = "Partition path must be a direct /dev path.";
        return std::nullopt;
    }
    struct stat st {};
    if (stat(path.c_str(), &st) != 0 || !S_ISBLK(st.st_mode)) {
        error = "Selected path is not an accessible block device.";
        return std::nullopt;
    }
    std::error_code canonicalError;
    const auto canonicalDevice = fs::canonical(path, canonicalError);
    if (canonicalError) {
        error = "Cannot resolve selected partition device.";
        return std::nullopt;
    }
    const std::string deviceName = canonicalDevice.filename().string();
    if (!fs::exists(fs::path("/sys/class/block") / deviceName / "partition")) {
        error = "Select a partition device, not an entire disk.";
        return std::nullopt;
    }
    auto uuid = capture({"blkid", "-s", "UUID", "-o", "value", path}, error);
    if (!uuid || !validUuid(*uuid)) {
        error = "Cannot read a valid filesystem UUID from " + path;
        return std::nullopt;
    }
    return uuid;
}

std::optional<FinalizePlan> createFinalizePlan(
    const FinalizeRequest& request, std::string& error) {
    const auto target = canonicalTarget(request.targetRoot, error);
    if (!target) return std::nullopt;
    if (request.distribution != "debian" && request.distribution != "ubuntu" &&
        request.distribution != "arch" && request.distribution != "fedora" &&
        request.distribution != "alpine" && request.distribution != "void" &&
        request.distribution != "rocky" && request.distribution != "almalinux") {
        error = "No complete finalization profile exists for this distribution.";
        return std::nullopt;
    }
    if ((request.distribution == "fedora" || request.distribution == "rocky" ||
         request.distribution == "almalinux") && !safeToken(request.release)) {
        error = "RPM-based finalization requires a valid release number.";
        return std::nullopt;
    }
    if (!safeToken(request.hostname) || request.hostname.size() > 63) {
        error = "Hostname must contain only letters, digits, dots, underscores or hyphens.";
        return std::nullopt;
    }
    if (!validHumanName(request.fullName)) {
        error = "Full name may contain letters, spaces, apostrophes, dots, underscores and hyphens (80 characters max).";
        return std::nullopt;
    }
    if (!safeToken(request.keyboardLayout, 16) ||
        (!request.keyboardVariant.empty() && !safeToken(request.keyboardVariant, 32)) ||
        (request.keyboardToggle != "grp:alt_shift_toggle" &&
         request.keyboardToggle != "grp:ctrl_shift_toggle" &&
         request.keyboardToggle != "grp:win_space_toggle" &&
         request.keyboardToggle != "none")) {
        error = "Keyboard layout, variant or toggle is invalid.";
        return std::nullopt;
    }
    if (!safeToken(request.username, 32) ||
        !(std::isalpha(static_cast<unsigned char>(request.username.front())) ||
          request.username.front() == '_')) {
        error = "Username is invalid.";
        return std::nullopt;
    }
    if (!validTimezone(request.timezone)) {
        error = "Timezone is invalid.";
        return std::nullopt;
    }
    if (request.firmware == FirmwareMode::Bios &&
        (request.bootDisk.find("..") != std::string::npos ||
         request.bootDisk.find_first_of(" \t\r\n") != std::string::npos)) {
        error = "BIOS boot disk path is invalid.";
        return std::nullopt;
    }
    if (!validUuid(request.rootUuid)) {
        error = "A valid root filesystem UUID is required.";
        return std::nullopt;
    }
    if (request.rootFilesystem != "ext4" && request.rootFilesystem != "xfs") {
        error = "Supported root filesystems in this finalizer are ext4 and xfs.";
        return std::nullopt;
    }
    struct utsname machineInfo {};
    if (uname(&machineInfo) != 0) {
        error = "Cannot determine the live host architecture.";
        return std::nullopt;
    }
    const std::string hostArchitecture = machineInfo.machine;
    const bool hostX86_64 = hostArchitecture == "x86_64";
    const bool hostX86_32 = hostArchitecture == "i386" || hostArchitecture == "i486" ||
                            hostArchitecture == "i586" || hostArchitecture == "i686";
    const bool debianI386Bios = hostX86_32 && request.distribution == "debian" &&
                                request.firmware == FirmwareMode::Bios;
    if (!hostX86_64 && !debianI386Bios) {
        error = "This build supports x86_64 targets, plus Debian i386 in BIOS mode.";
        return std::nullopt;
    }
    if (request.firmware == FirmwareMode::Uefi && !hostX86_64) {
        error = "UEFI finalization currently requires an x86_64 live host.";
        return std::nullopt;
    }
    if (request.firmware == FirmwareMode::Uefi) {
        if (request.espMount != "/boot" && request.espMount != "/boot/efi") {
            error = "ESP must be mounted at /boot or /boot/efi in this release.";
            return std::nullopt;
        }
        if (!validUuid(request.espUuid) || !validRelativeMount(request.espMount)) {
            error = "UEFI finalization requires an ESP UUID and a valid mount path such as /boot/efi.";
            return std::nullopt;
        }
    } else if (request.bootDisk.empty() || request.bootDisk.rfind("/dev/", 0) != 0) {
        error = "BIOS finalization requires the whole target disk path.";
        return std::nullopt;
    }

    FinalizePlan plan;
    plan.request = request;
    plan.canonicalTarget = *target;
    plan.confirmation = "FINALIZE " + *target + " " +
        (request.firmware == FirmwareMode::Bios ? request.bootDisk : "UEFI:" + request.espUuid);
    plan.fstab = fstabMount(request);
    plan.keyboardConfig =
        "Section \"InputClass\"\n"
        "    Identifier \"Gamma keyboard defaults\"\n"
        "    MatchIsKeyboard \"on\"\n"
        "    Option \"XkbLayout\" \"" + request.keyboardLayout + "\"\n" +
        (request.keyboardVariant.empty() ? std::string{} :
         "    Option \"XkbVariant\" \"" + request.keyboardVariant + "\"\n") +
        (request.keyboardToggle == "none" ? std::string{} :
         "    Option \"XkbOptions\" \"" + request.keyboardToggle + "\"\n") +
        "EndSection\n";
    if (request.enableGammaAdaptive) {
        plan.adaptiveHardware = detectAdaptiveHardware();
        const auto adaptiveDecision = makeAdaptiveTuningDecision(plan.adaptiveHardware);
        plan.notes.emplace_back("Gamma Adaptive Tuning will apply the " +
            adaptiveDecision.profile + " profile and migrate the live Moksha .e profile when available.");
    }
    plan.notes.insert(plan.notes.end(), {
        "The target root and EFI System Partition (if used) must already be formatted and mounted.",
        "The finalizer installs a kernel, initramfs tooling, networking, sudo and GRUB using native distribution tools.",
        "UEFI Secure Boot policy is not configured by this initial finalizer.",
        "This operation writes fstab, hostname, locale, timezone, sudoers and user configuration in the target."
    });
    if (request.distribution == "fedora" || request.distribution == "rocky" ||
        request.distribution == "almalinux") {
        plan.notes.emplace_back(
            "The live host SELinux mount is excluded from the target chroot view while configuring target accounts; host SELinux enforcement is not changed.");
    }

    const std::string root = *target;
    const bool uefi = request.firmware == FirmwareMode::Uefi;

    if (request.distribution == "debian") {
        chrootAdd(plan.commands, root, {"apt-get", "update"}, "Refresh Debian target package metadata.");
        std::vector<std::string> install{"env", "DEBIAN_FRONTEND=noninteractive",
            "apt-get", "-o", "Dpkg::Options::=--force-confdef",
            "-o", "Dpkg::Options::=--force-confold", "install", "-y", "systemd-sysv",
            (hostX86_32 ? "linux-image-686" : "linux-image-amd64"), "initramfs-tools", "locales", "tzdata", "sudo", "passwd", "network-manager", "xkb-data", "e2fsprogs", "file"};
        install.push_back(uefi ? "grub-efi-amd64" : "grub-pc");
        chrootAdd(plan.commands, root, std::move(install), "Install Debian kernel, initramfs, networking and GRUB packages.");
        chrootAdd(plan.commands, root, {"update-initramfs", "-u", "-k", "all"},
                  "Generate Debian initramfs images.");
        if (uefi)
            chrootAdd(plan.commands, root, {"grub-install", "--target=x86_64-efi",
                "--efi-directory=" + request.espMount, "--bootloader-id=Gamma", "--no-nvram", "--removable"},
                "Install Debian UEFI GRUB to the fallback EFI path.");
        else
            chrootAdd(plan.commands, root, {"grub-install", "--target=i386-pc", "--recheck", request.bootDisk},
                      "Install Debian BIOS GRUB to the confirmed whole disk.");
        chrootAdd(plan.commands, root, {"grub-mkconfig", "-o", "/boot/grub/grub.cfg"},
                  "Generate Debian GRUB configuration.");
    } else if (request.distribution == "ubuntu") {
        chrootAdd(plan.commands, root, {"apt-get", "update"}, "Refresh Ubuntu target package metadata.");
        std::vector<std::string> install{"env", "DEBIAN_FRONTEND=noninteractive",
            "apt-get", "-o", "Dpkg::Options::=--force-confdef",
            "-o", "Dpkg::Options::=--force-confold", "install", "-y", "systemd-sysv",
            "linux-generic", "initramfs-tools", "locales", "tzdata", "sudo", "passwd", "network-manager", "e2fsprogs", "file"};
        if (uefi) {
            install.push_back("grub-efi-amd64");
            install.push_back("shim-signed");
        } else install.push_back("grub-pc");
        chrootAdd(plan.commands, root, std::move(install), "Install Ubuntu kernel, initramfs, networking and GRUB packages.");
        chrootAdd(plan.commands, root, {"update-initramfs", "-u", "-k", "all"},
                  "Generate Ubuntu initramfs images.");
        if (uefi)
            chrootAdd(plan.commands, root, {"grub-install", "--target=x86_64-efi",
                "--efi-directory=" + request.espMount, "--bootloader-id=Gamma", "--no-nvram", "--removable"},
                "Install Ubuntu UEFI GRUB to the fallback EFI path.");
        else
            chrootAdd(plan.commands, root, {"grub-install", "--target=i386-pc", "--recheck", request.bootDisk},
                      "Install Ubuntu BIOS GRUB to the confirmed whole disk.");
        chrootAdd(plan.commands, root, {"grub-mkconfig", "-o", "/boot/grub/grub.cfg"},
                  "Generate Ubuntu GRUB configuration.");
    } else if (request.distribution == "arch") {
        std::vector<std::string> install{"pacman", "-S", "--noconfirm", "--needed",
            "linux", "linux-firmware", "mkinitcpio", "tzdata", "networkmanager", "sudo", "shadow", "grub", "xkeyboard-config"};
        if (uefi) install.push_back("efibootmgr");
        chrootAdd(plan.commands, root, std::move(install), "Install Arch kernel, firmware, initramfs, networking and GRUB packages.");
        chrootAdd(plan.commands, root, {"mkinitcpio", "-P"}, "Generate Arch initramfs images.");
        if (uefi)
            chrootAdd(plan.commands, root, {"grub-install", "--target=x86_64-efi",
                "--efi-directory=" + request.espMount,
                "--bootloader-id=Gamma", "--no-nvram", "--removable"},
                "Install Arch UEFI GRUB to the fallback EFI path.");
        else
            chrootAdd(plan.commands, root, {"grub-install", "--target=i386-pc", "--recheck", request.bootDisk},
                      "Install Arch BIOS GRUB to the confirmed whole disk.");
        chrootAdd(plan.commands, root, {"grub-mkconfig", "-o", "/boot/grub/grub.cfg"},
                  "Generate Arch GRUB configuration.");
    } else if (request.distribution == "fedora") {
        std::vector<std::string> install{"-y", "--installroot=" + root,
            "--releasever=" + request.release, "install", "kernel", "dracut", "tzdata",
            "NetworkManager", "sudo", "shadow-utils", "cracklib-dicts", "gawk",
            "grub2-tools", "xkeyboard-config"};
        if (uefi) {
            install.push_back("grub2-efi-x64");
            install.push_back("shim-x64");
        } else install.push_back("grub2-pc");
        add(plan.commands, "dnf", std::move(install), "Install Fedora kernel, dracut, networking and GRUB packages into the target root.");
        chrootAdd(plan.commands, root, {"dracut", "--regenerate-all", "--force"},
                  "Generate Fedora initramfs images with dracut.");
        if (uefi)
            chrootAdd(plan.commands, root, {"grub2-install", "--target=x86_64-efi",
                "--efi-directory=" + request.espMount, "--bootloader-id=Gamma", "--no-nvram", "--removable"},
                "Install Fedora UEFI GRUB to the fallback EFI path.");
        else
            chrootAdd(plan.commands, root, {"grub2-install", "--target=i386-pc", "--recheck", request.bootDisk},
                      "Install Fedora BIOS GRUB to the confirmed whole disk.");
        chrootAdd(plan.commands, root, {"grub2-mkconfig", "-o", "/boot/grub2/grub.cfg"},
                  "Generate Fedora GRUB configuration.");
    } else if (request.distribution == "rocky" || request.distribution == "almalinux") {
        std::vector<std::string> install{"-y", "--installroot=" + root,
            "--releasever=" + request.release, "--setopt=reposdir=" + root + "/etc/yum.repos.d",
            "--disablerepo=*", "--enablerepo=gamma-baseos", "--enablerepo=gamma-appstream",
            "install", "kernel", "dracut", "tzdata",
            "NetworkManager", "sudo", "shadow-utils", "cracklib-dicts", "gawk",
            "grub2-tools", "xkeyboard-config"};
        if (uefi) {
            install.push_back("grub2-efi-x64");
            install.push_back("shim-x64");
        } else install.push_back("grub2-pc");
        add(plan.commands, "dnf", std::move(install),
            "Install " + request.distribution + " kernel, dracut, networking and GRUB packages into the target root.");
        chrootAdd(plan.commands, root, {"dracut", "--regenerate-all", "--force"},
                  "Generate target initramfs images with dracut.");
        if (uefi)
            chrootAdd(plan.commands, root, {"grub2-install", "--target=x86_64-efi",
                "--efi-directory=" + request.espMount, "--bootloader-id=Gamma", "--no-nvram", "--removable"},
                "Install target UEFI GRUB to the fallback EFI path.");
        else
            chrootAdd(plan.commands, root, {"grub2-install", "--target=i386-pc", "--recheck", request.bootDisk},
                      "Install target BIOS GRUB to the confirmed whole disk.");
        chrootAdd(plan.commands, root, {"grub2-mkconfig", "-o", "/boot/grub2/grub.cfg"},
                  "Generate target GRUB configuration.");
    } else if (request.distribution == "alpine") {
        std::vector<std::string> install{"--root", root, "add",
            "linux-lts", "mkinitfs", "tzdata", "networkmanager", "sudo", "shadow", "grub", "xkeyboard-config"};
        if (uefi) install.push_back("grub-efi");
        else install.push_back("grub-bios");
        add(plan.commands, "apk", std::move(install), "Install Alpine kernel, mkinitfs, networking and bootloader packages.");
        chrootAdd(plan.commands, root,
                  {"mkinitfs", "-c", "/etc/mkinitfs/mkinitfs.conf", "-b", "/"},
                  "Generate Alpine initramfs using the target configuration.");
        if (uefi)
            chrootAdd(plan.commands, root, {"grub-install", "--target=x86_64-efi",
                "--efi-directory=" + request.espMount,
                "--bootloader-id=Gamma", "--no-nvram", "--removable"},
                "Install Alpine UEFI GRUB to the fallback EFI path.");
        else
            chrootAdd(plan.commands, root, {"grub-install", "--target=i386-pc", "--recheck", request.bootDisk},
                      "Install Alpine BIOS GRUB to the confirmed whole disk.");
        chrootAdd(plan.commands, root, {"grub-mkconfig", "-o", "/boot/grub/grub.cfg"},
                  "Generate Alpine GRUB configuration.");
    } else if (request.distribution == "void") {
        std::vector<std::string> install{"-S", "-R", "https://repo-default.voidlinux.org/current",
            "-r", root, "linux", "dracut", "tzdata", "NetworkManager", "sudo", "shadow", "grub", "xkeyboard-config"};
        if (uefi) install.push_back("grub-x86_64-efi");
        add(plan.commands, "xbps-install", std::move(install), "Install Void kernel, dracut, networking and GRUB packages.");
        chrootAdd(plan.commands, root, {"xbps-reconfigure", "-fa"},
                  "Reconfigure Void packages and generate dracut initramfs images.");
        if (uefi)
            chrootAdd(plan.commands, root, {"grub-install", "--target=x86_64-efi",
                "--efi-directory=" + request.espMount, "--bootloader-id=Gamma", "--no-nvram", "--removable"},
                "Install Void UEFI GRUB to the fallback EFI path.");
        else
            chrootAdd(plan.commands, root, {"grub-install", "--target=i386-pc", "--recheck", request.bootDisk},
                      "Install Void BIOS GRUB to the confirmed whole disk.");
        chrootAdd(plan.commands, root, {"grub-mkconfig", "-o", "/boot/grub/grub.cfg"},
                  "Generate Void GRUB configuration.");
    }

    const std::string group = request.distribution == "debian" ||
        request.distribution == "ubuntu" ? "sudo" : "wheel";
    if (request.distribution == "alpine") {
        chrootAdd(plan.commands, root, {"adduser", "-D", "-G", "wheel", "-s", "/bin/ash", "-g", request.fullName.empty() ? request.username : request.fullName, request.username},
                  "Create the Alpine administrator account.");
    } else {
        chrootAdd(plan.commands, root, {"useradd", "-m", "-G", group, "-s", "/bin/bash", "-c", request.fullName, request.username},
                  "Create the administrator account.");
    }
    const bool rpmTarget = request.distribution == "fedora" ||
        request.distribution == "rocky" || request.distribution == "almalinux";
    if (rpmTarget) {
        // Prefix mode intentionally skips SELinux handling. Label the account
        // databases before chpasswd can open them, then reapply labels because
        // shadow-utils rewrites these files through temporary files.
        add(plan.commands, "chcon",
            {"--reference=/etc/passwd", (fs::path(root) / "etc/passwd").string()},
            "Apply the host passwd SELinux label before updating the offline RPM account database.");
        add(plan.commands, "chcon",
            {"--reference=/etc/shadow", (fs::path(root) / "etc/shadow").string()},
            "Apply the host shadow SELinux label before updating the offline RPM password database.");
        plan.commands.push_back({"chpasswd", {"-P", root, "-c", "SHA512"},
            "Set the administrator password in the offline RPM target using SHA-512.", true});
        add(plan.commands, "chcon",
            {"--reference=/etc/passwd", (fs::path(root) / "etc/passwd").string()},
            "Restore the passwd SELinux label after the offline password update.");
        add(plan.commands, "chcon",
            {"--reference=/etc/shadow", (fs::path(root) / "etc/shadow").string()},
            "Restore the shadow SELinux label after the offline password update.");
    } else {
        chrootAdd(plan.commands, root, {"chpasswd"},
                  "Set the administrator password from protected standard input.", true);
    }
    if (request.distribution == "alpine")
        chrootAdd(plan.commands, root, {"rc-update", "add", "networkmanager", "default"},
                  "Enable Alpine NetworkManager at boot.");
    else if (request.distribution == "void")
        add(plan.commands, "ln", {"-sfn", "/etc/sv/NetworkManager",
            (fs::path(root) / "var/service/NetworkManager").string()},
            "Enable NetworkManager through Void runit services.");
    else
        add(plan.commands, "systemctl", {"--root=" + root, "enable", "NetworkManager.service"},
            "Enable NetworkManager in the installed system.");

    return plan;
}

std::string renderFinalizeCommand(const FinalizeCommand& command) {
    std::string result = command.executable;
    for (const auto& arg : command.arguments) {
        result += " ";
        if (arg.find_first_of(" \t\n'\"") == std::string::npos) result += arg;
        else {
            result += "'";
            for (char c : arg) {
                if (c == '\'') result += "'\\''";
                else result += c;
            }
            result += "'";
        }
    }
    return result;
}

int executeFinalizePlan(const FinalizePlan& plan, std::string_view confirmation,
                        std::string& error) {
    if (geteuid() != 0) {
        error = "Finalization requires root privileges.";
        return 2;
    }
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        error = "Finalization needs an interactive TTY to set the user password safely.";
        return 2;
    }
    if (confirmation != plan.confirmation) {
        error = "Confirmation mismatch. Type exactly: " + plan.confirmation;
        return 2;
    }
    std::string rootSource, rootUuid, mountError;
    if (!isExactMountPoint(plan.canonicalTarget, rootSource, rootUuid, mountError)) {
        error = mountError;
        return 2;
    }
    auto rootFs = capture({"findmnt", "--noheadings", "--raw", "--output", "FSTYPE",
                           "--mountpoint", plan.canonicalTarget}, mountError);
    if (!rootFs || *rootFs != plan.request.rootFilesystem) {
        error = "Mounted root filesystem type does not match the reviewed plan.";
        return 2;
    }
    if (rootUuid != plan.request.rootUuid) {
        error = "Mounted root UUID changed after planning. Refusing to continue.";
        return 2;
    }
    if (plan.request.firmware == FirmwareMode::Uefi) {
        const auto espPath = (fs::path(plan.canonicalTarget) / plan.request.espMount.substr(1)).string();
        std::string espSource, espUuid;
        if (!isExactMountPoint(espPath, espSource, espUuid, mountError)) {
            error = "EFI System Partition is not mounted at " + espPath + ": " + mountError;
            return 2;
        }
        auto espFs = capture({"findmnt", "--noheadings", "--raw", "--output", "FSTYPE",
                              "--mountpoint", espPath}, mountError);
        if (!espFs || (*espFs != "vfat" && *espFs != "fat" && *espFs != "fat32")) {
            error = "EFI partition must be mounted as FAT32.";
            return 2;
        }
        if (espUuid != plan.request.espUuid) {
            error = "Mounted EFI UUID changed after planning. Refusing to continue.";
            return 2;
        }
        if (!fs::exists("/sys/firmware/efi")) {
            error = "The live session was not booted in UEFI mode. Reboot the installer in UEFI mode before installing UEFI boot entries.";
            return 2;
        }
    } else if (!isWholeDisk(plan.request.bootDisk, error)) return 2;
    else {
        std::string diskError;
        std::error_code ec;
        const auto disk = fs::canonical(plan.request.bootDisk, ec);
        auto rootDevice = fs::canonical(fs::path("/dev/disk/by-uuid") / plan.request.rootUuid, ec);
        if (ec) {
            error = "Cannot resolve root partition to verify the BIOS boot disk.";
            return 2;
        }
        const auto parent = capture({"lsblk", "--noheadings", "--raw", "--output", "PKNAME",
                                      rootDevice.string()}, diskError);
        if (!parent || parent->empty() || fs::canonical(fs::path("/dev") / *parent, ec) != disk || ec) {
            error = "The selected BIOS boot disk does not match the disk containing the mounted root partition.";
            return 2;
        }
    }

    if (!executableAvailable("findmnt") || !executableAvailable("blkid") ||
        !executableAvailable("mount") || !executableAvailable("chroot")) {
        error = "Required host tools are missing: findmnt, blkid and mount.";
        return 2;
    }
    if (plan.request.distribution != "alpine" && plan.request.distribution != "void" &&
        !executableAvailable("systemctl")) {
        error = "systemctl is required on the live host to enable NetworkManager offline.";
        return 2;
    }
    if ((plan.request.distribution == "fedora" || plan.request.distribution == "rocky" ||
         plan.request.distribution == "almalinux") && !executableAvailable("dnf")) {
        error = "DNF is missing from the live host.";
        return 2;
    }
    if (plan.request.distribution == "alpine" && !executableAvailable("apk")) {
        error = "apk is missing from the live host. Launch from Alpine Live for this backend.";
        return 2;
    }
    if (plan.request.distribution == "void" && !executableAvailable("xbps-install")) {
        error = "xbps-install is missing. The Void host needs a compatible static XBPS binary.";
        return 2;
    }

    // Void requires the trusted RSA repository keys from its live installation environment.
    if (plan.request.distribution == "void") {
        const fs::path hostKeys("/var/db/xbps/keys");
        const fs::path targetKeys = fs::path(plan.canonicalTarget) / "var/db/xbps/keys";
        std::error_code ec;
        if (!fs::is_directory(hostKeys, ec) || ec) {
            error = "Void repository signing keys were not found at /var/db/xbps/keys on the live host.";
            return 2;
        }
        fs::create_directories(targetKeys, ec);
        if (ec) { error = "Cannot create the target XBPS key directory."; return 2; }
        for (fs::directory_iterator it(hostKeys, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            fs::copy_file(it->path(), targetKeys / it->path().filename(),
                          fs::copy_options::overwrite_existing, ec);
            if (ec) { error = "Cannot copy trusted XBPS key: " + ec.message(); return 2; }
        }
        if (ec) { error = "Cannot read XBPS signing keys: " + ec.message(); return 2; }
    }

    std::string fileError;
    if (!writeFile(fs::path(plan.canonicalTarget) / "etc/fstab", plan.fstab, 0644, fileError)) {
        error = fileError;
        return 2;
    }
    if (!writeFile(fs::path(plan.canonicalTarget) / "etc/hostname",
                   plan.request.hostname + "\n", 0644, fileError)) {
        error = fileError;
        return 2;
    }
    if (!writeFile(fs::path(plan.canonicalTarget) / "etc/hosts",
                   "127.0.0.1 localhost\n127.0.1.1 " + plan.request.hostname +
                   "\n::1 localhost ip6-localhost ip6-loopback\n", 0644, fileError)) {
        error = fileError;
        return 2;
    }
    const std::string localeFile = plan.request.distribution == "debian" ||
        plan.request.distribution == "ubuntu" ? "etc/default/locale" : "etc/locale.conf";
    if (!writeFile(fs::path(plan.canonicalTarget) / localeFile,
                   "LANG=C.UTF-8\n", 0644, fileError)) {
        error = fileError;
        return 2;
    }

    const std::string sudoGroup = plan.request.distribution == "debian" ||
        plan.request.distribution == "ubuntu" ? "sudo" : "wheel";
    const fs::path sudoers = fs::path(plan.canonicalTarget) / "etc/sudoers.d/10-gamma-installer";
    const std::string sudoRule = plan.request.distribution == "alpine"
        ? "%" + sudoGroup + " ALL=(ALL) ALL\n"
        : "%" + sudoGroup + " ALL=(ALL:ALL) ALL\n";
    if (!writeFile(fs::path(plan.canonicalTarget) / "etc/X11/xorg.conf.d/00-keyboard.conf",
                   plan.keyboardConfig, 0644, fileError)) {
        error = fileError;
        return 2;
    }
    if (plan.request.distribution == "debian" || plan.request.distribution == "ubuntu") {
        const std::string keyboardDefaults =
            "XKBMODEL=\"pc105\"\n"
            "XKBLAYOUT=\"" + plan.request.keyboardLayout + "\"\n" +
            "XKBVARIANT=\"" + plan.request.keyboardVariant + "\"\n" +
            "XKBOPTIONS=\"" + (plan.request.keyboardToggle == "none" ? "" : plan.request.keyboardToggle) + "\"\n"
            "BACKSPACE=\"guess\"\n";
        if (!writeFile(fs::path(plan.canonicalTarget) / "etc/default/keyboard",
                       keyboardDefaults, 0644, fileError)) {
            error = fileError;
            return 2;
        }
    }
    if (!writeFile(sudoers, sudoRule, 0440, fileError)) {
        error = fileError;
        return 2;
    }

    BindMounts binds;
    for (const auto& mountPoint : {"/dev", "/proc", "/sys", "/run"}) {
        const std::string targetMount = (fs::path(plan.canonicalTarget) / std::string(mountPoint).substr(1)).string();
        if (!binds.bind(mountPoint, targetMount, error)) return 2;
    }
    if (plan.request.distribution == "fedora" || plan.request.distribution == "rocky" ||
        plan.request.distribution == "almalinux") {
        const auto targetSelinuxFs =
            (fs::path(plan.canonicalTarget) / "sys/fs/selinux").string();
        if (!binds.detachSubmount(targetSelinuxFs, error)) return 2;
    }
    ResolverBackup resolver;
    if (!resolver.install(plan.canonicalTarget, error)) return 2;

    // Execute commands again through the common argument-vector runner; stop immediately on error.
    std::string previousXbpsArch;
    const char* existingXbpsArch = std::getenv("XBPS_ARCH");
    const bool hadXbpsArch = existingXbpsArch != nullptr;
    if (hadXbpsArch) previousXbpsArch = existingXbpsArch;
    if (plan.request.distribution == "void") {
        struct utsname machine {};
        if (uname(&machine) != 0 ||
            (std::string(machine.machine) != "x86_64" &&
             std::string(machine.machine) != "i686" &&
             std::string(machine.machine) != "aarch64")) {
            error = "Unsupported native XBPS architecture for Void finalization.";
            return 2;
        }
        if (setenv("XBPS_ARCH", machine.machine, 1) != 0) {
            error = "Cannot set XBPS_ARCH for Void finalization.";
            return 2;
        }
    }
    const auto restoreXbpsArch = [&]() {
        if (plan.request.distribution != "void") return;
        if (hadXbpsArch) (void)setenv("XBPS_ARCH", previousXbpsArch.c_str(), 1);
        else (void)unsetenv("XBPS_ARCH");
    };

    for (const auto& command : plan.commands) {
        if (command.executable == "chcon" &&
            !fs::exists("/sys/fs/selinux/enforce")) {
            std::cout << "\n[Gamma Installer] Skipping SELinux label adjustment: "
                         "the live host has no mounted SELinux filesystem.\n";
            continue;
        }
        std::cout << "\n[Gamma Installer] " << command.purpose << "\n"
                  << "[Gamma Installer] $ " << renderFinalizeCommand(command) << "\n";
        std::vector<std::string> args{command.executable};
        args.insert(args.end(), command.arguments.begin(), command.arguments.end());
        int status = 0;
        if (command.sensitiveStdin) {
            // Collect the secret only when the target account exists and every
            // package/kernel/bootloader step before chpasswd has succeeded.
            auto confirmedPassword = readConfirmedPassword(error);
            if (!confirmedPassword) {
                restoreXbpsArch();
                return 2;
            }
            std::string password = std::move(*confirmedPassword);
            SecretWiper passwordWiper{password};
            std::string payload = plan.request.username + ":" + password + "\n";
            status = runWithInput(args, payload);
            eraseSecret(payload);
            eraseSecret(password);
        } else {
            status = run(args);
        }
        if (status != 0) {
            restoreXbpsArch();
            error = "Step failed (exit " + std::to_string(status) + "): " + command.purpose;
            return status;
        }
    }

    const fs::path targetZone = fs::path(plan.canonicalTarget) / "usr/share/zoneinfo" / plan.request.timezone;
    std::error_code timezoneError;
    if (!fs::is_regular_file(targetZone, timezoneError) || timezoneError) {
        error = "Timezone data package did not provide the requested zone: " + plan.request.timezone;
        return 2;
    }
    const fs::path localtime = fs::path(plan.canonicalTarget) / "etc/localtime";
    fs::remove(localtime, timezoneError);
    fs::create_symlink(fs::path("/usr/share/zoneinfo") / plan.request.timezone, localtime, timezoneError);
    if (timezoneError) {
        error = "Cannot configure target timezone: " + timezoneError.message();
        return 2;
    }

    if (plan.request.enableGammaAdaptive &&
        !applyGammaAdaptiveTuning(plan.canonicalTarget, plan.request.username,
                                  plan.adaptiveHardware, error)) {
        error = "Gamma Adaptive Tuning failed: " + error;
        return 2;
    }

    restoreXbpsArch();
    if (!verifyBootArtifacts(plan, error)) return 2;
    std::cout << "\n[Gamma Installer] Kernel, initramfs and GRUB checks passed.\n";
    return 0;
}

} // namespace gamma
