# SPDX-License-Identifier: MIT
#
# Runtime tests for edgemon, run on the booted image by:
#   bitbake -c testimage mugesh-image-minimal
import re
import time

from oeqa.core.decorator.depends import OETestDepends
from oeqa.runtime.case import OERuntimeTestCase
from oeqa.runtime.decorator.package import OEHasPackage


class EdgemonTest(OERuntimeTestCase):

    @OETestDepends(['ssh.SSHTest.test_ssh'])
    def test_arch_is_aarch64(self):
        status, output = self.target.run('uname -m')
        self.assertEqual(status, 0, msg=output)
        self.assertEqual(output.strip(), 'aarch64')

    @OETestDepends(['ssh.SSHTest.test_ssh'])
    @OEHasPackage(['edgemon'])
    def test_service_active(self):
        # Type=notify: "active" only after edgemon sent READY=1
        for _ in range(10):
            status, output = self.target.run('systemctl is-active edgemon')
            if output.strip() == 'active':
                break
            time.sleep(2)
        self.assertEqual(output.strip(), 'active',
                         msg=self.target.run('systemctl status edgemon --no-pager')[1])

    @OETestDepends(['edgemon.EdgemonTest.test_service_active'])
    def test_status_line(self):
        # STATUS= from sd_notify shows up as the unit's status text
        status, output = self.target.run('systemctl show -p StatusText --value edgemon')
        self.assertEqual(status, 0, msg=output)
        self.assertRegex(output, r'cpu=\d+\.\d% mem=\d+MiB/\d+MiB')

    @OETestDepends(['edgemon.EdgemonTest.test_service_active'])
    def test_journal_output(self):
        status, output = self.target.run('journalctl -u edgemon -o cat --no-pager')
        self.assertEqual(status, 0, msg=output)
        self.assertIn('watchdog on', output)
        self.assertRegex(output, r'cpu=\d+\.\d%')

    @OETestDepends(['edgemon.EdgemonTest.test_service_active'])
    def test_runs_sandboxed(self):
        # DynamicUser=yes: the service must not run as root (real, effective, saved, fs uid)
        status, output = self.target.run(
            'grep "^Uid:" /proc/$(systemctl show -p MainPID --value edgemon)/status')
        self.assertEqual(status, 0, msg=output)
        uids = output.split()[1:]
        self.assertEqual(len(uids), 4, msg=output)
        self.assertNotIn('0', uids, msg=output)

    @OETestDepends(['edgemon.EdgemonTest.test_service_active'])
    @OEHasPackage(['systemd-analyze'])
    def test_security_exposure(self):
        status, output = self.target.run('systemd-analyze security edgemon.service --no-pager')
        m = re.search(r'Overall exposure level for edgemon\.service: (\d+\.\d+)', output)
        self.assertIsNotNone(m, msg=output)
        self.logger.info('edgemon exposure level: %s' % m.group(1))
        self.assertLess(float(m.group(1)), 3.0, msg=output)

    @OETestDepends(['edgemon.EdgemonTest.test_service_active'])
    def test_restart_on_crash(self):
        # Restart=on-failure: a SIGKILL must bring the service back
        status, before = self.target.run('systemctl show -p MainPID --value edgemon')
        self.target.run('systemctl kill -s KILL edgemon')
        after = before
        for _ in range(15):
            time.sleep(1)
            s, after = self.target.run('systemctl show -p MainPID --value edgemon')
            s2, state = self.target.run('systemctl is-active edgemon')
            if after.strip() not in ('0', before.strip()) and state.strip() == 'active':
                break
        self.assertNotEqual(after.strip(), before.strip(), msg='service was not restarted')
        self.assertEqual(state.strip(), 'active')

    @OETestDepends(['ssh.SSHTest.test_ssh'])
    @OEHasPackage(['edgemon-ptest', 'ptest-runner'])
    def test_ptest(self):
        status, output = self.target.run('ptest-runner edgemon', timeout=300)
        self.assertEqual(status, 0, msg=output)
        # A failing check prints "FAIL: <name>" at the start of a line. Do not
        # match anywhere: ptest-runner's own summary is "TOTAL: 1 FAIL: 0".
        self.assertNotRegex(output, r'(?m)^FAIL: ', msg=output)
        self.assertRegex(output, r'(?m)^TOTAL: \d+ FAIL: 0$', msg=output)
        self.assertRegex(output, r'(?m)^PASS: sample_normal$', msg=output)
        self.assertRegex(output, r'(?m)^PASS: sigterm_stops$', msg=output)
