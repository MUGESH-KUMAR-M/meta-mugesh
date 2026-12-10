SUMMARY = "edgemon: lightweight system health monitor for embedded Linux"
DESCRIPTION = "Samples CPU, memory, load average and uptime from /proc and logs one line per \
sample. Runs as a sandboxed Type=notify systemd service with a watchdog."
HOMEPAGE = "https://github.com/MUGESH-KUMAR-M/meta-mugesh"
SECTION = "admin"
LICENSE = "MIT"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/MIT;md5=0835ade698e0bcf8506ecda2f7b4f302"

# The source tree lives at the top of this repository, next to its Debian
# packaging, so one source serves the Yocto image and the .deb.
FILESEXTRAPATHS:prepend := "${THISDIR}/../..:"
SRC_URI = "file://edgemon/ \
           file://run-ptest \
          "
S = "${WORKDIR}/edgemon"

inherit systemd ptest

SYSTEMD_SERVICE:${PN} = "edgemon.service"
SYSTEMD_AUTO_ENABLE = "enable"

# The Makefile takes CC/CFLAGS/LDFLAGS from the cross-toolchain environment.
EXTRA_OEMAKE = "PREFIX=${prefix} UNITDIR=${systemd_system_unitdir}"

do_compile() {
    oe_runmake edgemon
}

do_compile_ptest() {
    oe_runmake tests/test_procstat
}

do_install() {
    oe_runmake install install-unit DESTDIR=${D}
}

do_install_ptest() {
    oe_runmake install-tests DESTDIR=${D} TESTDIR=${PTEST_PATH}
}

FILES:${PN} += "${systemd_system_unitdir}/edgemon.service"
