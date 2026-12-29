# Adding a distribution backend

This guide is for contributors who want to add their distribution to Gamma Installer.

## 1. Confirm the native installation model

Research the distribution's current official documentation first. Record:
- Exact \`ID=\` values from \`/etc/os-release\`.
- Whether the project provides a supported bootstrap command, rootfs archive, or dedicated installer service.
- Host tools required by the method.
- Release names, target architectures, repository metadata and signature requirements.
- Steps required after the base filesystem is installed.

Do not force all distributions through one package manager. Debian-family systems, Arch, RPM systems, Alpine, Void, Gentoo and NixOS have different installation models.

## 2. Add identification separately

Extend \`gamma::Distribution\` in \`include/gamma/distro/adapter.hpp\` and handle the exact \`ID=\` value in \`src/distro/adapter.cpp\`. Add a fixture in \`tests/distro_adapters.cpp\`.

Only use \`ID_LIKE\` as family evidence; do not use it to select a native backend unless the distribution's own docs guarantee compatibility with that backend.

## 3. Implement a bootstrap backend

Implement \`gamma::BootstrapBackend\` from \`include/gamma/install/bootstrap.hpp\`:

\`\`\`cpp
class ExampleBackend final : public gamma::BootstrapBackend {
public:
    std::string_view id() const noexcept override { return "example"; }

    std::optional<gamma::BootstrapPlan> makePlan(
        const gamma::BootstrapRequest& request,
        std::string& error) const override {
        // Validate inputs, then return an executable plus a vector of arguments.
        // Do not run commands or assemble a shell string here.
    }
};
\`\`\`

Register it in \`makeDefaultBootstrapRegistry()\` in \`src/install/bootstrap.cpp\`.

The backend must:
- Return a native command plan only when inputs are valid.
- Pass the target root as a separate argument.
- Validate release names and package tokens.
- Preserve upstream package signature verification.
- State whether it uses host configuration such as mirrors or repository definitions.
- Document native architecture and cross-architecture limits.
- Never partition, format, mount, or install a bootloader.

## 4. Add tests

Add positive tests for valid plans and negative tests for:
- Unknown or malformed release identifiers.
- Invalid package names and option-like tokens.
- Invalid repository URLs.
- Relative, missing, symbolic-link or non-empty target directories.
- Duplicate backend registration and unsupported IDs where applicable.

Unit tests must inspect the executable and argument vector. Do not run real package managers from unit tests.

## 5. Prove it in a disposable VM

Add a CI job using an official cloud image or install ISO and a disposable virtual disk. Record the release, architecture, firmware mode, repository, package-manager version and complete logs.

A passing unit test proves command construction only. A backend becomes supported only after an actual base bootstrap is verified in a disposable guest and reviewed.

## 6. Document the support level

Update the README support table and distinguish:
- **Detected:** Gamma can identify the installed/source distribution.
- **Bootstrap backend:** Gamma can create a native base-system bootstrap plan.
- **VM-tested:** the backend has completed an actual bootstrap in a disposable guest.
- **Complete installer:** storage, system configuration, initramfs and bootloader workflows are implemented and tested.

Do not label a distribution fully supported based only on detection or a dry-run plan.
