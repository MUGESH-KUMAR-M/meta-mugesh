SUMMARY = "Weston desktop image for qemuarm64 with the edgemon desktop app"
DESCRIPTION = "core-image-weston plus edgemon (headless service), edgemon-gui (GTK 3 app \
started on the Weston desktop), the edgemon ptest suite and systemd-analyze."
LICENSE = "MIT"

require recipes-graphics/images/core-image-weston.bb

# Weston in poky needs "pam"; skip the image cleanly on distros without it
inherit features_check
REQUIRED_DISTRO_FEATURES = "wayland systemd pam"

IMAGE_INSTALL:append = " \
    edgemon \
    edgemon-gui \
    edgemon-ptest \
    ptest-runner \
    systemd-analyze \
"

# GTK + Weston need more than the 256 MB default
QB_MEM = "-m 1024"
