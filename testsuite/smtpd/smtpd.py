import asyncio
import ssl
import os
import sys
import subprocess
import threading
from aiosmtpd.controller import Controller
from aiosmtpd.handlers import AsyncMessage
from aiosmtpd.smtp import AuthResult, LoginPassword, SMTP
from aiosmtpd.handlers import Debugging

def authenticator_func(server, session, envelope, mechanism, auth_data):
    return AuthResult(success=True)

# Load SSL context
context = ssl.create_default_context(ssl.Purpose.CLIENT_AUTH)
context.load_cert_chain('cert.pem', 'key.pem')

class ControllerStarttls(Controller):
    def factory(self):
        # Without a hostname SMTP calls socket.getfqdn(). On macOS that can take longer than the
        # 5 seconds controller.start() waits for the first session.
        return SMTP(self.handler, hostname='localhost', require_starttls=False, tls_context=context, authenticator=authenticator_func, auth_required=True)

def exit_with_launcher():
    """Ends this process once runshard.py is gone, which closes the pipe on stdin.

    os.read() rather than sys.stdin: a thread blocked in sys.stdin holds its lock, and Python
    aborts when it cannot take that lock at exit.
    """
    while os.read(0, 1024):
        pass
    os._exit(0)

testfilter = os.environ.get('POLCORE_TEST_FILTER', '')

if not testfilter or testfilter.lower().startswith('testemail'):
    with open("smtpd.log", "w", encoding="utf-8", buffering=1) as output_file:
        controller = ControllerStarttls(Debugging(stream = output_file), hostname='localhost', port=1025)
        controller.start()
        threading.Thread(target=exit_with_launcher, daemon=True).start()

        # Serves until testsuite/runshard.py stops it, once POL has exited.
        print("SMTP server running on smtp://localhost:1025", flush=True)

        try:
            asyncio.new_event_loop().run_forever()
        except KeyboardInterrupt:
            pass
        finally:
            controller.stop()
