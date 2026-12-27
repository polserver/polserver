#ifndef GLOBALS_NETWORK_H
#define GLOBALS_NETWORK_H

#include <pol_global_config.h>

#include <array>
#include <memory>
#include <unordered_map>
#include <vector>

#include "pol/network/bannedips.h"
#include "pol/network/iostats.h"
#include "pol/network/ipmatch.h"
#include "pol/network/msghandl.h"
#include "pol/network/sockio.h"
#include "pol/polstats.h"
#include "pol/uoclient.h"

namespace Pol
{
namespace Network
{
namespace DAP
{
class DebugServer;
}
class AuxService;
class Client;
class ClientTransmit;
class PacketHookData;
class PacketsSingleton;
class UOClientInterface;
}  // namespace Network
namespace threadhelp
{
class DynTaskThreadPool;
}
namespace Core
{
class MessageTypeFilter;
class OneShotTask;
class SQLService;
class ServerDescription;

using Clients = std::vector<Network::Client*>;
using Servers = std::vector<ServerDescription*>;

class NetworkManager
{
public:
  NetworkManager();
  ~NetworkManager();
  NetworkManager( const NetworkManager& ) = delete;
  NetworkManager& operator=( const NetworkManager& ) = delete;

  void initialize();
  void deinialize();
  void kill_disconnected_clients();

  size_t getNumberOfLoginClients() const;
  struct Memory;

  Memory estimateSize() const;

  Clients clients;
  Servers servers;
  // Disconnected clients whose character stays in the world until its logoff delay is over,
  // each with the task that logs it off. The task keeps its entry's value up to date.
  std::unordered_map<Network::Client*, OneShotTask*> pending_logoffs;

  PolStats polstats;

  std::unique_ptr<SQLService> sql_service;
  std::unique_ptr<Network::UOClientInterface> uo_client_interface;

  std::vector<Network::AuxService*> auxservices;

  UoClientGeneral uoclient_general;
  UoClientProtocol uoclient_protocol;
  std::vector<UoClientListener> uoclient_listeners;

  Network::IOStats iostats;
  Network::IOStats queuedmode_iostats;
  std::unique_ptr<MessageTypeFilter> login_filter;
  std::unique_ptr<MessageTypeFilter> game_filter;
  std::unique_ptr<MessageTypeFilter> disconnected_filter;

  // stores information about each packet and its script & default handler
  std::vector<std::unique_ptr<Network::PacketHookData>> packet_hook_data;
  std::vector<std::unique_ptr<Network::PacketHookData>> packet_hook_data_v2;
  // handler[] is used for storing the core MSG_HANDLER calls.
  std::array<Network::MSG_HANDLER, 256> handler;
  /*
  handler_v2[] is used for storing the core MSG_HANDLER calls for packets that
  were changed in client 6.0.1.7 (or any newer version where a second handler is
  required due to changed incoming packet structure).
  */
  std::array<Network::MSG_HANDLER, 256> handler_v2;

  std::array<Network::ExtMsgHandler, 256> ext_handler_table;

  char ipaddr_str[64];
  char lanaddr_str[64];
  char hostname[64];

  std::unique_ptr<Network::PacketsSingleton> packetsSingleton;

  std::unique_ptr<Network::ClientTransmit> clientTransmit;

  std::unique_ptr<threadhelp::DynTaskThreadPool> auxthreadpool;

  std::vector<Network::IpMatch> banned_ips;

  struct Memory
  {
    size_t client_size;
    size_t client_count;
    size_t misc;
  };

private:
  std::unique_ptr<Network::DAP::DebugServer> _dap_debug_server;
};

extern NetworkManager networkManager;
}  // namespace Core
}  // namespace Pol
#endif
