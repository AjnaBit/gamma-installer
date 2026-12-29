# Contributing to Gamma Installer

Thanks for helping make Gamma Installer distribution-independent.

## Before opening a pull request

1. Read [the distribution backend guide](docs/ADDING_A_DISTRIBUTION.md).
2. Use the target distribution's official installation documentation as the source of truth. Review and update the matching workflow document under `docs/*_WORKFLOW.md` and the index in `docs/DISTRIBUTION_WORKFLOWS.md`.
3. Keep planning separate from execution. A plan must be safe to inspect and must not alter disks.
4. Never assemble a shell command string. Pass the executable and each argument separately.
5. Do not silently disable package signature checking, TLS verification, or repository authentication.
6. Do not add automatic partitioning, formatting, or disk selection without a separate design and safety review.
7. Add tests for supported release/architecture constraints, invalid input, and command construction.
8. Add a disposable QEMU/VM integration test before claiming a backend is supported.

## Pull request expectations

Include:
- Distribution name and exact \`ID=\` values from \`/etc/os-release\`.
- Native bootstrap/installer tool and minimum tested version.
- Official documentation links.
- Supported releases and architectures.
- Required packages on the live host.
- Repository and signature handling.
- A successful bootstrap log from a disposable VM.
- Known limitations and explicit non-goals.

A distribution being detected by Gamma Installer does not automatically make it installable. Keep detection and bootstrap support status distinct.
