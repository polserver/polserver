/** @file
 *
 * @par History
 * - 2005/01/24 Shinigami: added get-/setspyonclient2 to support packet 0xd9 (Spy on Client 2)
 * - 2005/04/03 Shinigami: added UOExpansionFlag for Samurai Empire
 * - 2005/08/29 Shinigami: character.spyonclient2 renamed to character.clientinfo
 *                         get-/setspyonclient2 renamed to get-/setclientinfo
 * - 2006/05/16 Shinigami: added UOExpansionFlag for Mondain's Legacy
 *                         added GENDER/RACE flag (e.g. used inside ClientCreateChar())
 * - 2007/07/09 Shinigami: added isUOKR [bool] - UO:KR client used?
 * - 2009/08/10 MuadDib:   Added CLIENT_VER_50000 for v5.0.0x clients.
 * - 2009/08/19 Turley:    Added u32 UOExpansionFlagClient
 * - 2009/09/06 Turley:    Added u8 ClientType + FlagEnum
 *                         Removed is*
 * - 2009/12/02 Turley:    added SA expansion - Tomi
 * - 2009/12/04 Turley:    Crypto cleanup - Tomi
 * - 2010/01/22 Turley:    Speedhack Prevention System
 * - 2016/11/29 Boberski:  added TOL expansion
 */


#ifndef __CLIENT_H
#define __CLIENT_H

#include <atomic>
#include <boost/asio/ip/network_v4.hpp>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <string>

#include "clib/network/sockets.h"
#include "clib/rawtypes.h"
#include "clib/spinlock.h"
#include "clib/wallclock.h"
#include "clib/weakptr.h"
#include "plib/uconst.h"
#include "plib/uoexpansion.h"
#include "pol/crypt/cryptkey.h"
#include "pol/network/pktdef.h"
#include "pol/network/pktin.h"
#include "pol/polclock.h"

namespace Pol
{
namespace Bscript
{
class BObjectImp;
class BStruct;
}  // namespace Bscript
namespace Core
{
class MessageTypeFilter;
struct XmitBuffer;
}  // namespace Core
namespace Accounts
{
class Account;
}
namespace Mobile
{
class Character;
}
namespace Crypt
{
class CCryptBase;
}
namespace Network
{
class ClientGameData;
class ClientInterface;

const u8 FLAG_GENDER = 0x01;
const u8 FLAG_RACE = 0x02;

struct VersionDetailStruct
{
  int major;
  int minor;
  int rev;
  int patch;
};

const struct VersionDetailStruct CLIENT_VER_4000 = { 4, 0, 0, 0 };
const struct VersionDetailStruct CLIENT_VER_4070 = { 4, 0, 7, 0 };
const struct VersionDetailStruct CLIENT_VER_5000 = { 5, 0, 0, 0 };
const struct VersionDetailStruct CLIENT_VER_5020 = { 5, 0, 2, 0 };
const struct VersionDetailStruct CLIENT_VER_6017 = { 6, 0, 1, 7 };
const struct VersionDetailStruct CLIENT_VER_60142 = { 6, 0, 14, 2 };
const struct VersionDetailStruct CLIENT_VER_7000 = { 7, 0, 0, 0 };
const struct VersionDetailStruct CLIENT_VER_7090 = { 7, 0, 9, 0 };
const struct VersionDetailStruct CLIENT_VER_70130 = { 7, 0, 13, 0 };
const struct VersionDetailStruct CLIENT_VER_70300 = { 7, 0, 30, 0 };
const struct VersionDetailStruct CLIENT_VER_70331 = { 7, 0, 33, 1 };
const struct VersionDetailStruct CLIENT_VER_704565 = { 7, 0, 45, 65 };

enum ClientTypeFlag
{
  CLIENTTYPE_4000 = 0x1,    // 4.0.0a   (new spellbookcontent packet 0xbf:0x1b)
  CLIENTTYPE_4070 = 0x2,    // 4.0.7a   (new damage packet 0x0b instead of 0xbf:0x22)
  CLIENTTYPE_5000 = 0x4,    // 5.0.0a   (compressed gumps)
  CLIENTTYPE_5020 = 0x8,    // 5.0.2a   (Buff/Debuff 0xdf)
  CLIENTTYPE_6017 = 0x10,   // 6.0.1.7  (Grid locs)
  CLIENTTYPE_60142 = 0x20,  // 6.0.14.2 (feature enable 0xb9 size change)
  CLIENTTYPE_UOKR = 0x40,
  CLIENTTYPE_7000 = 0x80,  // 7.0.0.0  (Gargoyle race)
  CLIENTTYPE_UOSA = 0x100,
  CLIENTTYPE_7090 = 0x200,    // 7.0.9.0 (High Sea Adventures)
  CLIENTTYPE_70130 = 0x400,   // 7.0.13.0 (New 0xA9 packet)
  CLIENTTYPE_70300 = 0x800,   // 7.0.30.0 (New Status entries for classic client)
  CLIENTTYPE_70331 = 0x1000,  // 7.0.33.1 new mobile incoming
  CLIENTTYPE_704565 = 0x2000  // 7.0.45.65 gold/platinum in the secure trade window
};

struct PacketThrottler
{
  unsigned char pktbuffer[PKTIN_02_SIZE];
};


class Client;

enum class PacketLog
{
  Error,
  Success,
  Unchanged
};

class ThreadedClient
{
public:
  virtual ~ThreadedClient() = default;
  bool isReallyConnected() const;
  bool isConnected() const;

  void forceDisconnect();
  void closeConnection();

  std::string ipaddrAsString() const;
  std::string ipaddrProxyAsString() const;

  // methods below should be protected?
  bool have_queued_data() const;

  struct PollTarget
  {
    SOCKET socket;
    bool queued_data;
  };
  // What to wait for on this client, or nullopt if it is disconnected. For a thread other than the
  // client's own: another one can close the socket at any time.
  std::optional<PollTarget> poll_target() const;
  void send_queued_data();

  void recv_remaining( int total_expected );
  void recv_remaining_nocrypt( int total_expected );

  bool has_delayed_packets() const;
  void process_delayed_packets();

  PacketLog start_log( std::string filename );
  PacketLog stop_log();

protected:
  ThreadedClient( Crypt::TCryptInfo& encryption, Client& myClient, sockaddr& ipaddr,
                  std::vector<boost::asio::ip::network_v4>& allowed_proxies );

  size_t estimatedSize() const;

public:
  // this reference is only needed because we have diagnostic messages that need the client
  // "instance" number
  Client& myClient;
  size_t thread_pid;
  SOCKET csocket;  // socket to client ACK  - requires header inclusion.

  bool preDisconnect;
  std::atomic<bool> disconnect;  // if 1, disconnect this client

  Crypt::CCryptBase* cryptengine;
  bool encrypt_server_stream;  // encrypt the server stream (data sent to client)?

  std::vector<boost::asio::ip::network_v4> allowed_proxies;

  // Will be set by clientthread
  std::atomic<Core::polclock_t> last_activity_at;
  std::atomic<Core::polclock_t> last_packet_at;

  mutable std::mutex _socketMutex;

  enum e_recv_states
  {
    RECV_STATE_CRYPTSEED_WAIT,
    RECV_STATE_MSGTYPE_WAIT,
    RECV_STATE_MSGLEN_WAIT,
    RECV_STATE_MSGDATA_WAIT,
    RECV_STATE_CLIENTVERSION_WAIT,
    RECV_STATE_PROXYPROTOCOLHEADER_WAIT,
    RECV_STATE_PROXYPROTOCOLPAYLOAD_WAIT
  } recv_state;

  unsigned char bufcheck1_AA;
  unsigned char buffer[MAXBUFFER];
  unsigned char bufcheck2_55;
  unsigned int bytes_received;  // how many bytes have been received into the buffer.
  unsigned int message_length;  // how many bytes are expected for this message

  unsigned char last_msgtype;

  // Changed under the PolLock, by another client's thread on a takeover. Atomic so the client's own
  // thread can test it without the lock; the filters themselves never change after startup.
  std::atomic<const Core::MessageTypeFilter*> msgtype_filter;

  // CNXBUG -- progress marker for the stuck-thread watchdog, which reads it from another
  // thread; advisory, so the SESSION/CLIENT_CHECKPOINT macros store relaxed.
  std::atomic<int> checkpoint;

  mutable Clib::SpinLock _fpLog_lock;
  std::string fpLog;

  sockaddr ipaddr;
  sockaddr ipaddr_proxy;

  bool disable_inactivity_timeout;

protected:
  Core::XmitBuffer* first_xmit_buffer;
  Core::XmitBuffer* last_xmit_buffer;
  int n_queued;
  int queued_bytes_counter;  // only used for monitoring

  // we may want to track how many bytes total are outstanding,
  // and boot clients that are too far behind.
  void queue_data( const void* data, unsigned short datalen );
  void transmit_encrypted( const void* data, int len );
  void xmit( const void* data, unsigned short datalen );

private:
  struct
  {
    unsigned int bytes_transmitted;
    unsigned int bytes_received;
  } counters;
};


class Client : private ThreadedClient
{
public:
  Client( ClientInterface& aInterface, Crypt::TCryptInfo& encryption, sockaddr& ipaddr,
          std::vector<boost::asio::ip::network_v4>& allowed_proxies );
  Client( const Client& ) = delete;
  Client& operator=( const Client& ) = delete;
  ~Client() override;
  size_t estimatedSize() const;

  // later these will return a member "session" instead of casting
  ThreadedClient* session() { return static_cast<ThreadedClient*>( this ); }
  const ThreadedClient* session() const { return static_cast<const ThreadedClient*>( this ); }

  // these remaining four members are ok to be public for now and will be wrapped later
  using ThreadedClient::csocket;
  using ThreadedClient::ipaddr;
  using ThreadedClient::ipaddr_proxy;
  using ThreadedClient::msgtype_filter;

  // wrappers for ThreadedClient members
  PacketLog start_log();
  PacketLog stop_log();

  void start_encrypted_server_stream() { session()->encrypt_server_stream = true; }
  void init_crypto( void* nseed, int type );

  std::string ipaddrAsString() const { return session()->ipaddrAsString(); }

  bool isConnected() const { return session()->isConnected(); }
  bool isReallyConnected() const { return session()->isReallyConnected(); }
  void forceDisconnect() { session()->forceDisconnect(); }

  Core::polclock_t last_activity_at() { return session()->last_activity_at; }
  Core::polclock_t last_packet_at() { return session()->last_packet_at; }

  bool disable_inactivity_timeout() { return session()->disable_inactivity_timeout; }
  void disable_inactivity_timeout( bool disable )
  {
    session()->disable_inactivity_timeout = disable;
  }

  Bscript::BObjectImp* set_script_member_id( const int id, int value );
  Bscript::BObjectImp* get_script_member_id( const int id );

protected:
  void PreDelete();

public:
  bool isActive() const;
  void Disconnect();

  // Answers every open gump with 0 and detaches it from its script. Needs chr: it is the source of
  // the gump event, and a script that ends finds its gumps only through chr->client.
  void close_gumps();

  void unregister();  // removes updater for vitals and takes client away from clientlist

  void transmit( const void* data, int len );  // always obtains PolLock when calling a SendFunction

  int on_close();     // Called after the connection is closed (returns how long until on_logoff)
  int test_logoff();  // Calls logofftest.ecl to determine how many seconds for the logoff timer
  void on_logoff();   // Called when chr can finally logoff

  void warn_idle();
  bool should_check_idle();

  void handle_msg( unsigned char* pktbuffer, int pktlen );

  void send_KR_encryption_response();

  void setversion( const std::string& ver );
  const std::string& getversion() const;
  VersionDetailStruct getversiondetail() const;
  void setversiondetail( VersionDetailStruct& detail );
  static void itemizeclientversion( const std::string& ver, VersionDetailStruct& detail );
  bool compareVersion( const std::string& ver );
  bool compareVersion( const VersionDetailStruct& ver2 );
  void setClientType( ClientTypeFlag type );
  bool IsUOKRClient();
  bool acctSupports( Plib::ExpansionVersion v ) const;

  // Tells whether we should use a different packet handler for this client version
  bool might_use_v2_handler() const;

  void setclientinfo( const Core::PKTIN_D9& info ) { clientinfo_ = info; }
  Bscript::BStruct* getclientinfo() const;

  Accounts::Account* acct;
  Mobile::Character* chr;
  ClientInterface& Interface;

  bool ready;  // all initialization stuff has been sent, ready for general use.


  //
  unsigned short listen_port;
  bool aosresist;  // UOClient.Cfg Entry

  std::string status() const;

  void send_pause();
  void send_restart();

  void pause();
  void restart();
  std::atomic<int> pause_count;

  bool SpeedHackPrevention( bool add = true );
  Bscript::BObjectImp* make_ref();
  weak_ptr<Client> getWeakPtr() const;

  void set_update_range_by_script( u8 range );
  void set_update_range_by_client( u8 range );
  u8 update_range() const;

public:
  ClientGameData* gd;
  unsigned int instance_;
  static unsigned int instance_counter_;

  u32 UOExpansionFlagClient;
  u16 ClientType;
  std::queue<PacketThrottler> movementqueue;
  Clib::wallclock_t next_movement;
  u8 movementsequence;

private:
  void set_update_range( u8 range );

  std::string version_;
  Core::PKTIN_D9 clientinfo_;
  bool paused_;
  VersionDetailStruct versiondetail_;
  weak_ptr_owner<Client> weakptr;
  mutable std::mutex version_lock_;
};

inline bool ThreadedClient::have_queued_data() const
{
  return ( first_xmit_buffer != nullptr );
}


// Disconnects client. Might lose packets that were not sent by packetqueue.
inline void ThreadedClient::forceDisconnect()
{
  this->disconnect = true;
  closeConnection();
}

// Checks whether the client is disconnected, and not only marked for disconnection
inline bool ThreadedClient::isReallyConnected() const
{
  std::lock_guard<std::mutex> lock( _socketMutex );
  return !this->disconnect && this->csocket != INVALID_SOCKET;
}

inline std::optional<ThreadedClient::PollTarget> ThreadedClient::poll_target() const
{
  std::lock_guard<std::mutex> lock( _socketMutex );
  if ( this->disconnect || this->csocket == INVALID_SOCKET )
    return std::nullopt;
  return PollTarget{ this->csocket, have_queued_data() };
}

// Checks for both planned and executed disconnections
inline bool ThreadedClient::isConnected() const
{
  return !this->preDisconnect && this->isReallyConnected();
}
inline bool ThreadedClient::has_delayed_packets() const
{
  return !myClient.movementqueue.empty();
}

inline bool Client::isActive() const
{
  return this->ready && this->isConnected();
}

inline bool Client::might_use_v2_handler() const
{
  return ( this->ClientType & Network::CLIENTTYPE_6017 ) != 0;
}
}  // namespace Network
}  // namespace Pol
#endif
