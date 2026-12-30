# Gamma Adaptive Tuning

Gamma Adaptive Tuning is an optional finalization feature for installations launched from a Gamma Live Session. It ports the policy used by Gamma Legacy and keeps the selected settings in the installed system.

## Detection

The live environment is inspected for:
- Total RAM from `/proc/meminfo`.
- Online CPU thread count.
- Battery presence under `/sys/class/power_supply`.
- Rotational/non-rotational block storage under `/sys/block`.

These values describe the installer host. The detected profile is stored in `/etc/gamma/adaptive-tuning.conf` as `GAMMA_TUNING=adaptive`, `GAMMA_COMPATIBILITY=aggressive-safe`, and `GAMMA_APPLICATION=both`, plus the hardware snapshot.

## Gamma memory profiles

| Detected RAM | Profile | ZRAM percentage |
|---:|---|---:|
| 512 MiB or less | `ultra_low` | 300 |
| 513–1024 MiB | `low` | 150 |
| 1025–2048 MiB | `balanced` | 100 |
| 2049–4096 MiB | `standard` | 75 |
| More than 4096 MiB | `standard` | 50 |

When RAM cannot be detected, the profile is `unknown` and no ZRAM allocation is applied.

## Optional services

- **ZRAM:** if the target already contains `zram-tools` or an installed `zramswap.service`, write `/etc/default/zramswap` with `ALGO=lz4`, the selected `PERCENT`, and `PRIORITY=100`, then enable the service.
- **TLP:** enable only when the live host has a battery, the target contains TLP, and `power-profiles-daemon` is absent.
- **preload:** disable on 1 GiB RAM or less; otherwise preserve/enable the existing service when installed.
- **EarlyOOM:** enable when installed. On 1 GiB RAM or less, set `EARLYOOM_ARGS="-m 5 -s 5"`.

The installer does not download or install ZRAM, TLP, preload, EarlyOOM or other optional packages as part of this tuning step. Missing packages/services are skipped. Service enablement is attempted through `systemctl --root` and failures are reported without silently installing replacements.

## Moksha profile migration

If `/home/gamma/.e` exists in the live Gamma session, Adaptive Tuning copies it to `/home/<new-user>/.e` in the target and applies the new account ownership recursively. An existing target `.e` directory is preserved and is never overwritten.

## Safety and scope

- The TUI asks before applying tuning. On Gamma live media with `/home/gamma/.e`, the default answer is yes; other live environments default to no.
- Tuning is applied after the account is created and before boot-artifact verification.
- It only modifies the target root and does not tune the live session.
- The current port records CPU/storage facts but does not yet change scheduler, I/O, or CPU governor settings based on them.
- This feature is part of the finalization path; it does not make a distro fully supported without a passing blank-disk first-boot test.
