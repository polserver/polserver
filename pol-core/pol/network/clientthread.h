#ifndef CLIENTTHREAD_H
#define CLIENTTHREAD_H

namespace Pol::Network
{
class Client;
class ThreadedClient;
}  // namespace Pol::Network

namespace Pol::Core
{
// What a wait on a client's socket reported. Whoever does the waiting fills
// this in: a client with its own thread polls its own socket, while login
// clients are all waited on together by the listener that owns them.
struct SocketReadiness
{
  bool incoming = false;
  bool writable = false;
  bool error = false;
  // Polled, but the socket had nothing to say. Runs the idle check, which takes
  // the PolLock. The listener leaves it unset: the idle count does not survive
  // between its passes, so the check could never warn or disconnect.
  bool timed_out = false;
};

// Runs a connected client's socket until it disconnects. Returns false, having
// cleaned the client up, once it is done.
bool client_io_thread( Network::Client* client );

// Runs one pass for a client still on the login server, using readiness the
// caller has already collected. Returns false, having cleaned the client up,
// if it is disconnected, also if another thread did that before the call. Do
// not use the client after that, it may already be deleted.
bool client_io_login_step( Network::Client* client, SocketReadiness ready );

// Runs logoff.ecl for every character still waiting out its logoff delay. For shutdown, when
// the scheduler has stopped and their logoff tasks will never run.
void logoff_pending_clients();

bool process_data( Network::ThreadedClient* client );
bool check_inactivity( Network::ThreadedClient* session );

void handle_unknown_packet( Network::ThreadedClient* session );
void handle_undefined_packet( Network::ThreadedClient* session );
void handle_humongous_packet( Network::ThreadedClient* session, unsigned int reported_size );
}  // namespace Pol::Core

#endif  // CLIENTTHREAD_H
