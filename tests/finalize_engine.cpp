#include "gamma/install/finalize.hpp"

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <string>
#include <utility>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {
bool check(bool condition, const char* name) {
    std::cout << (condition ? "[PASS] " : "[FAIL] ") << name << '\n';
    return condition;
}
gamma::FinalizeRequest requestFor(const fs::path& root, std::string distro) {
    gamma::FinalizeRequest request;
    request.distribution = std::move(distro);
    request.release = "45";
    request.targetRoot = root.string();
    request.rootUuid = "12345678-1234-1234-1234-123456789abc";
    request.espUuid = "12345678-1234-1234-1234-abcdefabcdef";
    request.espMount = request.distribution == "arch" || request.distribution == "alpine"
        ? "/boot" : "/boot/efi";
    request.bootDisk = "/dev/vda";
    request.hostname = "gamma-test";
    request.fullName = "Gamma Test User";
    request.username = "tester";
    request.keyboardLayout = "ara";
    request.timezone = "Africa/Algiers";
    request.firmware = gamma::FirmwareMode::Uefi;
    return request;
}
}

int main() {
    const auto base = fs::temp_directory_path() /
        ("gamma-finalize-tests-" + std::to_string(getpid()));
    std::error_code ec;
    fs::remove_all(base, ec);
    fs::create_directories(base, ec);
    if (ec) return 2;

    int failures = 0;
    for (const auto* distro : {"debian", "ubuntu", "arch", "fedora", "alpine", "void", "rocky", "almalinux"}) {
        const auto root = base / distro;
        fs::create_directories(root, ec);
        auto request = requestFor(root, distro);
        std::string error;
        auto plan = gamma::createFinalizePlan(request, error);
        failures += !check(plan.has_value(), (std::string(distro) + " creates finalization plan").c_str());
        if (plan) {
            failures += !check(!plan->commands.empty(), (std::string(distro) + " has finalization commands").c_str());
            failures += !check(plan->fstab.find(request.rootUuid) != std::string::npos,
                               (std::string(distro) + " fstab includes root UUID").c_str());
            failures += !check(plan->fstab.find(request.espUuid) != std::string::npos,
                               (std::string(distro) + " fstab includes ESP UUID").c_str());
            failures += !check(plan->keyboardConfig.find("XkbLayout") != std::string::npos &&
                               plan->keyboardConfig.find("ara") != std::string::npos,
                               (std::string(distro) + " writes selected Arabic XKB layout").c_str());
            failures += !check(std::any_of(plan->commands.begin(), plan->commands.end(),
                               [&](const gamma::FinalizeCommand& command) {
                                   const auto rendered = gamma::renderFinalizeCommand(command);
                                   return rendered.find(request.username) != std::string::npos &&
                                          rendered.find(request.fullName) != std::string::npos;
                               }),
                               (std::string(distro) + " creates named user account").c_str());
            const auto passwordCommand = std::find_if(plan->commands.begin(), plan->commands.end(),
                [](const gamma::FinalizeCommand& command) { return command.sensitiveStdin; });
            const bool rpmTarget = distro == std::string("fedora") ||
                distro == std::string("rocky") || distro == std::string("almalinux");
            const bool passwordInvocation = passwordCommand != plan->commands.end() &&
                (rpmTarget
                    ? passwordCommand->executable == "chpasswd" &&
                      std::find(passwordCommand->arguments.begin(), passwordCommand->arguments.end(), "-P") != passwordCommand->arguments.end() &&
                      std::find(passwordCommand->arguments.begin(), passwordCommand->arguments.end(), "-c") != passwordCommand->arguments.end() &&
                      std::find(passwordCommand->arguments.begin(), passwordCommand->arguments.end(), "SHA512") != passwordCommand->arguments.end()
                    : !passwordCommand->arguments.empty() &&
                      passwordCommand->arguments.back() == "chpasswd");
            failures += !check(passwordInvocation,
                               (std::string(distro) + " sets password using protected offline chpasswd input").c_str());
            if (rpmTarget) {
                const auto labelPosition = [&](const std::string& reference,
                                                const std::string& targetFile) {
                    return std::find_if(plan->commands.begin(), plan->commands.end(),
                        [&](const gamma::FinalizeCommand& command) {
                            return command.executable == "chcon" &&
                                   command.arguments == std::vector<std::string>{
                                       "--reference=" + reference, targetFile};
                        });
                };
                const auto passwdBefore = labelPosition("/etc/passwd", (root / "etc/passwd").string());
                const auto shadowBefore = labelPosition("/etc/shadow", (root / "etc/shadow").string());
                const auto passwdAfter = std::find_if(std::next(passwordCommand), plan->commands.end(),
                    [&](const gamma::FinalizeCommand& command) {
                        return command.executable == "chcon" &&
                               command.arguments == std::vector<std::string>{
                                   "--reference=/etc/passwd", (root / "etc/passwd").string()};
                    });
                const auto shadowAfter = std::find_if(std::next(passwordCommand), plan->commands.end(),
                    [&](const gamma::FinalizeCommand& command) {
                        return command.executable == "chcon" &&
                               command.arguments == std::vector<std::string>{
                                   "--reference=/etc/shadow", (root / "etc/shadow").string()};
                    });
                failures += !check(passwdBefore < passwordCommand && shadowBefore < passwordCommand &&
                                   passwdAfter != plan->commands.end() && shadowAfter != plan->commands.end(),
                                   (std::string(distro) + " labels account files before and after chpasswd rewrites them").c_str());
            }
            const std::string passwordPackage =
                distro == std::string("debian") || distro == std::string("ubuntu") ? "passwd" :
                distro == std::string("fedora") || distro == std::string("rocky") ||
                distro == std::string("almalinux") ? "shadow-utils" : "shadow";
            failures += !check(std::any_of(plan->commands.begin(), plan->commands.end(),
                               [&](const gamma::FinalizeCommand& command) {
                                   return std::find(command.arguments.begin(), command.arguments.end(),
                                                    passwordPackage) != command.arguments.end();
                               }),
                               (std::string(distro) + " installs its native password utilities").c_str());
            if (distro == std::string("fedora") || distro == std::string("rocky") ||
                distro == std::string("almalinux")) {
                const auto hasPackage = [&](const std::string& package) {
                    return std::any_of(plan->commands.begin(), plan->commands.end(),
                        [&](const gamma::FinalizeCommand& command) {
                            return std::find(command.arguments.begin(), command.arguments.end(),
                                             package) != command.arguments.end();
                        });
                };
                failures += !check(hasPackage("cracklib-dicts") && hasPackage("gawk") &&
                                   !hasPackage("btrfs-progs"),
                                   (std::string(distro) + " installs password dictionary and GRUB runtime dependencies without unsupported Btrfs tooling").c_str());
                failures += !check(std::any_of(plan->notes.begin(), plan->notes.end(),
                                   [](const std::string& note) {
                                       return note.find("host SELinux mount is excluded") != std::string::npos;
                                   }),
                                   (std::string(distro) + " documents target-side SELinux isolation").c_str());
            }
            if (distro == std::string("rocky") || distro == std::string("almalinux")) {
                failures += !check(std::any_of(plan->commands.begin(), plan->commands.end(),
                                   [](const gamma::FinalizeCommand& command) {
                                       const auto& args = command.arguments;
                                       return std::find(args.begin(), args.end(), "--disablerepo=*") != args.end() &&
                                              std::find(args.begin(), args.end(), "--enablerepo=gamma-baseos") != args.end() &&
                                              std::find(args.begin(), args.end(), "--enablerepo=gamma-appstream") != args.end();
                                   }),
                                   (std::string(distro) + " finalization uses only the explicit installer repositories").c_str());
                failures += !check(std::any_of(plan->commands.begin(), plan->commands.end(),
                                   [](const gamma::FinalizeCommand& command) {
                                       return std::find(command.arguments.begin(), command.arguments.end(),
                                                        "kernel") != command.arguments.end();
                                   }),
                                   (std::string(distro) + " installs the kernel meta-package and its required module subpackages").c_str());
            }
            failures += !check(plan->confirmation.rfind("FINALIZE ", 0) == 0,
                               (std::string(distro) + " uses explicit confirmation").c_str());
        }
    }

    std::string error;

    auto debianUefi = requestFor(base / "debian", "debian");
    auto debianUefiPlan = gamma::createFinalizePlan(debianUefi, error);
    failures += !check(debianUefiPlan &&
        std::any_of(debianUefiPlan->commands.begin(), debianUefiPlan->commands.end(),
            [](const gamma::FinalizeCommand& command) {
                const auto rendered = gamma::renderFinalizeCommand(command);
                return rendered.find("DEBIAN_FRONTEND=noninteractive") != std::string::npos &&
                       rendered.find("Dpkg::Options::=--force-confdef") != std::string::npos &&
                       rendered.find("Dpkg::Options::=--force-confold") != std::string::npos;
            }),
        "Debian APT install is noninteractive and preserves local conffiles");

    auto ubuntu = requestFor(base / "ubuntu", "ubuntu");
    auto ubuntuPlan = gamma::createFinalizePlan(ubuntu, error);
    failures += !check(ubuntuPlan &&
        std::any_of(ubuntuPlan->commands.begin(), ubuntuPlan->commands.end(),
            [](const gamma::FinalizeCommand& command) {
                const auto rendered = gamma::renderFinalizeCommand(command);
                return rendered.find("DEBIAN_FRONTEND=noninteractive") != std::string::npos &&
                       rendered.find("Dpkg::Options::=--force-confold") != std::string::npos;
            }),
        "Ubuntu APT install is noninteractive and preserves local conffiles");

    for (const auto* distro : {"debian", "ubuntu"}) {
        auto packagePlan = gamma::createFinalizePlan(requestFor(base / distro, distro), error);
        const auto hasPackage = [&](const std::string& package) {
            return packagePlan && std::any_of(packagePlan->commands.begin(), packagePlan->commands.end(),
                [&](const gamma::FinalizeCommand& command) {
                    return std::find(command.arguments.begin(), command.arguments.end(), package) != command.arguments.end();
                });
        };
        failures += !check(hasPackage("e2fsprogs") && hasPackage("file"),
                           (std::string(distro) + " includes ext4 and post-install helper packages").c_str());
    }

    auto debian = requestFor(base / "debian", "debian");
    debian.firmware = gamma::FirmwareMode::Bios;
    debian.espUuid.clear();
    debian.bootDisk = "/dev/sda";
    auto bios = gamma::createFinalizePlan(debian, error);
    failures += !check(bios && bios->fstab.find("vfat") == std::string::npos,
                       "BIOS plan does not create an ESP entry");

    auto adaptiveRequest = requestFor(base / "debian", "debian");
    adaptiveRequest.enableGammaAdaptive = true;
    auto adaptivePlan = gamma::createFinalizePlan(adaptiveRequest, error);
    failures += !check(adaptivePlan &&
                       std::any_of(adaptivePlan->notes.begin(), adaptivePlan->notes.end(),
                           [](const std::string& note) {
                               return note.find("Gamma Adaptive Tuning") != std::string::npos;
                           }),
                       "optional Gamma Adaptive plan is included");

    auto invalid = requestFor(base / "debian", "debian");
    invalid.username = "-bad";
    failures += !check(!gamma::createFinalizePlan(invalid, error), "option-like username rejected");

    invalid = requestFor(base / "debian", "debian");
    invalid.timezone = "../../etc/shadow";
    failures += !check(!gamma::createFinalizePlan(invalid, error), "timezone traversal rejected");

    invalid = requestFor(base / "debian", "debian");
    invalid.rootFilesystem = "vfat";
    failures += !check(!gamma::createFinalizePlan(invalid, error), "unsupported root filesystem rejected");

    invalid = requestFor(base / "debian", "debian");
    invalid.keyboardLayout = "../etc/passwd";
    failures += !check(!gamma::createFinalizePlan(invalid, error), "keyboard layout traversal rejected");

    invalid = requestFor(base / "debian", "debian");
    invalid.keyboardToggle = "arbitrary-option";
    failures += !check(!gamma::createFinalizePlan(invalid, error), "unsupported keyboard toggle rejected");

    invalid = requestFor(base / "debian", "debian");
    invalid.fullName = "Invalid:Name";
    failures += !check(!gamma::createFinalizePlan(invalid, error), "unsafe full name rejected");

    invalid = requestFor(base / "debian", "opensuse");
    failures += !check(!gamma::createFinalizePlan(invalid, error), "detection-only distro cannot finalize");

    fs::remove_all(base, ec);
    return failures == 0 ? 0 : 1;
}
