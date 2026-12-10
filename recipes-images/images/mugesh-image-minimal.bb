SUMMARY = "core-image-minimal plus the sysmon daemon"
DESCRIPTION = "Small systemd-based image for qemuarm64 that ships the sysmon service from meta-mugesh."

require recipes-core/images/core-image-minimal.bb

IMAGE_INSTALL:append = " sysmon"
