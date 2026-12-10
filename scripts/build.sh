#!/usr/bin/env bash
# Build mugesh-image-minimal for qemuarm64 with Poky (scarthgap).
# Layout expected:  <top>/poky  <top>/meta-mugesh  ->  build goes to <top>/build
set -euo pipefail

TOP="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
POKY="$TOP/poky"
LAYER="$TOP/meta-mugesh"
THREADS="${THREADS:-6}"   # BitBake tasks in parallel (keep RAM use sane on 16 GB)
JOBS="${JOBS:-8}"         # make -j inside each task

[ -d "$POKY" ] || git clone --depth 1 -b scarthgap https://git.yoctoproject.org/poky "$POKY"

cd "$TOP"
# oe-init-build-env reads unset variables, so relax -u while sourcing it
set +u
# shellcheck disable=SC1091
source "$POKY/oe-init-build-env" build >/dev/null
set -u

CONF=conf/local.conf
if ! grep -q "meta-mugesh settings" "$CONF"; then
    cat >> "$CONF" <<CONF

# ---- meta-mugesh settings ----
MACHINE = "qemuarm64"
INIT_MANAGER = "systemd"
BB_NUMBER_THREADS = "$THREADS"
PARALLEL_MAKE = "-j $JOBS"
# delete each recipe's work dir after it is built: saves tens of GB
INHERIT += "rm_work"
CONF
fi

bitbake-layers show-layers | grep -q meta-mugesh || bitbake-layers add-layer "$LAYER"

bitbake mugesh-image-minimal
echo
echo "Done. Boot it with:  source poky/oe-init-build-env build && runqemu qemuarm64 nographic slirp"
