SUMMARY = "edgemon-gui: desktop view of system health for Weston"
DESCRIPTION = "GTK 3 app with live CPU and memory charts, stat tiles, a warning badge \
and the edgemon.service state, started on the Weston session by a sandboxed systemd unit. \
Also ships the desktop look: wallpaper, launcher icons and a weston.ini that a \
weston.service drop-in loads, so poky's weston-init stays unmodified."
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

# A Wayland client on the Weston session. poky's weston/weston-init need "pam"
# (autologin); without these features the recipe is skipped, not broken.
REQUIRED_DISTRO_FEATURES = "wayland systemd pam"

SYSTEMD_SERVICE:${PN} = "edgemon-gui.service"
SYSTEMD_AUTO_ENABLE = "enable"

EXTRA_OEMAKE = "PREFIX=${prefix} DATADIR=${datadir} UNITDIR=${systemd_system_unitdir}"

do_compile() {
    oe_runmake edgemon-gui
}

do_install() {
    oe_runmake install-gui install-desktop DESTDIR=${D}
}

FILES:${PN} += "${datadir}/edgemon/desktop ${systemd_system_unitdir}/weston.service.d"

# Weston + the edgemon service whose state it shows; Cantarell is the UI font
RDEPENDS:${PN} = "edgemon weston weston-init cantarell-fonts"
