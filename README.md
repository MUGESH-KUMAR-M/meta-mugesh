# meta-mugesh

A Yocto Project layer that builds a small **systemd-based Embedded Linux image for ARM64** (`qemuarm64`) and adds my own C daemon, `sysmon`, as a systemd service. The image boots and runs in QEMU, so no hardware is needed.

- **Yocto release:** Scarthgap (5.0 LTS), Poky reference distro
- **Machine:** `qemuarm64` (AArch64, emulated by QEMU)
- **Init system:** systemd
- **Build host:** Ubuntu 24.04, x86_64

## What's in the layer

```
meta-mugesh/
├── conf/layer.conf                          layer definition (compatible with scarthgap)
├── recipes-apps/sysmon/
│   ├── sysmon_1.0.bb                         recipe: cross-compiles sysmon, installs binary + unit
│   └── files/
│       ├── sysmon.c                          the daemon (C, POSIX)
│       ├── Makefile                          uses the toolchain's CC/CFLAGS/LDFLAGS
│       └── sysmon.service                    systemd unit, enabled at boot
├── recipes-images/images/
│   └── mugesh-image-minimal.bb               core-image-minimal + sysmon
└── scripts/build.sh                          one-command build
```

### sysmon

`sysmon` reads `/proc/loadavg`, `/proc/meminfo` and `/proc/uptime` and prints one line per interval to stdout, which systemd sends to the journal. It stops cleanly on SIGTERM.

```
sysmon [-i seconds] [-1]     # -i: interval 1..3600 (default 10), -1: one sample and exit
```

### How the recipe works

- `SRC_URI` pulls the local source files into the recipe's work directory.
- `do_compile` runs `oe_runmake`, so the Makefile uses the **aarch64 cross compiler** and flags that BitBake provides (passing `LDFLAGS` keeps Yocto's QA checks such as GNU_HASH happy).
- `do_install` installs `/usr/bin/sysmon` and the unit file into `${systemd_system_unitdir}`.
- `inherit systemd` with `SYSTEMD_AUTO_ENABLE = "enable"` enables the service when the image is created.

## Build

Host packages (Ubuntu 24.04):

```bash
sudo apt install build-essential chrpath cpio debianutils diffstat file gawk gcc git \
  iputils-ping libacl1 liblz4-tool locales python3 python3-git python3-jinja2 \
  python3-pexpect python3-subunit socat texinfo unzip wget xz-utils zstd
# Ubuntu 24.04 blocks the unprivileged user namespaces BitBake uses; allow them until next reboot
sudo sysctl kernel.apparmor_restrict_unprivileged_userns=0
```

Then:

```bash
mkdir yocto && cd yocto
git clone https://github.com/MUGESH-KUMAR-M/meta-mugesh.git
./meta-mugesh/scripts/build.sh        # clones poky (scarthgap) if needed, configures, builds
```

The first build compiles the whole toolchain and image from source, which takes a few hours and roughly 40–60 GB of disk space with `rm_work`.

## Run in QEMU

```bash
source poky/oe-init-build-env build
runqemu qemuarm64 nographic slirp
```

Log in as `root` (no password, development image), then:

```
root@qemuarm64:~# uname -m
aarch64
root@qemuarm64:~# systemctl status sysmon
root@qemuarm64:~# journalctl -u sysmon -n 5
```

Exit QEMU with `Ctrl-A` then `X`.
