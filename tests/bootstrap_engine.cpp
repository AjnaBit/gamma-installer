#include "gamma/install/bootstrap.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include <unistd.h>
namespace fs = std::filesystem;
namespace {
bool check(bool ok, const char* name) {
    std::cout << (ok ? "[PASS] " : "[FAIL] ") << name << '\n';
    return ok;
}
gamma::BootstrapRequest requestFor(const fs::path& target, std::string distro, std::string release = {}) {
    gamma::BootstrapRequest request;
    request.distribution = std::move(distro);
    request.release = std::move(release);
    request.targetRoot = target.string();
    return request;
}
}
int main() {
    const auto root = fs::temp_directory_path() / ("gamma-bootstrap-tests-" + std::to_string(getpid()));
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);
    if (ec) return 2;
    int failures = 0;
    std::string error;
    const std::vector<std::pair<std::string, std::string>> supported = {
        {"debian", "trixie"}, {"ubuntu", "noble"}, {"arch", ""},
        {"fedora", "42"}, {"alpine", "v3.23"}, {"void", ""},
        {"rocky", "10"}, {"almalinux", "10"}
    };
    for (const auto& [distro, release] : supported) {
        const auto target = root / distro;
        fs::create_directories(target, ec);
        auto plan = gamma::createBootstrapPlan(requestFor(target, distro, release), error);
        failures += !check(plan.has_value(), (distro + " backend creates a plan").c_str());
        if (plan) {
            failures += !check(!plan->commands.empty(), (distro + " has a native command").c_str());
            failures += !check(plan->targetRoot == fs::canonical(target).string(),
                               (distro + " target canonicalized").c_str());
            if (distro == "fedora") {
                const auto& args = plan->commands.front().arguments;
                failures += !check(std::find(args.begin(), args.end(), "--use-host-config") != args.end() &&
                                   std::find(args.begin(), args.end(), "@core") == args.end() &&
                                   std::find(args.begin(), args.end(), "systemd") != args.end() &&
                                   std::find(args.begin(), args.end(), "shadow-utils") != args.end(),
                                   "Fedora uses host repositories and an explicit minimal base package set");
            }
            if (distro == "rocky" || distro == "almalinux") {
                const auto& args = plan->commands.front().arguments;
                failures += !check(std::find(args.begin(), args.end(), "--disablerepo=*") != args.end() &&
                                   std::find(args.begin(), args.end(), "--enablerepo=gamma-baseos") != args.end() &&
                                   std::find(args.begin(), args.end(), "--enablerepo=gamma-appstream") != args.end(),
                                   (distro + " selects only the installer BaseOS and AppStream repositories").c_str());
                failures += !check(plan->files.size() == 1 &&
                                   plan->files.front().relativePath == "etc/yum.repos.d/gamma-installer.repo",
                                   (distro + " writes official repository configuration").c_str());
                if (!plan->files.empty())
                    failures += !check(plan->files.front().content.find("gpgcheck=1") != std::string::npos &&
                                       plan->files.front().content.find("$basearch") != std::string::npos,
                                       (distro + " keeps RPM signature checks enabled").c_str());
            }
            if (distro == "alpine") {
                failures += !check(plan->files.size() == 1 &&
                                   plan->files.front().relativePath == "etc/apk/repositories" &&
                                   plan->files.front().content.find("/v3.23/main") != std::string::npos &&
                                   plan->files.front().content.find("/v3.23/community") != std::string::npos,
                                   "Alpine writes matching main and community repositories");
            }
        }
    }
    auto debian = requestFor(root / "debian", "debian", "trixie");
    debian.packages = {"vim", "openssh-server"};
    auto packagePlan = gamma::createBootstrapPlan(debian, error);
    failures += !check(packagePlan && packagePlan->commands.front().arguments.size() > 5,
                       "optional packages represented in plan");
    const auto espTarget = root / "target-with-esp";
    fs::create_directories(espTarget / "boot" / "efi", ec);
    auto espPlan = gamma::createBootstrapPlan(requestFor(espTarget, "debian", "trixie"), error);
    failures += !check(espPlan.has_value(), "empty /boot/efi mount layout is accepted for base deployment");
    std::ofstream bootFile(espTarget / "boot" / "unexpected-file");
    bootFile << "not an empty mountpoint";
    bootFile.close();
    failures += !check(!gamma::createBootstrapPlan(requestFor(espTarget, "debian", "trixie"), error),
                       "unexpected files under /boot are rejected");
    auto missingRelease = requestFor(root / "bad-release", "debian");
    fs::create_directories(root / "bad-release", ec);
    failures += !check(!gamma::createBootstrapPlan(missingRelease, error), "required release validation");
    auto unknown = requestFor(root / "unknown", "opensuse", "tumbleweed");
    fs::create_directories(root / "unknown", ec);
    failures += !check(!gamma::createBootstrapPlan(unknown, error), "detection does not imply install backend");
    auto badRelease = requestFor(root / "bad-release-token", "fedora", "42;touch");
    fs::create_directories(root / "bad-release-token", ec);
    failures += !check(!gamma::createBootstrapPlan(badRelease, error), "unsafe release token rejected");
    auto badPackage = requestFor(root / "bad-package", "arch");
    fs::create_directories(root / "bad-package", ec);
    badPackage.packages = {"--root=/"};
    failures += !check(!gamma::createBootstrapPlan(badPackage, error), "option-like package name rejected");
    auto badRepository = requestFor(root / "bad-repository", "void");
    fs::create_directories(root / "bad-repository", ec);
    badRepository.repository = "file:///etc";
    failures += !check(!gamma::createBootstrapPlan(badRepository, error), "non-http repository rejected");
    auto relative = requestFor(root / "debian", "debian", "trixie");
    relative.targetRoot = "relative/path";
    failures += !check(!gamma::createBootstrapPlan(relative, error), "relative target rejected");
    fs::remove_all(root, ec);
    return failures == 0 ? 0 : 1;
}
