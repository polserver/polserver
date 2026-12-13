"""Runs shard_test_1: starts the Python helpers, then POL, and stops the helpers once POL exits.

cmake/core_tests_start.cmake calls this as the test's one command:

    runshard.py <testsuite dir> <pol executable> [--email] [--timeout <secs>]

The helpers are testclient.py, deafclient.py and rawpeer.py, plus smtpd.py with --email. Each
serves the shard's test packages over its own port and learns that the shard is up by probing
it. They start before POL, so they are listening by the time a test package needs them.

POL gets stdin from the null device. Its console thread reads stdin, and an open pipe there
would keep that thread blocked in read() through shutdown, past the 30 second watchdog.

Once POL exits, each helper normally sees the shard gone and exits within a second or two.
Whatever is still running after GRACE_SECS is stopped. That also covers a POL that exits
before it listens on any port, when the helpers would otherwise wait for a shard that never
comes.

The exit code is POL's. A helper's exit code is reported but does not change it.
"""

import argparse
import os
import signal
import subprocess
import sys
import time

# How long the helpers get to exit on their own once POL has gone.
GRACE_SECS = 5


def log(message):
    sys.stderr.write(f"      runshard: {message}\n")
    sys.stderr.flush()


def stop(proc, name):
    if proc.poll() is not None:
        return
    log(f"stopping {name} (pid {proc.pid})")
    proc.terminate()
    try:
        proc.wait(timeout=5)
    except subprocess.TimeoutExpired:
        proc.kill()
        proc.wait()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("testdir")
    parser.add_argument("pol")
    parser.add_argument("--email", action="store_true")
    # Below the execute_process TIMEOUT, so the processes started here are stopped by this
    # script rather than left behind when cmake kills it.
    parser.add_argument("--timeout", type=float, default=0)
    args = parser.parse_args()

    # The default SIGTERM action ends this script without running the finally below.
    signal.signal(signal.SIGTERM, lambda signum, frame: sys.exit(1))

    scripts = ["testclient/pyuo/testclient.py"]
    if args.email:
        scripts.append("smtpd/smtpd.py")
    scripts += ["deafclient/deafclient.py", "rawpeer/rawpeer.py"]

    helpers = []
    pol = None
    try:
        for script in scripts:
            proc = subprocess.Popen([sys.executable, os.path.join(args.testdir, script)],
                                    stdin=subprocess.DEVNULL)
            helpers.append((os.path.basename(script), proc))
        pol = subprocess.Popen([args.pol], stdin=subprocess.DEVNULL)

        try:
            code = pol.wait(timeout=args.timeout or None)
            if code:
                # Negative on Linux when a signal ended POL. The exit code passed on to cmake
                # is truncated to 8 bits there and no longer shows it.
                log(f"POL exited with {code}")
        except subprocess.TimeoutExpired:
            log(f"POL still running after {args.timeout:.0f}s, stopping everything")
            stop(pol, "pol")
            code = 1

        deadline = time.monotonic() + GRACE_SECS
        for name, proc in helpers:
            try:
                proc.wait(timeout=max(0.0, deadline - time.monotonic()))
            except subprocess.TimeoutExpired:
                stop(proc, name)
                continue
            if proc.returncode:
                log(f"{name} exited with {proc.returncode}")
        return code
    finally:
        # An exception or an interrupt here must not leave POL or a helper running: the next
        # test would find their ports taken.
        for name, proc in helpers + ([("pol", pol)] if pol else []):
            stop(proc, name)


if __name__ == "__main__":
    sys.exit(main())
