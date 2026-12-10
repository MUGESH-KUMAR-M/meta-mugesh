SUMMARY = "edgemon-gui: desktop view of system health for Weston"
DESCRIPTION = "GTK 3 app with live CPU and memory charts, stat tiles, a warning badge \
and the edgemon.service state. Started on the Weston session by a sandboxed systemd unit."
HOMEPAGE = "https://github.com/MUGESH-KUMAR-M/meta-mugesh"
SECTION = "x11/apps"
LICENSE = "MIT"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/MIT;md5=0835ade698e0bcf8506ecda2f7b4f302"

# Same source tree as the edgemon recipe (top of this repository).
FILESEXTRAPATHS:prepend := "${THISDIR}/../..:"
SRC_URI = "file://edgemon/"
S = "${WORKDIR}/edgemon"

DEPENDS = "gtk+3"

inherit pkgconfig systemd features_check

# A Wayland client launched on the Weston session
REQUIRED_DISTRO_FEATURES = "wayland systemd"

SYSTEMD_SERVICE:${PN} = "edgemon-gui.service"
SYSTEMD_AUTO_ENABLE = "enable"

EXTRA_OEMAKE = "PREFIX=${prefix} UNITDIR=${systemd_system_unitdir}"

do_compile() {
    oe_runmake edgemon-gui
}

do_install() {
    oe_runmake install-gui DESTDIR=${D}
}

# The unit needs Weston and the edgemon service whose state it shows
RDEPENDS:${PN} = "edgemon weston-init"
