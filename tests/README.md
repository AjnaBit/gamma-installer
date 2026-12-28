# Tests

## Automated CI tests

The CI workflow builds the project and runs the version and runtime-detection tests.
These tests use controlled inputs and do not replace testing on real Linux guests.

## VM integration tests

See [VM Integration Testing](vm/README.md) for the manual virtual-machine matrix.

The initial distribution matrix includes:
- Debian (Live and installed)
- Arch Linux (Live and installed)
- Fedora (Live and installed)

Record the exact release, architecture, hypervisor configuration, output, and result.
All source/runtime detection tests must remain read-only.
