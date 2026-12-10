#!/bin/sh
# SPDX-License-Identifier: MIT
#
# edgemon test suite: unit tests + integration tests of the binary.
# POSIX sh only, so it runs both on a build host and on a BusyBox target
# (Yocto ptest). Prints PASS:/FAIL:/SKIP: lines; exits 1 if anything failed.
#
#   EDGEMON=/path/to/edgemon ./run-tests.sh      (run from the tests/ directory)

cd "$(dirname "$0")" || exit 1
EDGEMON=${EDGEMON:-edgemon}
FAILED=0
TMP=$(mktemp -d) || exit 1
trap 'rm -rf "$TMP"' EXIT

pass() { echo "PASS: $1"; }
fail() { echo "FAIL: $1${2:+ ($2)}"; FAILED=1; }
skip() { echo "SKIP: $1${2:+ ($2)}"; }

# expect_exit NAME CODE CMD...   runs CMD, checks its exit status
expect_exit() {
    name=$1; want=$2; shift 2
    "$@" >"$TMP/out" 2>&1
    got=$?
    if [ "$got" -eq "$want" ]; then pass "$name"; else fail "$name" "exit $got, want $want"; fi
}

# expect_output NAME TEXT   checks that the last command's output contains TEXT
expect_output() {
    if grep -qF -- "$2" "$TMP/out"; then pass "$1"; else fail "$1" "missing '$2' in: $(cat "$TMP/out")"; fi
}

# --- unit tests ---------------------------------------------------------------
if ./test_procstat; then :; else FAILED=1; fi

# --- command line -------------------------------------------------------------
expect_exit   version 0 "$EDGEMON" -V
expect_output version_string "edgemon 1."
expect_exit   help 0 "$EDGEMON" -h
expect_output help_text "usage:"
expect_exit   bad_interval_zero 1 "$EDGEMON" -i 0
expect_exit   bad_interval_text 1 "$EDGEMON" -i abc
expect_exit   bad_interval_too_long 1 "$EDGEMON" -i 3601
expect_exit   bad_cpu_threshold 1 "$EDGEMON" -c 0
expect_exit   bad_mem_threshold 1 "$EDGEMON" -m 101
expect_exit   bad_count 1 "$EDGEMON" -n 0
expect_exit   unexpected_argument 1 "$EDGEMON" -1 extra
expect_exit   unknown_option 1 "$EDGEMON" -z

# --- sampling against fixtures -----------------------------------------------
expect_exit   sample_normal 0 "$EDGEMON" -1 -P fixtures/normal
expect_output sample_normal_memory "mem=256MiB/1024MiB (25.0%)"
expect_output sample_normal_load "load=0.15,0.10,0.05"
expect_output sample_normal_cpu "cpu=0.0%"
if grep -q WARNING "$TMP/out"; then fail sample_normal_no_warning; else pass sample_normal_no_warning; fi

expect_exit   sample_legacy_kernel 0 "$EDGEMON" -1 -P fixtures/legacy
expect_output sample_legacy_memory "(28.1%)"

expect_exit   sample_highmem 0 "$EDGEMON" -1 -P fixtures/highmem
expect_output sample_highmem_warning "WARNING:"
expect_output sample_highmem_tag "[mem high]"

expect_exit   custom_mem_threshold 0 "$EDGEMON" -1 -m 20 -P fixtures/normal
expect_output custom_mem_threshold_warning "[mem high]"

expect_exit   broken_proc_exit_2 2 "$EDGEMON" -1 -P fixtures/broken
expect_exit   missing_proc_exit_2 2 "$EDGEMON" -1 -P fixtures/does-not-exist

expect_exit   sample_count 0 "$EDGEMON" -n 2 -i 1 -P fixtures/normal
n=$(grep -c "cpu=" "$TMP/out")
if [ "$n" -eq 2 ]; then pass sample_count_lines; else fail sample_count_lines "got $n lines"; fi

expect_exit   live_proc 0 "$EDGEMON" -1
expect_output live_proc_sample "mem="

# --- journald log levels: stdout is the stream named by JOURNAL_STREAM ----------
if ids=$(stat -c '%d:%i' "$TMP/out" 2>/dev/null); then
    JOURNAL_STREAM=$ids "$EDGEMON" -1 -P fixtures/highmem >>"$TMP/out" 2>&1
    expect_output journal_info_prefix "<6>edgemon"
    expect_output journal_warning_prefix "<4>cpu="
else
    skip journal_prefix "stat -c not available"
fi

# --- SIGTERM ends a long sleep immediately with exit 0 ---------------------------
"$EDGEMON" -i 3600 -P fixtures/normal >"$TMP/out" 2>&1 &
pid=$!
sleep 1
kill -TERM "$pid"
i=0
while kill -0 "$pid" 2>/dev/null && [ $i -lt 20 ]; do sleep 0.1 2>/dev/null || sleep 1; i=$((i + 1)); done
if kill -0 "$pid" 2>/dev/null; then
    kill -KILL "$pid"; fail sigterm_stops "still running 2 s after SIGTERM"
else
    wait "$pid"; rc=$?
    if [ "$rc" -eq 0 ]; then pass sigterm_stops; else fail sigterm_stops "exit $rc"; fi
    expect_output sigterm_message "edgemon stopping"
fi

# --- systemd notification protocol (needs python3 to play the service manager) ----
if command -v python3 >/dev/null 2>&1; then
    python3 - "$EDGEMON" "$TMP" >"$TMP/notify" 2>&1 <<'PY'
import os, socket, subprocess, sys
edgemon, tmp = sys.argv[1], sys.argv[2]
path = os.path.join(tmp, "notify.sock")
s = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
s.bind(path)
s.settimeout(5)
env = dict(os.environ, NOTIFY_SOCKET=path, WATCHDOG_USEC="400000")
env.pop("WATCHDOG_PID", None)
p = subprocess.Popen([edgemon, "-n", "2", "-i", "1", "-P", "fixtures/normal"],
                     env=env, stdout=subprocess.DEVNULL)
msgs = []
try:
    while True:
        m = s.recv(4096).decode()
        msgs.append(m)
        if m == "STOPPING=1":
            break
except socket.timeout:
    pass
p.wait()
for m in msgs:
    print(m)
PY
    for want in "READY=1" "STATUS=cpu=" "WATCHDOG=1" "STOPPING=1"; do
        if grep -q "^$want" "$TMP/notify"; then pass "notify_$want"; else fail "notify_$want" "$(cat "$TMP/notify")"; fi
    done
    wd=$(grep -c "^WATCHDOG=1" "$TMP/notify")
    # 1 s interval, 400 ms watchdog -> pinged every 200 ms, so about 5 pings
    if [ "$wd" -ge 4 ]; then pass notify_watchdog_rate; else fail notify_watchdog_rate "$wd pings"; fi
else
    skip notify_protocol "python3 not installed"
fi

exit $FAILED
