"""Runs shard_test_1: starts the Python helpers, then POL, and stops the helpers once POL exits.

cmake/core_tests_start.cmake calls this as the test's one command:

    runshard.py <testsuite dir> <pol executable> [--email] [--timeout <secs>]

The helpers are testclient.py, deafclient.py and rawpeer.py, plus smtpd.py with --email. Each
serves the shard's test packages over its own port until it is stopped, and none of them
watches the shard itself. They start before POL, so they are listening by the time a test
package needs them.

POL gets stdin from the null device. Its console thread reads stdin, and an open pipe there
would keep that thread blocked in read() through shutdown, past the 30 second watchdog.

Each helper gets a stdin pipe that nothing is written to. It closes when this script dies,
however that happens, and the helper then exits.

Once POL exits, every helper still running is stopped. The exit code is POL's, or 1 when POL
exits with 0 but a helper had already exited with an error. testclient.py does that when a test
client crashed, even if every test passed.
"""

import argparse
import os
import signal
import subprocess
import sys


def log(message):
    try:
        sys.stderr.write(f"      runshard: {message}\n")
        sys.stderr.flush()
    except OSError:
        pass  # whoever read the output is gone, and the processes still have to be stopped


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
                                    stdin=subprocess.PIPE)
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

        for name, proc in helpers:
            if proc.poll() is None:
                stop(proc, name)
            elif proc.returncode:
                log(f"{name} exited with {proc.returncode}")
                code = code or 1
        return code
    finally:
        # An exception or an interrupt here must not leave POL or a helper running: the next
        # test would find their ports taken. Nor must a second signal cut this short; stop() is
        # bounded, so ignoring signals cannot hang it.
        signal.signal(signal.SIGTERM, signal.SIG_IGN)
        signal.signal(signal.SIGINT, signal.SIG_IGN)
        for name, proc in helpers + ([("pol", pol)] if pol else []):
            stop(proc, name)


if __name__ == "__main__":
    sys.exit(main())
