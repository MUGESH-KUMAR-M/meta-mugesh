SUMMARY = "Minimal systemd image for qemuarm64 with the edgemon service"
DESCRIPTION = "core-image-minimal plus edgemon, its on-target test suite (ptest) and \
an SSH server so the image can be tested automatically with testimage."
LICENSE = "MIT"

require recipes-core/images/core-image-minimal.bb

IMAGE_FEATURES += "ssh-server-dropbear"

IMAGE_INSTALL:append = " \
    edgemon \
    edgemon-ptest \
    ptest-runner \
    systemd-analyze \
"
