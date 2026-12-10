# meta-mugesh

[![CI](https://github.com/MUGESH-KUMAR-M/meta-mugesh/actions/workflows/ci.yml/badge.svg)](https://github.com/MUGESH-KUMAR-M/meta-mugesh/actions/workflows/ci.yml)

A Yocto Project layer that builds a small **systemd-based Embedded Linux image for ARM64** (`qemuarm64`) and ships **edgemon**, my own system health monitor written in C. The same edgemon source is also packaged as a **Debian `.deb`**. Everything is tested automatically: unit and integration tests on the host, the same tests on the target as a Yocto ptest, and runtime tests on the booted image in QEMU.

| | |
|---|---|
| Yocto release | Scarthgap (5.0 LTS), Poky reference distro |
| Machine | `qemuarm64` (AArch64, emulated by QEMU; no hardware needed) |
| Init system | systemd |
| Build host | Ubuntu 24.04, x86_64 |

## Results

From a full build and test run on 10 December 2026 (Poky 5.0.22, kernel 6.6.162, layer commit `d8527bf`):

| Check | Result |
|---|---|
| `bitbake mugesh-image-minimal` | 5,464 tasks, all succeeded; edgemon passes Yocto package QA |
| `bitbake -c testimage` (QEMU, cortex-a57, 4 CPUs, 256 MB) | **10 / 10 passed** |
| ptest on the ARM64 target | 59 passed, 0 failed, 1 skipped (notify protocol check needs python3, not in the image) |
| `systemd-analyze security edgemon` on the target | **0.2 SAFE** |
| `yocto-check-layer` | PASS (8 checks) |
| lintian on the `.deb` | no errors or warnings |
| Root filesystem | 25 MB compressed (`.tar.bz2`) |

edgemon on the booted image, from the journal:

```
edgemon 1.0.0 started on Linux 6.6.162-yocto-standard (aarch64), interval 10s, watchdog on
cpu=1.0% mem=66MiB/227MiB (29.3%) load=0.54,0.13,0.04 uptime=30s
```

testimage results:

```
ping.PingTest.test_ping                          PASSED
ssh.SSHTest.test_ssh                             PASSED
edgemon.EdgemonTest.test_arch_is_aarch64         PASSED
edgemon.EdgemonTest.test_service_active          PASSED
edgemon.EdgemonTest.test_status_line             PASSED
edgemon.EdgemonTest.test_journal_output          PASSED
edgemon.EdgemonTest.test_runs_sandboxed          PASSED
edgemon.EdgemonTest.test_security_exposure       PASSED
edgemon.EdgemonTest.test_restart_on_crash        PASSED
edgemon.EdgemonTest.test_ptest                   PASSED
```

## Repository layout

```
meta-mugesh/
├── conf/layer.conf                      layer definition (LAYERSERIES_COMPAT = scarthgap)
├── recipes-apps/edgemon/
│   ├── edgemon_1.0.bb                    recipe: cross-compile, install, systemd, ptest
│   └── files/run-ptest                   ptest entry point
├── recipes-images/images/
│   └── mugesh-image-minimal.bb           core-image-minimal + edgemon + ptest + dropbear
├── lib/oeqa/runtime/cases/edgemon.py     runtime tests run on the booted image (testimage)
├── edgemon/                              the application, packaged independently
│   ├── src/                              edgemon.c, procstat.[ch] (/proc parsers), notify.[ch] (sd_notify)
│   ├── tests/                            C unit tests, POSIX-sh integration tests, /proc fixtures
│   ├── edgemon.service                   hardened systemd unit
│   ├── edgemon.1                         man page
│   ├── debian/                           Debian packaging (3.0 native, debhelper 13)
│   └── Makefile                          build / check / install / install-unit / install-tests
├── scripts/build.sh                      one-command build (+ --test for QEMU runtime tests)
└── .github/workflows/ci.yml              CI: gcc/clang, sanitizers, aarch64 cross, .deb, layer check
```

## edgemon

edgemon samples CPU usage, memory, load average and uptime from `/proc` and prints one line per sample:

```
cpu=3.2% mem=41MiB/1987MiB (2.1%) load=0.00,0.01,0.00 uptime=93s
```

- **CPU %** comes from the difference between two `/proc/stat` readings. **Memory** uses `MemAvailable`, with the classic `MemFree + Buffers + Cached` estimate as a fallback for kernels older than 3.14.
- **Thresholds** (`-c`, `-m`, default 90 %): a sample at or above a threshold is logged as a warning and tagged `[cpu high]`, `[mem high]` or `[cpu+mem high]`.
- **systemd integration without libsystemd:** edgemon speaks the `sd_notify` protocol directly over the `$NOTIFY_SOCKET` datagram socket. It sends `READY=1`, puts the latest sample in `STATUS=` (shown by `systemctl status`), sends `STOPPING=1` and pings `WATCHDOG=1` at half the `WatchdogSec` period. If the main loop hangs, systemd kills it and restarts it.
- **journald priorities:** when stdout is the journal (checked through `$JOURNAL_STREAM`), lines carry `<6>`, `<4>` or `<3>` prefixes, so `journalctl -u edgemon -p warning` shows only the warnings.
- **Clean shutdown:** SIGTERM interrupts the sleep immediately and the process exits with status 0.
- **Exit codes:** 0 OK, 1 bad command line, 2 `/proc` unreadable.

```
edgemon [-i SEC] [-n N | -1] [-c PCT] [-m PCT] [-P DIR] | -V | -h
```

### Sandboxed service

`edgemon.service` runs as `Type=notify` with `WatchdogSec=30` and a strict sandbox: `DynamicUser=yes` (never root), `ProtectSystem=strict`, no capabilities, `PrivateNetwork=yes`, `RestrictAddressFamilies=AF_UNIX`, `SystemCallFilter=@system-service`, `MemoryDenyWriteExecute=yes` and more. The runtime test fails if `systemd-analyze security` rates the unit's exposure at 3.0 or above.

## Testing

The test suite has **64 checks** and runs in four places:

| Where | How | What |
|---|---|---|
| Host | `make -C edgemon check` | C unit tests of the parsers, integration tests of the binary against `/proc` fixtures (normal, pre-3.14 kernel, high memory, corrupt files), CLI validation, SIGTERM handling, journald prefixes, and a Python stand-in for systemd that checks the notify/watchdog messages |
| Debian build | `dh_auto_test` | the same suite during `dpkg-buildpackage` |
| Target (ARM64) | `ptest-runner edgemon` | the same suite on the image; POSIX sh, so it runs under BusyBox |
| Booted image | `bitbake -c testimage` | oeqa runtime tests over SSH: architecture is aarch64, service active, `STATUS=` text, journal output, not running as root, security exposure < 3.0, restart after SIGKILL, ptest passes |

CI (GitHub Actions) also builds with **gcc and clang using `-Werror`**, runs the suite under **AddressSanitizer + UBSan**, runs **cppcheck** and **shellcheck**, **cross-compiles for aarch64 and runs the tests under QEMU user mode**, builds the `.deb` and checks it with **lintian**, installs it and checks the live service, and runs **`yocto-check-layer`** on the layer.

## Build the image

Host packages (Ubuntu 24.04):

```bash
sudo apt install build-essential chrpath cpio debianutils diffstat file gawk gcc git \
  iputils-ping libacl1 liblz4-tool locales python3 python3-git python3-jinja2 \
  python3-pexpect python3-subunit socat texinfo unzip wget xz-utils zstd
# Ubuntu 24.04 blocks the unprivileged user namespaces BitBake uses; this lasts until reboot
sudo sysctl kernel.apparmor_restrict_unprivileged_userns=0
```

Then:

```bash
mkdir yocto && cd yocto
git clone https://github.com/MUGESH-KUMAR-M/meta-mugesh.git
./meta-mugesh/scripts/build.sh          # clones poky (scarthgap) if needed, configures, builds
./meta-mugesh/scripts/build.sh --test   # ...and boots it in QEMU to run the runtime tests
```

`build.sh` keeps all of its settings in `build/conf/auto.conf`, so `local.conf` stays the stock template. The first build compiles the toolchain and image from source. Expect several hours and about 40–60 GB of disk space; `rm_work` is enabled to keep disk use down.

### How the recipe works

- The edgemon source lives at the top of the repository, so one tree serves both the Yocto image and the `.deb`. `FILESEXTRAPATHS` points the recipe at it, and `SRC_URI = "file://edgemon/"` copies it into the work directory.
- `oe_runmake` runs the Makefile with the **aarch64 cross toolchain**: `CC`, `CFLAGS` and `LDFLAGS` come from BitBake's environment, so Yocto's QA checks (GNU_HASH, debug info) pass.
- `inherit systemd` installs and enables `edgemon.service`. `inherit ptest` builds the unit tests and installs the suite to `/usr/lib/edgemon/ptest`.

## Run in QEMU

```bash
source poky/oe-init-build-env build
runqemu qemuarm64 nographic slirp
```

Log in as `root` (development image, no password), then:

```
root@qemuarm64:~# uname -m
aarch64
root@qemuarm64:~# systemctl status edgemon
root@qemuarm64:~# journalctl -u edgemon -p warning
root@qemuarm64:~# ptest-runner edgemon
root@qemuarm64:~# systemd-analyze security edgemon
```

Exit QEMU with `Ctrl-A` then `X`.

## Debian package

```bash
sudo apt install debhelper devscripts
cd edgemon && dpkg-buildpackage -us -uc -b
sudo apt install ../edgemon_1.0.0_*.deb     # installs, enables and starts edgemon.service
```

## Maintainer

Mugesh Kumar M <mugeshkumar971@gmail.com>

To contribute, open a pull request or send a patch (`git format-patch`) by email. Please run `make -C edgemon check` before submitting.

## License

MIT. See [LICENSE](LICENSE).
