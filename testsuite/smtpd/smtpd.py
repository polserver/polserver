import asyncio
import ssl
import os
import sys
import subprocess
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
        return SMTP(self.handler, require_starttls=False, tls_context=context, authenticator=authenticator_func, auth_required=True)

testfilter = os.environ.get('POLCORE_TEST_FILTER', '')

if not testfilter or testfilter.lower().startswith('testemail'):
    with open("smtpd.log", "w", encoding="utf-8", buffering=1) as output_file:
        controller = ControllerStarttls(Debugging(stream = output_file), hostname='localhost', port=1025)
        controller.start()

        # Serves until testsuite/runshard.py stops it, once POL has exited.
        print("SMTP server running on smtp://localhost:1025", flush=True)

        try:
            asyncio.new_event_loop().run_forever()
        except KeyboardInterrupt:
            pass
        finally:
            controller.stop()
