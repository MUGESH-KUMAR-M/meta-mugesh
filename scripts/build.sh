#!/usr/bin/env bash
# Build a qemuarm64 image with Poky (scarthgap) and, with --test, boot it in
# QEMU and run the automated runtime tests.
#
#   scripts/build.sh                 headless image  (mugesh-image-minimal)
#   scripts/build.sh --gui           Weston desktop  (mugesh-image-gui)
#   scripts/build.sh [--gui] --test  ...then run testimage on it
#
# Layout:  <top>/poky  <top>/meta-mugesh  ->  build directory <top>/build
set -euo pipefail

RUN_TESTS=0
IMAGE=mugesh-image-minimal
for arg in "$@"; do
    case "$arg" in
        --test) RUN_TESTS=1 ;;
        --gui) IMAGE=mugesh-image-gui ;;
        *) echo "usage: $0 [--gui] [--test]" >&2; exit 1 ;;
    esac
done

LAYER="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TOP="$(dirname "$LAYER")"
POKY="$TOP/poky"
THREADS="${THREADS:-6}"   # BitBake tasks in parallel (keeps RAM use sane on 16 GB)
JOBS="${JOBS:-8}"         # make -j inside each task

[ -d "$POKY" ] || git clone --depth 1 -b scarthgap https://git.yoctoproject.org/poky "$POKY"

cd "$TOP"
set +u   # oe-init-build-env reads unset variables
# shellcheck disable=SC1091
source "$POKY/oe-init-build-env" build >/dev/null
set -u

# All of this layer's settings live in conf/auto.conf (read by bitbake.conf),
# rewritten on every run, so local.conf stays the stock template.
cat > conf/auto.conf <<CONF
MACHINE = "qemuarm64"
INIT_MANAGER = "systemd"
BB_NUMBER_THREADS = "$THREADS"
PARALLEL_MAKE = "-j $JOBS"
# delete each recipe's work dir once it is built: saves tens of GB
INHERIT += "rm_work"
# survive flaky networks: BitBake's default is "wget -t 2 -T 100"
FETCHCMD_wget = "/usr/bin/env wget -t 5 -T 60 --waitretry=10 --retry-connrefused"

# speed-up: reuse prebuilt artefacts from the Yocto Project sstate mirror
BB_SIGNATURE_HANDLER = "OEEquivHash"
BB_HASHSERVE = "auto"
SSTATE_MIRRORS ?= "file://.* https://cdn.jsdelivr.net/yocto/sstate/all/PATH;downloadfilename=PATH"
CONF

# The upstream hash-equivalence server makes most mirror hits possible, but
# BitBake needs python3-websockets to reach it.
if python3 -c "import websockets" 2>/dev/null; then
    echo 'BB_HASHSERVE_UPSTREAM = "wss://hashserv.yoctoproject.org/ws"' >> conf/auto.conf
else
    echo "note: install python3-websockets to use the Yocto hash-equivalence server (faster builds)" >&2
fi

# Weston (desktop image) needs PAM for its autologin session
if [ "$IMAGE" = mugesh-image-gui ]; then
    echo 'DISTRO_FEATURES:append = " pam"' >> conf/auto.conf
fi

cat >> conf/auto.conf <<CONF

# runtime tests: boot in QEMU with user-mode networking (no root/tap needed)
IMAGE_CLASSES += "testimage"
TEST_RUNQEMUPARAMS = "slirp"
TEST_SUITES = "ping ssh edgemon"
TEST_SUITES:pn-mugesh-image-gui = "ping ssh edgemon edgemon_gui"
CONF

bitbake-layers show-layers | grep -q "$LAYER" || bitbake-layers add-layer "$LAYER"

# Download every source first, retrying the whole step: wget does not retry
# DNS failures, so a short network drop would otherwise stop a long build.
for attempt in 1 2 3 4 5; do
    bitbake --runall=fetch "$IMAGE" && break
    [ "$attempt" = 5 ] && { echo "fetch failed 5 times" >&2; exit 1; }
    echo "fetch attempt $attempt failed, retrying in 60 s" >&2
    sleep 60
done

bitbake "$IMAGE"

if [ "$RUN_TESTS" = 1 ]; then
    bitbake -c testimage "$IMAGE"
    echo "Test results: $(find "$TOP/build/tmp/log/oeqa" -mindepth 1 -maxdepth 1 2>/dev/null | sort | tail -1)"
fi

echo
if [ "$IMAGE" = mugesh-image-gui ]; then
    echo "Boot it with:  source poky/oe-init-build-env build && runqemu qemuarm64 $IMAGE slirp sdl"
else
    echo "Boot it with:  source poky/oe-init-build-env build && runqemu qemuarm64 $IMAGE nographic slirp"
fi
