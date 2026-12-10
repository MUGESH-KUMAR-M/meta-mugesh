# SPDX-License-Identifier: MIT
#
# Runtime tests for the Weston desktop image (mugesh-image-gui):
#   bitbake -c testimage mugesh-image-gui
import os
import time

from oeqa.core.decorator.depends import OETestDepends
from oeqa.runtime.case import OERuntimeTestCase
from oeqa.runtime.decorator.package import OEHasPackage


class EdgemonGuiTest(OERuntimeTestCase):

    def wait_active(self, unit, seconds=60):
        state = ''
        for _ in range(seconds // 2):
            _, state = self.target.run('systemctl is-active %s' % unit)
            if state.strip() == 'active':
                return
            time.sleep(2)
        self.fail('%s is %s:\n%s' % (unit, state.strip(),
                  self.target.run('systemctl status %s --no-pager -l' % unit)[1]))

    @OETestDepends(['ssh.SSHTest.test_ssh'])
    @OEHasPackage(['weston'])
    def test_weston_running(self):
        self.wait_active('weston.service')
        status, output = self.target.run('systemctl get-default')
        self.assertEqual(output.strip(), 'graphical.target', msg=output)

    @OETestDepends(['edgemon_gui.EdgemonGuiTest.test_weston_running'])
    @OEHasPackage(['edgemon-gui'])
    def test_desktop_config(self):
        # the drop-in replaces ExecStart so Weston loads the edgemon desktop config
        _, dropins = self.target.run('systemctl show -p DropInPaths --value weston')
        self.assertIn('50-edgemon-desktop.conf', dropins, msg=dropins)
        _, pid = self.target.run('systemctl show -p MainPID --value weston')
        status, cmdline = self.target.run('tr "\\0" " " < /proc/%s/cmdline' % pid.strip())
        self.assertIn('--config=/usr/share/edgemon/desktop/weston.ini', cmdline, msg=cmdline)
        status, output = self.target.run('find /usr/share/fonts -iname "cantarell*"')
        status = 0 if output.strip() else 1
        self.assertEqual(status, 0, msg='Cantarell font not installed: %s' % output)

    @OETestDepends(['edgemon_gui.EdgemonGuiTest.test_weston_running'])
    @OEHasPackage(['edgemon-gui'])
    def test_gui_running(self):
        self.wait_active('edgemon-gui.service')
        # stays up: no crash loop a few seconds later
        time.sleep(5)
        status, output = self.target.run('systemctl show -p NRestarts --value edgemon-gui')
        self.assertEqual(output.strip(), '0', msg=output)

    @OETestDepends(['edgemon_gui.EdgemonGuiTest.test_gui_running'])
    def test_gui_is_wayland_client_not_root(self):
        _, pid = self.target.run('systemctl show -p MainPID --value edgemon-gui')
        pid = pid.strip()
        status, output = self.target.run('grep "^Uid:" /proc/%s/status' % pid)
        self.assertEqual(status, 0, msg=output)
        self.assertNotIn('0', output.split()[1:], msg=output)
        # connected to Weston's socket
        status, output = self.target.run('cat /proc/%s/environ | tr "\\0" "\\n" | grep ^WAYLAND_DISPLAY=' % pid)
        self.assertIn('/run/wayland-0', output, msg=output)

    @OETestDepends(['edgemon_gui.EdgemonGuiTest.test_gui_running'])
    def test_screenshot(self):
        # QEMU renders the virtio-gpu framebuffer to a PNG on the build host
        time.sleep(10)  # let the charts collect a few samples
        outdir = os.path.join(self.td.get('T'), 'screenshots')
        os.makedirs(outdir, exist_ok=True)
        path = os.path.join(outdir, 'mugesh-image-gui-qemuarm64.png')
        self.target.runner.run_monitor('screendump', args={'filename': path, 'format': 'png'})
        self.assertTrue(os.path.exists(path) and os.path.getsize(path) > 10000,
                        msg='no screenshot written to %s' % path)
        self.logger.info('screenshot: %s' % path)
