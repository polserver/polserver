/** @file
 *
 * @par History
 * - 2005/02/23 Shinigami: ServSpecOpt DecayItems to enable/disable item decay
 * - 2005/04/03 Shinigami: send_feature_enable() call moved from start_client_char()
 *                         to send_start() to send before char selection
 * - 2005/04/04 Shinigami: added can_delete_character( chr, delete_by )
 * - 2005/06/15 Shinigami: ServSpecOpt UseWinLFH to enable/disable Windows XP/2003 low-fragmentation
 * Heap
 *                         added Check_for_WinXP_or_Win2003() and low_fragmentation_Heap()
 * - 2005/06/20 Shinigami: added llog (needs defined MEMORYLEAK)
 * - 2005/07/01 Shinigami: removed Check_for_WinXP_or_Win2003() and transformed call of
 *                         Use_low_fragmentation_Heap() into Run-Time Dynamic Linking
 * - 2005/10/13 Shinigami: added Check_libc_version() and printing a Warning if libc is to old
 * - 2005/11/25 Shinigami: PKTBI_BF::TYPE_SESPAM will not block Inactivity-Check
 * - 2005/11/28 MuadDib:   Created check_inactivity() bool function to handle checking packets
 *                         for ones to be considered "ignored" for inactivity. Returns true if
 *                         the packet was one to be ignored.
 * - 2005/11/28 MuadDib:   Implemented check_inactivity() function in appropriate place.
 * - 2006/03/01 MuadDib:   Added connect = true to start_client_char so char creation can use.
 * - 2006/03/03 MuadDib:   Moved all instances of connected = true to start_client_char.
 * - 2006/06/03 Shinigami: added little bit more logging @ pthread_create
 * - 2006/06/05 Shinigami: added little bit more logging @ Client disconnects by Core
 * - 2006/07/05 Shinigami: moved MakeDirectory("log") a little bit up
 * - 2006/10/07 Shinigami: FreeBSD fix - changed some __linux__ to __unix__
 * - 2007/03/08 Shinigami: added pthread_exit and _endhreadex to close threads
 * - 2007/05/06 Shinigami: smaller bugfix in Check_libc_version()
 * - 2007/06/17 Shinigami: Pergon-Linux-Release generates file "pol.pid"
 * - 2007/07/08 Shinigami: added UO:KR login process
 * - 2008/07/08 Turley:    removed Checkpoint "initializing random number generator"
 * - 2008/12/17 MuadDub:   Added check when loading Realms for no realms existing.
 * - 2009/01/19 Nando:     added unload_aux_services() and unload_packages() to the shutdown cleanup
 * - 2009/1/24  MuadDib:   Added read_bannedips_config() and checkpoint for it after loading of
 * pol.cfg
 * - 2009/07/23 MuadDib:   Updates for MSGOUT naming.
 * - 2009/07/31 MuadDib:   xmain_inner(): Force Client Disconnect to initiate cleanup of clients and
 * chars, after shutdown,
 *                         before other cleanups.
 * - 2009/08/01 MuadDib:   Removed send_tech_stuff(), send_betaclient_BF(), just_ignore_message(),
 * and ignore_69() due to not used or obsolete.
 * - 2009/08/03 MuadDib:   Renaming of MSG_HANDLER_6017 and related, to MSG_HANDLER_V2 for better
 * description
 *                         Renamed secondary handler class to *_V2 for naming convention
 * - 2009/08/14 Turley:    fixed definition of PKTIN_5D
 * - 2009/08/19 Turley:    PKTIN_5D clientflag saved in client->UOExpansionFlagClient
 * - 2009/09/03 MuadDib:   Relocation of account related cpp/h
 *                         Changes for multi related source file relocation
 * - 2009/09/15 MuadDib:   Multi registration/unregistration support added.
 * - 2009/09/06 Turley:    Changed Version checks to bitfield client->ClientType
 * - 2009/09/22 MuadDib:   Fix for lightlevel resets in client during login.
 * - 2009/11/19 Turley:    ssopt.core_sends_season & .core_handled_tags - Tomi
 * - 2009/12/04 Turley:    Crypto cleanup - Tomi
 * - 2010/01/22 Turley:    Speedhack Prevention System
 * - 2010/03/28 Shinigami: Transmit Pointer as Pointer and not Int as Pointer within
 * decay_thread_shadow
 * - 2011/11/12 Tomi:    Added extobj.cfg
 */

#include "pol/pol.h"

#include <errno.h>

#include <pol_global_config.h>

#include "bscript/blong.h"
#include "bscript/escriptv.h"
#include "clib/Debugging/ExceptionParser.h"
#include "clib/Program/ProgramConfig.h"
#include "clib/clib.h"
#include "clib/clib_endian.h"
#include "clib/esignal.h"
#include "clib/fileutil.h"
#include "clib/kbhit.h"
#include "clib/logfacility.h"
#include "clib/network/sockets.h"
#include "clib/passert.h"
#include "clib/rawtypes.h"
#include "clib/refptr.h"
#include "clib/scriptstatus.h"
#include "clib/stlutil.h"
#include "clib/streamsaver.h"
#include "clib/threadhelp.h"
#include "clib/timer.h"
#include "clib/tracebuf.h"
#include "plib/pkg.h"
#include "plib/systemstate.h"

#include "pol/accounts/account.h"
#include "pol/base/position.h"
#include "pol/checkpnt.h"
#include "pol/console.h"
#include "pol/core.h"
#include "pol/decay.h"
#include "pol/extobj.h"
#include "pol/fnsearch.h"
#include "pol/gameclck.h"
#include "pol/globals/network.h"
#include "pol/globals/object_storage.h"
#include "pol/globals/settings.h"
#include "pol/globals/state.h"
#include "pol/globals/uvars.h"
#include "pol/item/armor.h"
#include "pol/item/equipmnt.h"
#include "pol/item/itemdesc.h"
#include "pol/loadunld.h"
#include "pol/menu.h"
#include "pol/mobile/charactr.h"
#include "pol/multi/house.h"
#include "pol/multi/multi.h"
#include "pol/network/cgdata.h"
#include "pol/network/client.h"
#include "pol/network/clientthread.h"
#include "pol/network/clienttransmit.h"
#include "pol/network/cliface.h"
#include "pol/network/packethelper.h"
#include "pol/network/packethooks.h"
#include "pol/network/packets.h"
#include "pol/network/pktboth.h"
#include "pol/network/pktdef.h"
#include "pol/network/pktin.h"
#include "pol/network/sockio.h"
#include "pol/party.h"
#include "pol/polclock.h"
#include "pol/poldbg.h"
#include "pol/polsem.h"
#include "pol/polsig.h"
#include "pol/polwww.h"
#include "pol/profile.h"
#include "pol/realms/WorldChangeReasons.h"
#include "pol/realms/realm.h"
#include "pol/regions/guardrgn.h"
#include "pol/regions/miscrgn.h"
#include "pol/regions/musicrgn.h"
#include "pol/savedata.h"
#include "pol/scrdef.h"
#include "pol/scrsched.h"
#include "pol/sqlscrobj.h"
#include "pol/ssopt.h"
#include "pol/testing/poltest.h"
#include "pol/threadwatch.h"
#include "pol/ufunc.h"
#include "pol/uimport.h"
#include "pol/uoclient.h"
#include "pol/uoscrobj.h"
#include "pol/uworld.h"


#ifndef NDEBUG
#include "pol/containr.h"
#include "pol/mobile/npc.h"
#endif

#ifdef _WIN32
#include <process.h>

#include "clib/mdump.h"
#else
#include <unistd.h>
#endif


#include <cstdio>
#include <cstring>
#include <exception>
#include <fmt/ranges.h>
#include <fmt/std.h>
#include <fstream>
#include <iosfwd>
#include <iterator>
#include <string>

namespace Pol
{
namespace Bscript
{
void display_executor_instances();
void display_bobjectimp_instances();
}  // namespace Bscript
namespace Items
{
void load_intrinsic_weapons();
void allocate_intrinsic_weapon_serials();
}  // namespace Items
namespace Network
{
void load_aux_services();
void start_aux_services();
void read_bannedips_config( bool initial_load );
}  // namespace Network
namespace Core
{
void cancel_all_trades();
void load_system_hooks();
bool load_realms();
void InitializeSystemTrayHandling();
void ShutdownSystemTrayHandling();
void start_uo_client_listeners();
void start_tasks();


using namespace threadhelp;

void send_startup( Network::Client* client )
{
  Mobile::Character* chr = client->chr;
  Network::PktHelper::PacketOut<Network::PktOut_1B> msg;
  msg->Write<u32>( chr->serial_ext );
  msg->offset += 4;  // u8 unk5, unk6, unk7, unk8
  msg->WriteFlipped<u16>( chr->graphic );
  msg->WriteFlipped<u16>( chr->x() );
  msg->WriteFlipped<u16>( chr->y() );
  msg->offset++;  // u8 unk_15
  msg->Write<s8>( chr->z() );
  msg->Write<u8>( chr->facing );
  msg->offset += 3;  // u8 unk18,unk19,unk20
  msg->Write<u8>( 0x7Fu );
  msg->offset++;     // u8 unk22
  msg->offset += 4;  // u16 map_startx, map_starty
  msg->WriteFlipped<u16>( client->chr->stored_realm()->width() );
  msg->WriteFlipped<u16>( client->chr->stored_realm()->height() );
  msg->offset += 6;  // u8 unk31, unk32, unk33, unk34, unk35, unk36
  msg.Send( client );
}

void send_inrange_items( Network::Client* client )
{
  WorldIterator<ItemFilter>::InMaxVisualRange( client->chr,
                                               [&]( Items::Item* item )
                                               {
                                                 if ( client->chr->in_visual_range( item ) )
                                                   send_item( client, item );
                                               } );
}

void send_inrange_multis( Network::Client* client )
{
  WorldIterator<MultiFilter>::InMaxVisualRange( client->chr,
                                                [&]( Multi::UMulti* multi )
                                                {
                                                  if ( client->chr->in_visual_range( multi ) )
                                                    send_multi( client, multi );
                                                } );
}

void textcmd_startlog( Network::Client* client );
void textcmd_stoplog( Network::Client* client );
void start_client_char( Network::Client* client )
{
  client->ready = true;
  client->chr->connected( true );

  // even if this stuff just gets queued, we still want the client to start
  // getting data now.
  client->pause();

  Multi::UMulti* supporting_multi;
  Items::Item* walkon;
  short newz;
  if ( client->chr->stored_realm()->walkheight( client->chr, client->chr->pos2d(), client->chr->z(),
                                                &newz, &supporting_multi, &walkon ) )
  {
    client->chr->setposition( Pos4d( client->chr->pos() ).z( static_cast<s8>( newz ) ) );
    if ( supporting_multi != nullptr )
    {
      supporting_multi->register_object( client->chr );
      if ( client->chr->registered_multi == 0 )
      {
        client->chr->registered_multi = supporting_multi->serial;
        supporting_multi->walk_on( client->chr );
      }
    }
    else
    {
      if ( client->chr->registered_multi > 0 )
      {
        Multi::UMulti* multi = system_find_multi( client->chr->registered_multi );
        if ( multi != nullptr )
        {
          multi->unregister_object( client->chr );
        }
        client->chr->registered_multi = 0;
      }
    }
    client->chr->position_changed();
  }

  send_startup( client );

  send_realm_change( client, client->chr->stored_realm() );
  send_map_difs( client );

  if ( settingsManager.ssopt.core_sends_season )
    send_season_info( client );

  client->chr->lastpos = Pos4d( 0, 0, 0, nullptr );

  client->gd->music_region =
      gamestate.musicdef->getregion( Pos4d( 0, 0, 0, client->chr->stored_realm() ) );
  client->gd->justice_region =
      gamestate.justicedef->getregion( Pos4d( 0, 0, 0, client->chr->stored_realm() ) );
  client->gd->weather_region =
      gamestate.weatherdef->getregion( Pos4d( 0, 0, 0, client->chr->stored_realm() ) );

  send_goxyz( client, client->chr );
  client->chr->check_region_changes();

  client->chr->send_warmode();
  login_complete( client );
  client->chr->tellmove();

  if ( settingsManager.ssopt.core_sends_season )
    send_season_info( client );

  send_objects_newly_inrange( client );

  client->chr->send_highlight();
  send_owncreate( client, client->chr );

  send_goxyz( client, client->chr );

  // Both send_goxyz and the season packet stop the client's weather.
  client->chr->check_weather_region_change( true );

  client->restart();

  client->chr->clear_gotten_item();
  on_loggon_party( client->chr );
  client->chr->send_buffs();


  //  Moved login_complete higher to prevent weather regions from messing up client
  //  spell icon packets(made it look like it was raining spell icons from spellbook if logged
  //  into a weather region with rain.
  //  login_complete(client);
}


void call_chr_scripts( Mobile::Character* chr, const std::string& root_script_ecl,
                       const std::string& pkg_script_ecl, bool offline = false )
{
  ScriptDef sd;
  sd.quickconfig( root_script_ecl );

  if ( sd.exists() )
  {
    call_script( sd, offline ? new Module::EOfflineCharacterRefObjImp( chr )
                             : new Module::ECharacterRefObjImp( chr ) );
  }

  for ( auto pkg : Plib::systemstate.packages )
  {
    sd.quickconfig( pkg, pkg_script_ecl );
    if ( sd.exists() )
    {
      call_script( sd, offline ? new Module::EOfflineCharacterRefObjImp( chr )
                               : new Module::ECharacterRefObjImp( chr ) );
    }
  }
}

void run_logon_script( Mobile::Character* chr )
{
  call_chr_scripts( chr, "scripts/misc/logon.ecl", "logon.ecl" );
}
void run_reconnect_script( Mobile::Character* chr )
{
  call_chr_scripts( chr, "scripts/misc/reconnect.ecl", "reconnect.ecl" );
}
bool can_delete_character( Mobile::Character* chr, int delete_by )
{
  ScriptDef sd;
  sd.quickconfig( "scripts/misc/candelete.ecl" );

  if ( sd.exists() )
  {
    return call_script( sd, new Module::EOfflineCharacterRefObjImp( chr ),
                        new Bscript::BLong( delete_by ) );
  }

  return true;
}
void call_ondelete_scripts( Mobile::Character* chr )
{
  call_chr_scripts( chr, "scripts/misc/ondelete.ecl", "ondelete.ecl", true );
}

void cancel_trade( Mobile::Character* chr1 );

// FIXME: Consider moving most of this into a function, so character
// creation can use the same code.
void char_select( Network::Client* client, PKTIN_5D* msg )
{
  bool reconnecting = false;
  int charidx = cfBEu32( msg->charidx );
  if ( ( charidx >= Plib::systemstate.config.character_slots ) || ( client->acct == nullptr ) ||
       ( client->acct->get_character( charidx ) == nullptr ) )
  {
    send_login_error( client, LOGIN_ERROR_MISC );
    client->Disconnect();
    return;
  }

  Mobile::Character* chosen_char = client->acct->get_character( charidx );

  POLLOGLN( "Account {} selecting character {}", client->acct->name(), chosen_char->name() );

  if ( Plib::systemstate.config.min_cmdlevel_to_login > chosen_char->cmdlevel() )
  {
    POLLOGLN(
        "Account {} with character {} doesn't fit MinCmdlevelToLogin from pol.cfg. Client "
        "disconnected by Core.",
        client->acct->name(), chosen_char->name() );

    send_login_error( client, LOGIN_ERROR_MISC );
    client->Disconnect();
    return;
  }

  // Dave moved this from login.cpp so client cmdlevel can be checked before denying login
  if ( ( ( std::count_if( networkManager.clients.begin(), networkManager.clients.end(),
                          clientHasCharacter ) ) >= Plib::systemstate.config.max_clients ) &&
       ( chosen_char->cmdlevel() < Plib::systemstate.config.max_clients_bypass_cmdlevel ) )
  {
    POLLOGLN(
        "To much clients connected. Check MaximumClients and/or MaximumClientsBypassCmdLevel in "
        "pol.cfg.\n"
        "Account {} with character {} Client disconnected by Core.",
        client->acct->name(), chosen_char->name() );

    send_login_error( client, LOGIN_ERROR_MISC );
    client->Disconnect();
    return;
  }

  if ( chosen_char->client )
  {
    // we're reattaching to a character that is in-game.  If there is still
    // a client attached, disconnect it.

    chosen_char->client->gd->clear();
    chosen_char->client->close_gumps();
    chosen_char->client->forceDisconnect();
    chosen_char->client->ready = false;
    chosen_char->client->msgtype_filter = networkManager.disconnected_filter.get();

    // disassociate the objects from each other.
    chosen_char->client->acct = nullptr;
    chosen_char->client->chr = nullptr;

    chosen_char->client = nullptr;

    // The old client's on_close finds no character after this and skips disconnect_cleanup.
    // Its trade window is never sent to the new client.
    if ( chosen_char->is_trading() )
      cancel_trade( chosen_char );
    reconnecting = true;
  }
  else if ( !Plib::systemstate.config.allow_multi_clients_per_account &&
            client->acct->has_active_characters() )
  {
    // We are trying to attach a new character, but AllowMultiCharacters is not set
    send_login_error( client, LOGIN_ERROR_OTHER_CHAR_INUSE );
    client->Disconnect();
    return;
  }
  else
  {
    // logging in a character that's offline.
    SetCharacterWorldPosition( chosen_char, Realms::WorldChangeReason::PlayerEnter );
    chosen_char->logged_in( true );
  }

  client->chr = chosen_char;
  chosen_char->client = client;
  chosen_char->acct.set( client->acct );

  client->UOExpansionFlagClient = cfBEu32( msg->clientflags );

  client->msgtype_filter = networkManager.game_filter.get();
  start_client_char( client );

  if ( !chosen_char->lastpos.realm() )
    chosen_char->lastpos = chosen_char->pos();

  if ( !reconnecting )
    run_logon_script( chosen_char );
  else
    run_reconnect_script( chosen_char );
}

void send_client_char_data( Mobile::Character* chr, Network::Client* client );
void handle_resync_request( Network::Client* client, PKTBI_22_SYNC* /*msg*/ )
{
  send_goxyz( client, client->chr );

  client->send_pause();  // dave removed force=true 5/10/3, let uoclient.cfg option determine xflow
                         // packets (else this hangs 4.0.0e clients)

  Core::WorldIterator<Core::MobileFilter>::InRange( client->chr->pos(), client->chr->los_size(),
                                                    [&]( Mobile::Character* zonechr )
                                                    { send_client_char_data( zonechr, client ); } );

  send_inrange_items( client );
  send_inrange_multis( client );

  client->chr->check_weather_region_change( true );

  client->send_restart();  // dave removed force=true 5/10/3
}

void restart_all_clients()
{
  if ( !networkManager.uoclient_protocol.EnableFlowControlPackets )
    return;
  for ( auto client : networkManager.clients )
  {
    if ( client->pause_count )
    {
      client->restart();
    }
  }
}

#define clock_t_to_ms( x ) ( x )

void tasks_thread()
{
  watch_this_thread();
  polclock_t sleeptime;
  bool activity;
  try
  {
    while ( !Clib::exit_signalled )
    {
      THREAD_CHECKPOINT( tasks, 1 );
      {
        PolLock lck;
        THREAD_CHECKPOINT( tasks, 2 );
        INC_PROFILEVAR( task_passes );
        check_scheduled_tasks( &sleeptime, &activity );
        THREAD_CHECKPOINT( tasks, 3 );
        restart_all_clients();
        THREAD_CHECKPOINT( tasks, 5 );
      }

      THREAD_CHECKPOINT( tasks, 6 );
      if ( activity )
        send_pulse();
      else
        INC_PROFILEVAR( noactivity_task_passes );
      THREAD_CHECKPOINT( tasks, 7 );

      passert( sleeptime > 0 );

      TRACEBUF_ADDELEM( "tasks wait_for_pulse now", static_cast<u32>( polclock() ) );
      TRACEBUF_ADDELEM( "tasks wait_for_pulse sleeptime", static_cast<u32>( sleeptime ) );

      THREAD_CHECKPOINT( tasks, 8 );
      thread_checkin( static_cast<unsigned>( polclock_t_to_ms( sleeptime ) ) );
      tasks_thread_sleep( std::chrono::milliseconds( polclock_t_to_ms( sleeptime ) ) );
      THREAD_CHECKPOINT( tasks, 9 );
    }
    logoff_pending_clients();
  }
  catch ( const char* msg )
  {
    POLLOGLN( "Tasks Thread exits due to exception: {}", msg );
    throw;
  }
  catch ( std::string& str )
  {
    POLLOGLN( "Tasks Thread exits due to exception: {}", str );
    throw;
  }
  catch ( std::exception& ex )
  {
    POLLOGLN( "Tasks Thread exits due to exception: {}", ex.what() );
    throw;
  }
}

void scripts_thread()
{
  using namespace std::chrono_literals;
  watch_this_thread();
  polclock_t sleeptime;
  bool activity;
  while ( !Clib::exit_signalled )
  {
    THREAD_CHECKPOINT( scripts, 0 );
    {
      PolLock lck;
      TRACEBUF_ADDELEM( "scripts thread now", static_cast<u32>( polclock() ) );
      INC_PROFILEVAR( script_passes );
      THREAD_CHECKPOINT( scripts, 1 );

      Tools::HighPerfTimer duration_timer{};
      step_scripts( &sleeptime, &activity );
      stateManager.profilevars.script_passes_duration.update( duration_timer.ellapsed() / 1.0us );

      THREAD_CHECKPOINT( scripts, 50 );

      restart_all_clients();

      THREAD_CHECKPOINT( scripts, 52 );

      if ( TaskScheduler::is_dirty() )
      {
        THREAD_CHECKPOINT( scripts, 53 );

        wake_tasks_thread();
      }
    }

    if ( activity )
    {
      ++stateManager.profilevars.script_passes_activity;
    }
    else
    {
      ++stateManager.profilevars.script_passes_noactivity;
    }

    thread_checkin( static_cast<unsigned>( polclock_t_to_ms( sleeptime ) ) );

    if ( sleeptime )
    {
      THREAD_CHECKPOINT( scripts, 54 );

      wait_for_pulse( std::chrono::milliseconds( polclock_t_to_ms( sleeptime ) ) );

      THREAD_CHECKPOINT( scripts, 55 );
    }
  }
}

template <class T>
inline void Delete( T* p )
{
  delete p;
}

template <class T>
class delete_ob
{
public:
  void operator()( T* p ) { delete p; }
};

void reap_thread()
{
  watch_this_thread();
  while ( !Clib::exit_signalled )
  {
    {
      PolLock lck;
      objStorageManager.objecthash.Reap();
      for ( auto& item : gamestate.dynamic_item_descriptors )
      {
        delete item;
      }
      gamestate.dynamic_item_descriptors.clear();
    }

    thread_checkin( 2000 );
    threadhelp::thread_sleep_ms( 2000 );
  }
}


void threadstatus_thread()
{
  int timeouts_remaining = 1;
  bool sent_wakeups = false;
  watch_this_thread();
  // we want this thread to be the last out, so that it can report stuff at shutdown.
  while ( !Clib::exit_signalled || threadhelp::child_threads > 1 )
  {
    // Ask of each thread the server depends on whether it is still there, and whether it got
    // back to work when it said it would. Not while shutting down, where they all stop and
    // that is the point.
    if ( !Clib::exit_signalled )
    {
      auto report = take_thread_watch_report();

      for ( const auto& name : report.stopped )
        POLLOG_ERRORLN(
            "########################################################\n"
            "Thread '{}' has stopped. The server is still running, but whatever that thread "
            "was responsible for is no longer happening.",
            name );

      if ( report.everything_stalled && !report.stalled.empty() )
      {
        // Not several faults at once. They all do their work under the world lock, so one
        // holder that never lets go stops every one of them: name the holder, not its
        // victims.
        POLLOG_ERRORLN(
            "########################################################\n"
            "The server has stopped making progress: no thread that reports in has done so "
            "within its own deadline. The world lock is held by thread {}.",
            locker.load( std::memory_order_relaxed ) );
      }
      else
      {
        for ( const auto& name : report.stalled )
          POLLOG_ERRORLN(
              "########################################################\n"
              "Thread '{}' is running but has not got back to work when it said it would. It "
              "is stuck rather than stopped.",
              name );
      }

      if ( !report.stopped.empty() || !report.stalled.empty() )
        stateManager.polsig.report_status_signalled = true;
    }

    if ( stateManager.polsig.report_status_signalled )
    {
      // Everything below belongs to another thread. This one only ever reads it, so each
      // value is an atomic snapshot and the client list -- the only one that is not a single
      // word, and the only one whose elements can be freed under us -- is read under the
      // world lock, taken with try_lock so that a shard stuck holding it still gets a report.
      std::string tmp = fmt::format(
          "*Thread Info*\n"
          "Semaphore TID: {}\n",
          locker.load( std::memory_order_relaxed ) );

      if ( Plib::systemstate.config.log_traces_when_stuck )
        Pol::Clib::ExceptionParser::logAllStackTraces();

      std::string script_name;
      unsigned script_pc;
      Clib::script_status.snapshot( script_name, script_pc );

      fmt::format_to(
          std::back_inserter( tmp ),
          "Scripts Thread Checkpoint: {}\n"
          "Last Script: {} PC: {}\n"
          "Escript Instruction Cycles: {}\n"
          "Tasks Thread Checkpoint: {}\n"
          "Active Client Thread Checkpoint: {}\n",
          stateManager.polsig.scripts_thread_checkpoint.load( std::memory_order_relaxed ),
          script_name, script_pc, Bscript::escript_instr_cycles.load( std::memory_order_relaxed ),
          stateManager.polsig.tasks_thread_checkpoint.load( std::memory_order_relaxed ),
          stateManager.polsig.active_client_thread_checkpoint.load( std::memory_order_relaxed ) );

      {
        // Half a second of retrying: a busy shard hands the lock over many times in that
        // window, a wedged one never does, and this report runs at most once a second.
        PolLock lck( std::chrono::milliseconds( 500 ) );
        if ( !lck.owns_lock() )
        {
          // The stuck case: whoever is wedged is usually the holder, and the Semaphore TID
          // above names them. Blocking here to list clients would wedge the report too.
          tmp += "Clients: (world lock held for 500ms, list not read)\n";
        }
        else
        {
          fmt::format_to( std::back_inserter( tmp ), "Number of clients: {}\n",
                          Core::networkManager.clients.size() );
          for ( const auto& client : Core::networkManager.clients )
            fmt::format_to( std::back_inserter( tmp ), " {} {} {}\n", client->ipaddrAsString(),
                            client->acct == nullptr ? "prelogin " : client->acct->name(),
                            client->session()->checkpoint.load( std::memory_order_relaxed ) );
        }
      }

      unsigned attack_checkpoint =
          stateManager.polsig.check_attack_after_move_function_checkpoint.load(
              std::memory_order_relaxed );
      if ( attack_checkpoint )
        fmt::format_to( std::back_inserter( tmp ), "check_attack_after_move() Checkpoint: {}\n",
                        attack_checkpoint );
      tmp += "Current Threads:\n";
      ThreadMap::Contents contents;
      threadmap_instance().CopyContents( contents );
      for ( ThreadMap::Contents::const_iterator citr = contents.begin(); citr != contents.end();
            ++citr )
      {
        fmt::format_to( std::back_inserter( tmp ), "{} - {}\n", ( *citr ).first, ( *citr ).second );
      }
      // The threads a running server is supposed to have, as against the ones it has. This
      // cannot see its own thread stopping, for the obvious reason; a death there is logged
      // by the thread wrapper like any other, it just has nobody left to act on it.
      auto watched = watched_thread_status();
      fmt::format_to( std::back_inserter( tmp ), "Watched threads: {}", watched.watched );
      if ( watched.missing.empty() && watched.overdue.empty() )
        tmp += ", all running";
      if ( !watched.missing.empty() )
        fmt::format_to( std::back_inserter( tmp ), ", STOPPED: {}",
                        fmt::join( watched.missing, ", " ) );
      if ( !watched.overdue.empty() )
        fmt::format_to( std::back_inserter( tmp ), ", LATE: {}",
                        fmt::join( watched.overdue, ", " ) );
      tmp += "\n";
      fmt::format_to( std::back_inserter( tmp ),
                      "Child threads (child_threads): {}\n"
                      "Registered threads (ThreadMap): {}",
                      threadhelp::child_threads, contents.size() );
      stateManager.polsig.report_status_signalled = false;
      // pol.log as well as the console: this report exists to be read after the fact, and
      // ERROR_PRINTLN is stderr only -- so on any shard run as a service or with output
      // redirected it has never been recoverable at all. Single argument, so it takes the
      // runtime-string overload and is sent verbatim: it is a report, not a format string,
      // and account names and script paths in it may contain braces.
      POLLOG_ERRORLN( tmp );
    }
    if ( Clib::exit_signalled )
    {
      if ( !sent_wakeups )
      {
        send_pulse();
        wake_tasks_thread();
        networkManager.clientTransmit->Cancel();
        networkManager.sql_service->stop();
        sent_wakeups = true;
      }

      --timeouts_remaining;
      if ( timeouts_remaining == 0 )
      {
        INFO_PRINTLN( "Waiting for {} child threads to exit", threadhelp::child_threads );
        timeouts_remaining = 5;
      }
    }
    pol_sleep_ms( 1000 );
  }
  // cerr << "threadstatus thread exits." << endl;
  signal_catch_thread();
}

void catch_signals_thread();
void reload_configuration();

void console_thread()
{
#ifndef _WIN32
  Clib::KeyboardHook kb;  // local to have a defined deconstruction to uninstall the hook
  // Watched only here: on Windows this function is not a thread at all, it is called
  // directly on the main thread, and registering there would file the main thread under
  // the name "Console".
  watch_this_thread();
#endif
  while ( !Clib::exit_signalled )
  {
    pol_sleep_ms( 1000 );
#ifdef _WIN32
    ConsoleCommand::check_console_commands();
#else
    ConsoleCommand::check_console_commands( &kb );
    if ( stateManager.polsig.reload_configuration_signalled )
    {
      PolLock lck;
      INFO_PRINT( "Reloading configuration..." );
      stateManager.polsig.reload_configuration_signalled = false;
      reload_configuration();
      INFO_PRINTLN( "Done." );
    }
#endif
  }
}

void start_threads()
{
  if ( Plib::systemstate.config.web_server )
    start_http_server();

  checkpoint( "start tasks thread" );
  threadhelp::start_thread( tasks_thread, "Tasks" );
  checkpoint( "start scripts thread" );
  threadhelp::start_thread( scripts_thread, "Scripts" );

  if ( settingsManager.ssopt.decay_items )
  {
    checkpoint( "start decay thread" );
    threadhelp::start_thread( Decay::decay_thread, "Decay", nullptr );
  }
  else
  {
    checkpoint( "don't start decay thread" );
  }

  checkpoint( "start reap thread" );
  threadhelp::start_thread( reap_thread, "Reap" );

  checkpoint( "start dbglisten thread" );
  threadhelp::start_thread( debug_listen_thread, "DbgListn" );

  checkpoint( "start threadstatus thread" );
  start_thread( threadstatus_thread, "ThreadStatus" );

  checkpoint( "start clienttransmit thread" );
  start_thread( Network::ClientTransmitThread, "ClientTransmit" );

  checkpoint( "start sql service thread" );
  start_sql_service();
}

#if REFPTR_DEBUG
unsigned int ref_counted::_ctor_calls;
#endif

void display_unreaped_orphan_instances();
void display_reftypes();

void display_leftover_objects()
{
  Bscript::display_executor_instances();
  display_unreaped_orphan_instances();
#if BOBJECTIMP_DEBUG
  Bscript::display_bobjectimp_instances();
#endif
  display_reftypes();
  {
    std::ofstream ofs;
    ofs.open( "leftovers.txt", std::ios::out | std::ios::trunc );
    objStorageManager.objecthash.PrintContents( &ofs );
  }
  std::string tmp;
  if ( stateManager.uobjcount.uobject_count != 0 )
    tmp += fmt::format( "Remaining UObjects: {}\n", stateManager.uobjcount.uobject_count );
  if ( stateManager.uobjcount.ucharacter_count != 0 )
    tmp += fmt::format( "Remaining Mobiles: {}\n", stateManager.uobjcount.ucharacter_count );
  if ( stateManager.uobjcount.npc_count != 0 )
    tmp += fmt::format( "Remaining NPCs: {}\n", stateManager.uobjcount.npc_count );
  if ( stateManager.uobjcount.uitem_count != 0 )
    tmp += fmt::format( "Remaining Items: {}\n", stateManager.uobjcount.uitem_count );
  if ( stateManager.uobjcount.umulti_count != 0 )
    tmp += fmt::format( "Remaining Multis: {}\n", stateManager.uobjcount.umulti_count );
  if ( stateManager.uobjcount.unreaped_orphans != 0 )
    tmp += fmt::format( "Unreaped orphans: {}\n", stateManager.uobjcount.unreaped_orphans );
  if ( stateManager.uobjcount.uobj_count_echrref != 0 )
    tmp +=
        fmt::format( "Remaining EChrRef objects: {}\n", stateManager.uobjcount.uobj_count_echrref );
  if ( Bscript::executor_count )
    tmp += fmt::format( "Remaining Executors: {}\n", Bscript::executor_count );
  if ( Bscript::eobject_imp_count )
    tmp += fmt::format( "Remaining script objectimps: {}\n", Bscript::eobject_imp_count );
  INFO_PRINT( tmp );
}

void run_start_scripts()
{
  INFO_PRINTLN( "Running startup script." );
  run_script_to_completion( "start" );
  for ( const auto& pkg : Plib::systemstate.packages )
  {
    std::string scriptname = pkg->dir() + "start.ecl";

    if ( Clib::FileExists( scriptname.c_str() ) )
    {
      ScriptDef script( "start", pkg, "" );
      Bscript::BObject obj( run_script_to_completion( script ) );
    }
  }
  INFO_PRINTLN( "Startup script complete." );
}

#ifdef _WIN32
typedef BOOL( WINAPI* DynHeapSetInformation )( PVOID HeapHandle,
                                               HEAP_INFORMATION_CLASS HeapInformationClass,
                                               PVOID HeapInformation,
                                               SIZE_T HeapInformationLength );

const char* Use_low_fragmentation_Heap()
{
  if ( settingsManager.ssopt.use_win_lfh )
  {
    HINSTANCE hKernel32;

    hKernel32 = LoadLibrary( "Kernel32" );
    if ( hKernel32 != nullptr )
    {
      DynHeapSetInformation ProcAdd;
      ProcAdd = (DynHeapSetInformation)GetProcAddress( hKernel32, "HeapSetInformation" );
      if ( ProcAdd != nullptr )
      {
        ULONG HeapFragValue = 2;

        if ( (ProcAdd)( GetProcessHeap(), HeapCompatibilityInformation, &HeapFragValue,
                        sizeof( HeapFragValue ) ) )
        {
          FreeLibrary( hKernel32 );
          return "low-fragmentation Heap ...activated";
        }
        else
        {
          FreeLibrary( hKernel32 );
          return "low-fragmentation Heap ...not activated";
        }
      }
      else
      {
        FreeLibrary( hKernel32 );
        return "low-fragmentation Heap ...not available on your Windows";
      }
    }
    else
      return "low-fragmentation Heap ...not available on your Windows";
  }
  else
    return "low-fragmentation Heap ...disabled via ServSpecOpt";
}
#endif

}  // namespace Core

int xmain_inner( bool testing )
{
  // Name this thread before anything can fail. Startup - reading the configuration, loading
  // the world, running the start scripts - is where a misconfigured shard crashes, and until
  // this ran inside start_threads() every one of those reports said "unnamed".
  Pol::threadhelp::threadmap_instance().Register( Pol::threadhelp::thread_pid(), "Main" );

#ifdef _WIN32
  Clib::MiniDumper::Initialize();
  // Aug. 15, 2006 Austin
  // Added atexit() call to remove the tray icon.
  atexit( Core::ShutdownSystemTrayHandling );
#else
#ifdef __linux__
  std::ofstream polpid;

  polpid.open( ( Plib::systemstate.config.pidfile_path + "pol.pid" ).c_str(),
               std::ios::out | std::ios::trunc );

  if ( polpid.is_open() )
    polpid << Clib::tostring( getpid() );
  else
    INFO_PRINTLN( "Cannot create pid file in {}", Plib::systemstate.config.pidfile_path );

  polpid.close();
#endif
#endif

  // for profiling:
  // chdir( "d:\\pol" );
  // PrintAllocationData();

  Clib::MakeDirectory( "log" );

  POLLOG_INFOLN( "POL {} - {}\nCompiled on {}\n{}", POL_VERSION_ID,
                 Clib::ProgramConfig::build_target(), Clib::ProgramConfig::build_datetime(),
                 POL_COPYRIGHT );
  if ( testing )
    POLLOG_INFOLN( "TESTING MODE" );

#ifndef NDEBUG
  POLLOG_INFOLN(
      "Sizes: \n"
      "   UObject:    {}\n"
      "   Item:       {}\n"
      "   UContainer: {}\n"
      "   Character:  {}\n"
      "   Client:     {}\n"
      "   NPC:        {}",
      sizeof( Core::UObject ), sizeof( Items::Item ), sizeof( Core::UContainer ),
      sizeof( Mobile::Character ), sizeof( Network::Client ), sizeof( Mobile::NPC ) );

#ifdef __unix__
#ifdef PTHREAD_THREADS_MAX
  POLLOG_INFOLN( "   Max Threads: {}", PTHREAD_THREADS_MAX );
#endif
#endif
  POLLOG_INFOLN( "" );
#endif
  Core::checkpoint( "installing signal handlers" );
  Core::install_signal_handlers();

  Core::checkpoint( "starting POL clocks" );
  Core::start_pol_clocks();
  Core::pause_pol_clocks();

  POLLOG_INFOLN( "Reading Configuration." );

  Core::stateManager.gflag_in_system_startup = true;

  Core::checkpoint( "reading pol.cfg" );
  Plib::systemstate.config.read( true );
  Core::apply_polcfg( true );

  // Started here rather than earlier because the width comes from pol.cfg. Nothing uses the pool
  // before this point. Threads cannot be registered from gamestate's constructor, which is why
  // this is not simply part of it.
  // Half the cpus we may actually use, which in a container is not half of what the machine has
  // -- see Clib::available_cpus(). pol.cfg WorldSaveThreads overrides the choice outright.
  const unsigned int usable_cpus = Clib::available_cpus();
  Core::gamestate.task_thread_pool.init_pool( Plib::systemstate.config.worldsave_threads
                                                  ? Plib::systemstate.config.worldsave_threads
                                                  : std::max( 2u, usable_cpus / 2 ),
                                              "generic task" );
  // One thread, and only ever the save-completion callback on it - see save_callback_pool.
  Core::gamestate.save_callback_pool.init_pool( 1, "save callback" );
  // Worth printing all three: a container that reports the host's cpu count while being allowed
  // only a fraction of it is the usual reason a save takes far longer there than on bare metal.
  POLLOG_INFOLN( "Using {} worldsave threads, {} usable cpus out of {} on the machine",
                 Core::gamestate.task_thread_pool.size(), usable_cpus,
                 std::thread::hardware_concurrency() );

  Core::checkpoint( "reading config/bannedips.cfg" );
  Network::read_bannedips_config( true );

  Core::checkpoint( "reading servspecopt.cfg" );
  Core::ServSpecOpt::read_servspecopt();

  Core::checkpoint( "reading extobj.cfg" );
  Core::read_extobj();

#ifdef _WIN32
  Core::checkpoint( Core::Use_low_fragmentation_Heap() );
#endif

  Core::checkpoint( "init default itemdesc defaults" );
  Items::apply_ssopt_itemdesc_defaults();

  Core::checkpoint( "loading POL map file" );
  if ( !Core::load_realms() )
  {
    POLLOG_ERRORLN(
        "Unable to load Realms. Please make sure your Realms have been generated by "
        "UOConvert and your RealmDataPath is set correctly in Pol.cfg." );
    return 1;
  }

  // PrintAllocationData();

  Core::checkpoint( "initializing threading" );
  // Hand the crash report the world lock's owner. Only the server has one, so it is published
  // from here rather than reached for from clib.
  Clib::ExceptionParser::registerWorldLockOwner( &Core::locker );
  threadhelp::init_threadhelp();

#ifdef _WIN32
  Core::InitializeSystemTrayHandling();
#endif

  Core::checkpoint( "initializing sockets library" );
  Network::init_sockets_library();

  Core::checkpoint( "loading configuration" );
  Core::load_data();

  Core::checkpoint( "loading system hooks" );
  Core::load_system_hooks();

  Core::checkpoint( "loading packet hooks" );
  Network::load_packet_hooks();

  Core::checkpoint( "loading auxservice configuration" );
  Network::load_aux_services();

  Core::checkpoint( "reading menus" );
  Core::Menu::read_menus();

  Core::checkpoint( "loading intrinsic weapons" );
  Items::load_intrinsic_weapons();
  Core::checkpoint( "validating intrinsic shield template" );
  Items::validate_intrinsic_shield_template();
  Core::checkpoint( "reading gameservers" );
  Core::read_gameservers();
  Core::checkpoint( "reading starting locations" );
  Core::read_starting_locations();

  if ( testing )
  {
    Items::allocate_intrinsic_equipment_serials();
    Core::stateManager.gflag_in_system_startup = false;
    POLLOG_INFOLN( "Running POL test suite." );
    bool res_test = Testing::run_pol_tests();
    Core::cancel_all_trades();
    Core::stop_gameclock();
    Core::gamestate.deinitialize();
    return !res_test;
  }

  // PrintAllocationData();
  POLLOG_INFOLN( "Reading data files:" );
  {
    Tools::Timer<> timer;
    Core::checkpoint( "reading account data" );
    Accounts::read_account_data();

    Core::checkpoint( "reading data" );
    Core::read_data();
    POLLOG_INFOLN( "Done! {} milliseconds.", timer.ellapsed() );
  }


  Items::allocate_intrinsic_equipment_serials();
  Core::stateManager.gflag_in_system_startup = false;

  // PrintAllocationData();

  Core::checkpoint( "running start scripts" );
  Core::run_start_scripts();

  Core::checkpoint( "starting client listeners" );
  Core::start_uo_client_listeners();

  POLLOG_INFO( "Initialization complete.  POL is active.  Ctrl-C to stop.\n\n" );

  DEINIT_STARTLOG();
  POLLOGLN( "{0:s} ({1:s}) compiled on {2:s} running.", "POL ", POL_VERSION_ID,
            Clib::ProgramConfig::build_target(), Clib::ProgramConfig::build_datetime() );

  POLLOG_INFOLN( "Game is active." );

  Core::CoreSetSysTrayToolTip( "Running", Core::ToolTipPrioritySystem );

  Core::restart_pol_clocks();

  // this is done right after reading globals from pol.txt:
  // checkpoint( "starting game clock" );
  // start_gameclock();

  Core::checkpoint( "starting periodic tasks" );
  Core::start_tasks();

  Core::checkpoint( "starting threads" );
  Core::start_threads();
  Network::start_aux_services();
  Core::networkManager.initialize();

#ifdef _WIN32
  Core::console_thread();
  Core::checkpoint( "exit signal detected" );
  Core::CoreSetSysTrayToolTip( "Shutting down", Core::ToolTipPriorityShutdown );
#else
  // On Linux, signals are directed to a particular thread, if we use pthread_sigmask like we're
  // supposed to.
  // therefore, we have to do this signal checking in this thread.
  threadhelp::start_thread( Core::console_thread, "Console" );

  Core::catch_signals_thread();
#endif
  Core::checkpoint( "waiting for child threads to exit" );
  // NOTE that it's possible that the thread_status thread not have exited yet..
  // it signals the catch_signals_thread (this one) just before it exits.
  // and on windows, we get here right after the console thread exits.
  while ( threadhelp::child_threads )
  {
    Core::pol_sleep_ms( 1000 );
  }
  Core::checkpoint( "child threads have shut down" );
  Core::cancel_all_trades();
  Core::stop_gameclock();
  POLLOG_INFOLN( "Shutting down..." );

  Core::checkpoint( "writing data" );
  if ( Core::should_write_data() )
  {
    Core::CoreSetSysTrayToolTip( "Writing data files", Core::ToolTipPriorityShutdown );
    POLLOG_INFO( "Writing data files..." );

    Core::PolLock lck;
    Core::SaveResult critical;
    Tools::Timer<> timer;
    auto res_save = Core::write_data( {}, &critical );
    Core::SaveContext::ready();
    if ( !res_save || !( *res_save ) )
      POLLOG_INFOLN( "Data save failed!" );
    else
      POLLOG_INFOLN( "Data save completed in {} ms. {} total.", critical.critical_ms,
                     timer.ellapsed() );
  }
  else
  {
    if ( Clib::passert_shutdown_due_to_assertion && Clib::passert_nosave )
      POLLOG_INFOLN( "Not writing data due to assertion failure." );
    else if ( Plib::systemstate.config.inhibit_saves )
      POLLOG_INFOLN( "Not writing data due to pol.cfg InhibitSaves=1 setting." );
  }
  Core::gamestate.deinitialize();
  return Clib::exit_code;
}

int xmain_outer( bool testing )
{
  try
  {
    return xmain_inner( testing );
  }
  catch ( std::exception& )
  {
    if ( Core::stateManager.last_checkpoint != nullptr )
    {
      POLLOG_INFOLN( "Server Shutdown: {}", Core::stateManager.last_checkpoint );
      // pol_sleep_ms( 10000 );
    }
    Core::gamestate.deinitialize();

    throw;
  }
}
}  // namespace Pol
