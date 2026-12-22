/** @file
 *
 * @par History
 * - 2005/05/28 Shinigami: now u can call open_trade_window without item and splitted (for use with
 * uo::SecureTradeWin)
 *                         place_item_in_secure_trade_container splitted (for use with
 * uo::MoveItemToSecureTradeWin)
 * - 2005/06/01 Shinigami: return_traded_items - added realm support
 * - 2005/11/28 MuadDib:   Added 2 more send_trade_statuses() for freshing of chr and droped_on
 *                         in sending of secure trade windows. This was per packet checks on
 *                         OSI, and works in newer clients. Unable to test in 2.0.0
 * - 2009/07/20 MuadDib:   Slot checks added where can_add() is called.
 * - 2009/07/23 MuadDib:   updates for new Enum::Packet Out ID
 * - 2009/08/06 MuadDib:   Added gotten_by code for items.
 * - 2009/08/09 MuadDib:   Refactor of Packet 0x25 for naming convention
 * - 2009/08/16 MuadDib:   find_giveitem_container(), removed passert, made it return nullptr to
 * reject move instead of a crash. Added slot support to find_giveitem_container()
 * - 2009/09/03 MuadDib:   Changes for account related source file relocation
 *                         Changes for multi related source file relocation
 * - 2009/09/06 Turley:    Changed Version checks to bitfield client->ClientType
 * - 2009/11/19 Turley:    removed sysmsg after CanInsert call (let scripter handle it) - Tomi
 */


#include <algorithm>
#include <cstdio>
#include <limits>
#include <string>

#include "bscript/bdouble.h"
#include "bscript/berror.h"
#include "bscript/blong.h"
#include "bscript/bobject.h"
#include "bscript/bstruct.h"
#include "clib/clib_endian.h"
#include "clib/logfacility.h"
#include "clib/passert.h"
#include "clib/random.h"
#include "clib/rawtypes.h"
#include "plib/objtype.h"
#include "plib/systemstate.h"
#include "pol/base/position.h"
#include "pol/containr.h"
#include "pol/eventid.h"
#include "pol/fnsearch.h"
#include "pol/getitem.h"
#include "pol/globals/uvars.h"
#include "pol/item/item.h"
#include "pol/layers.h"
#include "pol/los.h"
#include "pol/mobile/charactr.h"
#include "pol/mobile/corpse.h"
#include "pol/mobile/npc.h"
#include "pol/multi/multi.h"
#include "pol/network/client.h"
#include "pol/network/clientio.h"
#include "pol/network/packetdefs.h"
#include "pol/network/packethelper.h"
#include "pol/network/packets.h"
#include "pol/network/pktboth.h"
#include "pol/network/pktdef.h"
#include "pol/network/pktin.h"
#include "pol/polclock.h"
#include "pol/realms/realm.h"
#include "pol/reftypes.h"
#include "pol/statmsg.h"
#include "pol/storage.h"
#include "pol/syshook.h"
#include "pol/systems/suspiciousacts.h"
#include "pol/ufunc.h"
#include "pol/uobject.h"
#include "pol/uoscrobj.h"
#include "pol/uworld.h"


namespace Pol::Core
{
void send_trade_statuses( Mobile::Character* chr );
void send_trade_ledger( Mobile::Character* chr );
void send_trade_offer( Mobile::Character* chr );

bool place_item_in_container( Network::Client* client, Items::Item* item, UContainer* cont,
                              const Pos2d& pos, u8 slotIndex, const GottenItem& gotten )
{
  ItemRef itemref( item );
  if ( ( cont->serial == item->serial ) || is_a_parent( cont, item->serial ) )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
    return false;
  }

  if ( !cont->can_add( *item ) )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
    send_sysmessage( client, "That item is too heavy for the container or the container is full." );
    return false;
  }
  if ( !cont->can_insert_add_item( client->chr, UContainer::MT_PLAYER, item ) )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
    return false;
  }

  if ( item->orphan() )
    return true;

  if ( !cont->can_add_to_slot( slotIndex ) )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
    send_sysmessage( client, "The container has no free slots available!" );
    return false;
  }

  item->set_dirty();

  client->pause();
  send_remove_object_to_inrange( item );

  // An item that came off this corpse's layer goes back onto it. A player dragging loot around
  // inside the corpse's gump sends a get and a drop like any other move, so without this a tidy-up
  // would undress the corpse.
  Items::Location target = Items::InContainer{ cont, pos, slotIndex };
  if ( gotten.came_off_corpse_layer( cont ) )
    target = Items::OnCorpse{ static_cast<UCorpse*>( cont ), pos, slotIndex, item->tile_layer };

  // The CanInsert script above can have destroyed the container out from under us; relocate says
  // no instead of adding to it.
  if ( !Items::relocate( *item, target ) )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
    client->restart();
    return false;
  }

  cont->restart_decay_timer();
  if ( !item->orphan() )
  {
    send_put_in_container_to_inrange( item );

    cont->on_insert_add_item( client->chr, UContainer::MT_PLAYER, item );
  }

  item->increv_send_object_recursive();

  client->restart();
  return true;
}

bool do_place_item_in_secure_trade_container( Network::Client* client, Items::Item* item,
                                              UContainer* cont, Mobile::Character* dropon,
                                              const Pos2d& pos, u8 move_type );
bool place_item_in_secure_trade_container( Network::Client* client, Items::Item* item,
                                           const Pos2d& pos )
{
  UContainer* cont = client->chr->trade_container();
  Mobile::Character* dropon = client->chr->trading_with();
  if ( dropon == nullptr || dropon->client == nullptr )
  {
    send_sysmessage( client, "Unable to complete trade" );
    return false;
  }
  if ( gamestate.system_hooks.can_trade )
  {
    if ( !gamestate.system_hooks.can_trade->call( new Module::ECharacterRefObjImp( client->chr ),
                                                  new Module::ECharacterRefObjImp( dropon ),
                                                  new Module::EItemRefObjImp( item ) ) )
    {
      send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
      return false;
    }
  }
  if ( !cont->can_add( *item ) )
  {
    send_sysmessage( client, "That's too heavy to trade." );
    return false;
  }
  if ( !cont->can_insert_add_item( client->chr, UContainer::MT_PLAYER, item ) )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
    return false;
  }

  return do_place_item_in_secure_trade_container( client, item, cont, dropon, pos, 0 );
}

Bscript::BObjectImp* place_item_in_secure_trade_container( Network::Client* client,
                                                           Items::Item* item )
{
  UContainer* cont = client->chr->trade_container();
  Mobile::Character* dropon = client->chr->trading_with();
  if ( dropon == nullptr || dropon->client == nullptr )
  {
    return new Bscript::BError( "Unable to complete trade" );
  }
  if ( gamestate.system_hooks.can_trade )
  {
    if ( !gamestate.system_hooks.can_trade->call( new Module::ECharacterRefObjImp( client->chr ),
                                                  new Module::ECharacterRefObjImp( dropon ),
                                                  new Module::EItemRefObjImp( item ) ) )
    {
      send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
      return new Bscript::BError( "Could not insert item into container." );
    }
  }
  if ( !cont->can_add( *item ) )
  {
    return new Bscript::BError( "That's too heavy to trade." );
  }
  if ( !cont->can_insert_add_item( client->chr, UContainer::MT_CORE_MOVED, item ) )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
    return new Bscript::BError( "Could not insert item into container." );
  }

  if ( do_place_item_in_secure_trade_container( client, item, cont, dropon,
                                                cont->get_random_location(), 1 ) )
    return new Bscript::BLong( 1 );
  return new Bscript::BError( "Something went wrong with trade window." );
}

bool do_place_item_in_secure_trade_container( Network::Client* client, Items::Item* item,
                                              UContainer* cont, Mobile::Character* dropon,
                                              const Pos2d& pos, u8 move_type )
{
  client->pause();

  client->chr->trade_accepted( false );
  dropon->trade_accepted( false );
  send_trade_statuses( client->chr );

  send_remove_object_to_inrange( item );

  // The item was extricated from its container on the way here, so its slot_index() is 0.
  // Items::move_into gives it a free slot instead of filing every offered item under that one.
  if ( !Items::move_into( *item, *cont, pos ) )
  {
    client->restart();
    return false;
  }

  send_put_in_container( client, item );
  send_put_in_container( dropon->client, item );

  if ( move_type == 1 )
    cont->on_insert_add_item( client->chr, UContainer::MT_CORE_MOVED, item );
  else
    cont->on_insert_add_item( client->chr, UContainer::MT_PLAYER, item );

  send_trade_statuses( client->chr );
  send_trade_statuses( dropon->client->chr );

  // Coins put into the window have left the backpack, and the client limits its currency boxes by
  // the balance it was last sent.
  send_trade_ledger( client->chr );

  client->restart();
  return true;
}

bool add_item_to_stack( Network::Client* client, Items::Item* item, Items::Item* target_item )
{
  // TJ 3/18/3: Only called (so far) from place_item(), so it's only ever from
  // a player; this means that there's no need to worry about passing
  // UContainer::MT_CORE_* constants to the can_insert function (yet). :)

  ItemRef itemref( item );
  UContainer* target_cont = target_item->container();
  if ( ( !target_item->stackable() ) || ( !target_item->can_add_to_self( *item, false ) ) ||
       ( target_cont &&
         !target_cont->can_insert_increase_stack( client->chr, UContainer::MT_PLAYER, target_item,
                                                  item->getamount(), item ) ) )
  {
    send_sysmessage( client, "Could not add item to stack." );
    send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );

    return false;
  }

  if ( item->orphan() )
    return false;

  /* At this point, we know:
       the object types match
       the combined stack isn't 'too large'
       We don't know: (FIXME)
       if a container that the target_item is in will overfill from this
       */

  send_remove_object_to_inrange( item );

  u16 amtadded = item->getamount();

  target_item->add_to_self( item );
  update_item_to_inrange( target_item );

  if ( UContainer* cont = target_item->container(); cont != nullptr )
  {
    cont->on_insert_increase_stack( client->chr, UContainer::MT_PLAYER, target_item, amtadded );
    cont->restart_decay_timer();
  }
  return true;
}

bool place_item( Network::Client* client, Items::Item* item, u32 target_serial, const Pos2d& pos,
                 u8 slotIndex, const GottenItem& gotten )
{
  Items::Item* target_item = find_legal_item( client->chr, target_serial );

  if ( target_item == nullptr && client->chr->is_trading() )
  {
    UContainer* cont = client->chr->trade_container();
    if ( target_serial == cont->serial )
    {
      if ( item->no_drop() )
      {
        send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
        return false;
      }
      return place_item_in_secure_trade_container( client, item, pos );
    }
  }

  if ( target_item == nullptr )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
    return false;
  }

  if ( !client->chr->can_reach( target_item, 2 ) && !client->chr->can_moveanydist() )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_TOO_FAR_AWAY );
    return false;
  }
  if ( !client->chr->stored_realm()->has_los( *client->chr, *target_item->toplevel_owner() ) )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_OUT_OF_SIGHT );
    return false;
  }


  if ( target_item->isa( UOBJ_CLASS::CLASS_ITEM ) )
  {
    if ( item->no_drop() )
    {
      const UContainer* target_cont = target_item->container();
      if ( target_cont == nullptr || !target_cont->no_drop_exception() )
      {
        send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
        return false;
      }
    }
    return add_item_to_stack( client, item, target_item );
  }
  if ( target_item->isa( UOBJ_CLASS::CLASS_CONTAINER ) )
  {
    if ( item->no_drop() && !( static_cast<UContainer*>( target_item )->no_drop_exception() ) )
    {
      send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
      return false;
    }
    return place_item_in_container( client, item, static_cast<UContainer*>( target_item ), pos,
                                    slotIndex, gotten );
  }

  // UNTESTED CLIENT_HOLE?
  send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );

  return false;
}

bool drop_item_on_ground( Network::Client* client, Items::Item* item, const Pos3d& pos )
{
  if ( item->no_drop() )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
    return false;
  }

  Mobile::Character* chr = client->chr;

  // Only an out-parameter of dropheight below; the multi the item ends up registered with is
  // found by relocate, which has to agree with the one remove_item_from_world unregisters from.
  Multi::UMulti* multi;
  short newz;
  if ( !chr->pos().in_range( pos, 2 ) && !client->chr->can_moveanydist() )
  {
    SuspiciousActs::DropItemOutOfRange( client, item->serial );
    send_item_move_failure( client, MOVE_ITEM_FAILURE_TOO_FAR_AWAY );
    return false;
  }

  if ( !chr->stored_realm()->dropheight( pos, client->chr->z(), &newz, &multi ) )
  {
    SuspiciousActs::DropItemOutAtBlockedLocation( client, item->serial, pos );
    send_item_move_failure( client, MOVE_ITEM_FAILURE_TOO_FAR_AWAY );
    return false;
  }

  LosObj tgt( Pos4d( pos.xy(), static_cast<s8>( newz ), chr->stored_realm() ) );
  if ( !chr->stored_realm()->has_los( *client->chr, tgt ) )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_OUT_OF_SIGHT );
    return false;
  }

  item->set_dirty();
  if ( !Items::place_at( *item, tgt.pos() ) )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
    return false;
  }

  send_item_to_inrange( item );
  return true;
}

UContainer* find_giveitem_container( Items::Item* item_to_add, u8 slotIndex )
{
  StorageArea* area = gamestate.storage.create_area( "GivenItems" );
  passert( area != nullptr );

  for ( unsigned short i = 0; i < 500; ++i )
  {
    std::string name = "Cont" + Clib::tostring( i );
    Items::Item* item = nullptr;
    item = area->find_root_item( name );
    if ( item == nullptr )
    {
      item = Items::Item::create( UOBJ_BACKPACK );
      item->setname( name );
      if ( !Items::relocate( *item, Items::InStorage{ area, name } ) )
        return nullptr;
    }
    // Changed this from a passert to return null.
    if ( !( item->isa( UOBJ_CLASS::CLASS_CONTAINER ) ) )
      return nullptr;
    UContainer* cont = static_cast<UContainer*>( item );
    if ( !cont->can_add_to_slot( slotIndex ) )
    {
      return nullptr;
    }
    if ( cont->can_add( *item_to_add ) )
      return cont;
  }
  return nullptr;
}

void send_trade_container( Network::Client* client, Mobile::Character* whos, UContainer* cont )
{
  auto msg =
      Network::AddItemContainerMsg( cont->serial_ext, cont->graphic, 1 /*amount*/, Pos2d() /*pos*/,
                                    cont->slot_index(), whos->serial_ext, cont->color );
  msg.Send( client );
}

bool do_open_trade_window( Network::Client* client, Items::Item* item, Mobile::Character* dropon );
bool open_trade_window( Network::Client* client, Items::Item* item, Mobile::Character* dropon )
{
  if ( !Plib::systemstate.config.enable_secure_trading )
  {
    send_sysmessage( client, "Secure trading is unavailable." );
    return false;
  }

  if ( !settingsManager.ssopt.allow_secure_trading_in_warmode )
  {
    if ( dropon->warmode() )
    {
      send_sysmessage( client, "You cannot trade with someone in war mode." );
      return false;
    }
    if ( client->chr->warmode() )
    {
      send_sysmessage( client, "You cannot trade while in war mode." );
      return false;
    }
  }
  if ( dropon->is_trading() )
  {
    send_sysmessage( client, "That person is already involved in a trade." );
    return false;
  }
  if ( client->chr->is_trading() )
  {
    send_sysmessage( client, "You are already involved in a trade." );
    return false;
  }
  if ( !dropon->client )
  {
    send_sysmessage( client, "That person is already involved in a trade." );
    return false;
  }
  if ( client->chr->dead() || dropon->dead() )
  {
    send_sysmessage( client, "Ghosts cannot trade items." );
    return false;
  }

  return do_open_trade_window( client, item, dropon );
}

Bscript::BObjectImp* open_trade_window( Network::Client* client, Mobile::Character* dropon )
{
  if ( !Plib::systemstate.config.enable_secure_trading )
  {
    return new Bscript::BError( "Secure trading is unavailable." );
  }

  if ( !settingsManager.ssopt.allow_secure_trading_in_warmode )
  {
    if ( dropon->warmode() )
    {
      return new Bscript::BError( "You cannot trade with someone in war mode." );
    }
    if ( client->chr->warmode() )
    {
      return new Bscript::BError( "You cannot trade while in war mode." );
    }
  }
  if ( dropon->is_trading() )
  {
    return new Bscript::BError( "That person is already involved in a trade." );
  }
  if ( client->chr->is_trading() )
  {
    return new Bscript::BError( "You are already involved in a trade." );
  }
  if ( !dropon->client )
  {
    return new Bscript::BError( "That person is already involved in a trade." );
  }
  if ( client->chr->dead() || dropon->dead() )
  {
    return new Bscript::BError( "Ghosts cannot trade items." );
  }

  if ( do_open_trade_window( client, nullptr, dropon ) )
    return new Bscript::BLong( 1 );
  return new Bscript::BError( "Something goes wrong." );
}

bool do_open_trade_window( Network::Client* client, Items::Item* item, Mobile::Character* dropon )
{
  dropon->create_trade_container();
  client->chr->create_trade_container();

  dropon->trading_with( client->chr );
  dropon->trade_accepted( false );
  client->chr->trading_with( dropon );
  client->chr->trade_accepted( false );

  send_trade_container( client, dropon, dropon->trade_container() );
  send_trade_container( dropon->client, dropon, dropon->trade_container() );
  send_trade_container( client, client->chr, client->chr->trade_container() );
  send_trade_container( dropon->client, client->chr, client->chr->trade_container() );

  Network::PktHelper::PacketOut<Network::PktOut_6F> msg;
  msg->WriteFlipped<u16>( sizeof msg->buffer );
  msg->Write<u8>( PKTBI_6F::ACTION_INIT );
  msg->Write<u32>( dropon->serial_ext );
  msg->Write<u32>( client->chr->trade_container()->serial_ext );
  msg->Write<u32>( dropon->trade_container()->serial_ext );
  msg->Write<u8>( 1u );
  msg->Write( Clib::strUtf8ToCp1252( dropon->name() ).c_str(), 30, false );

  msg.Send( client );

  msg->offset = 4;
  msg->Write<u32>( client->chr->serial_ext );
  msg->Write<u32>( dropon->trade_container()->serial_ext );
  msg->Write<u32>( client->chr->trade_container()->serial_ext );
  msg->offset++;  // u8 havename same as above
  msg->Write( Clib::strUtf8ToCp1252( client->chr->name() ).c_str(), 30, false );
  msg.Send( dropon->client );

  send_trade_ledger( client->chr );
  send_trade_ledger( dropon );
  send_trade_offer( client->chr );
  send_trade_offer( dropon );

  if ( item != nullptr )
    return place_item_in_secure_trade_container( client, item, Pos2d( 20, 20 ) );
  return true;
}

bool drop_item_on_mobile( Network::Client* client, Items::Item* item, u32 target_serial,
                          u8 slotIndex )
{
  Mobile::Character* dropon = find_character( target_serial );

  if ( dropon == nullptr )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
    return false;
  }

  if ( !client->chr->in_range( dropon, 2 ) && !client->chr->can_moveanydist() )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_TOO_FAR_AWAY );
    return false;
  }
  if ( !client->chr->stored_realm()->has_los( *client->chr, *dropon ) )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_OUT_OF_SIGHT );
    return false;
  }

  if ( !dropon->isa( UOBJ_CLASS::CLASS_NPC ) )
  {
    if ( item->no_drop() )
    {
      send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
      return false;
    }
    if ( gamestate.system_hooks.can_trade )
    {
      if ( !gamestate.system_hooks.can_trade->call( new Module::ECharacterRefObjImp( client->chr ),
                                                    new Module::ECharacterRefObjImp( dropon ),
                                                    new Module::EItemRefObjImp( item ) ) )
      {
        send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
        return false;
      }
    }
    bool res = open_trade_window( client, item, dropon );
    if ( !res )
      send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
    return res;
  }

  Mobile::NPC* npc = static_cast<Mobile::NPC*>( dropon );
  if ( !npc->can_accept_event( EVID_ITEM_GIVEN ) )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
    return false;
  }
  if ( item->no_drop() && !npc->no_drop_exception() )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
    return false;
  }

  UContainer* cont = find_giveitem_container( item, slotIndex );
  if ( cont == nullptr )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
    return false;
  }

  if ( !cont->can_add_to_slot( slotIndex ) )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
    return false;
  }

  client->pause();

  send_remove_object_to_inrange( item );

  if ( !Items::relocate( *item,
                         Items::InContainer{ cont, cont->get_random_location(), slotIndex } ) )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
    client->restart();
    return false;
  }

  npc->send_event( new Module::ItemGivenEvent( client->chr, item, npc ) );

  client->restart();

  return true;
}

// target_serial should indicate a character, or a container, but not a pile.
bool drop_item_on_object( Network::Client* client, Items::Item* item, u32 target_serial,
                          u8 slotIndex, const GottenItem& gotten )
{
  ItemRef itemref( item );
  UContainer* cont = nullptr;
  if ( IsCharacter( target_serial ) )
  {
    if ( target_serial == client->chr->serial )
    {
      cont = client->chr->backpack();
    }
    else
    {
      return drop_item_on_mobile( client, item, target_serial, slotIndex );
    }
  }

  if ( cont == nullptr )
  {
    cont = find_legal_container( client->chr, target_serial );
  }

  if ( cont == nullptr )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
    return false;
  }
  if ( item->no_drop() && !cont->no_drop_exception() )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_UNKNOWN );
    return false;
  }
  if ( !client->chr->can_reach( cont, 2 ) && !client->chr->can_moveanydist() )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_TOO_FAR_AWAY );
    return false;
  }
  if ( !client->chr->stored_realm()->has_los( *client->chr, *cont->toplevel_owner() ) )
  {
    send_item_move_failure( client, MOVE_ITEM_FAILURE_OUT_OF_SIGHT );
    return false;
  }

  if ( item->stackable() )
  {
    for ( UContainer::const_iterator itr = cont->begin(); itr != cont->end(); ++itr )
    {
      Items::Item* exitem = *itr;
      if ( exitem->can_add_to_self( *item, false ) )
      {
        if ( cont->can_add( *item ) )
        {
          if ( cont->can_insert_increase_stack( client->chr, UContainer::MT_PLAYER, exitem,
                                                item->getamount(), item ) )
          {
            if ( item->orphan() )
              return true;
            u16 amtadded = item->getamount();
            exitem->add_to_self( item );
            update_item_to_inrange( exitem );
            exitem->increv_send_object_recursive();

            cont->on_insert_increase_stack( client->chr, UContainer::MT_PLAYER, exitem, amtadded );

            return true;
          }
        }
        return false;
      }
    }
  }

  auto contpos = cont->get_random_location();

  return place_item_in_container( client, item, cont, contpos, slotIndex, gotten );
}

/* DROP_ITEM messages come in a couple varieties:

    1)  Dropping an item on another object, or a person:
    item_serial: serial number of item to drop
    x: 0xFFFF
    y: 0xFFFF
    z: 0
    target_serial: serial number of item or character to drop on.

    2)  Dropping an item on the ground:
    item_serial: serial number of item to drop
    x,y,z: position
    target_serial: 0xFFFFFFFF

    3)  Placing an item in a container, or in an existing pile:
    item_serial: serial number of item to drop
    x: x-position
    y: y-position
    z: 0
    target_serial: serial number of item or character or pile to drop on.
    */

/*
    Name:       drop_item
    Details:    Original version of packet is supported by this function.
    Access:     public
    Qualifier:
    Parameter:  Client * client
    Parameter:  PKTIN_08_V1 * msg
    */
void drop_item( Network::Client* client, PKTIN_08_V1* msg )
{
  u32 item_serial = cfBEu32( msg->item_serial );
  auto pos = Pos3d( cfBEu16( msg->x ), cfBEu16( msg->y ), msg->z );
  u32 target_serial = cfBEu32( msg->target_serial );

  GottenItem info = client->chr->gotten_item();
  Items::Item* item = info.item();
  if ( item == nullptr )
  {
    SuspiciousActs::DropItemButNoneGotten( client, item_serial );
    return;
  }
  if ( item->serial != item_serial )
  {
    SuspiciousActs::DropItemOtherThanGotten( client, item_serial, item->serial );
    // The item this drop names is not the one being held, so the held one has no drop to give it
    // a home: hand it back to where it came from. Releasing only the item's half of the cursor
    // link left it detached from every registry, with the character still holding the ticket.
    client->chr->clear_gotten_item();
    return;
  }
  release_gotten_item( client->chr );

  bool res;
  if ( target_serial == 0xFFffFFffLu )
  {
    res = drop_item_on_ground( client, item, pos );
  }
  else if ( pos.x() == 0xFFFF )
  {
    res = drop_item_on_object( client, item, target_serial, 0, info );
  }
  else
  {
    Multi::UMulti* multi = system_find_multi( target_serial );

    if ( multi != nullptr )
      res = drop_item_on_ground( client, item, pos + Vec2d( multi->x(), multi->y() ) );
    else
      res = place_item( client, item, target_serial, pos.xy(), 0, info );
  }

  // Nothing to clear on the way out: the item left the cursor above, and the drop paths never put
  // it back on one. Clearing in-use here would also throw away a reservation an insert script had
  // just taken out on the item.
  if ( !res && !item->orphan() )
    info.undo( client->chr );
  send_full_statmsg( client, client->chr );
  send_trade_ledger( client->chr );
}


/*
    Name:       drop_item_v2
    Details:    This is used for the version of the packet introduced in clients 6.0.1.7 2D and
   UO:KR+ to support Slots
    Access:     public
    Qualifier:
    Parameter:  Client * client
    Parameter:  PKTIN_08_V2 * msg
    */
void drop_item_v2( Network::Client* client, PKTIN_08_V2* msg )
{
  u32 item_serial = cfBEu32( msg->item_serial );
  auto pos = Pos3d( cfBEu16( msg->x ), cfBEu16( msg->y ), msg->z );
  u8 slotIndex = msg->slotindex;
  u32 target_serial = cfBEu32( msg->target_serial );

  GottenItem info = client->chr->gotten_item();
  Items::Item* item = info.item();
  if ( item == nullptr )
  {
    SuspiciousActs::DropItemButNoneGotten( client, item_serial );
    return;
  }
  if ( item->serial != item_serial )
  {
    SuspiciousActs::DropItemOtherThanGotten( client, item_serial, item->serial );
    client->chr->clear_gotten_item();
    return;
  }
  release_gotten_item( client->chr );

  bool res;
  if ( target_serial == 0xFFffFFffLu )
  {
    res = drop_item_on_ground( client, item, pos );
  }
  else if ( pos.x() == 0xFFFF )
  {
    res = drop_item_on_object( client, item, target_serial, slotIndex, info );
  }
  else
  {
    Multi::UMulti* multi = system_find_multi( target_serial );

    if ( multi != nullptr )
      res = drop_item_on_ground( client, item, pos + Vec2d( multi->x(), multi->y() ) );
    else
      res = place_item( client, item, target_serial, pos.xy(), 0, info );
  }

  if ( !res && !item->orphan() )
    info.undo( client->chr );

  if ( res )
  {
    Network::PktHelper::PacketOut<Network::PktOut_29> drop_msg;
    drop_msg.Send( client );
  }

  send_full_statmsg( client, client->chr );
  send_trade_ledger( client->chr );
}

void return_traded_items( Mobile::Character* chr )
{
  UContainer* cont = chr->trade_container();
  UContainer* bp = chr->backpack();
  if ( cont == nullptr || bp == nullptr )
    return;

  // An item the backpack will not take goes to the character's feet. The whole trade window still
  // has to be emptied either way, so this never gives up on the items behind it.
  auto to_feet = [chr]( Items::Item* item )
  {
    if ( Items::place_at( *item, chr->pos() ) )
      send_item_moved( item, item->pos() );
  };

  Mobile::Character* partner = chr->trading_with();

  UContainer::Contents tmp;
  cont->extract( tmp );
  while ( !tmp.empty() )
  {
    Items::Item* item = tmp.back();
    tmp.pop_back();

    ItemRef itemref( item );
    // The next trade uses the same container serials, so an item the partner's client keeps would
    // show up there again. Sent first: at the feet, the partner has to see the item.
    if ( partner != nullptr )
      send_remove_object( partner->client, item );
    if ( bp->can_add( *item ) && bp->can_insert_add_item( chr, UContainer::MT_CORE_MOVED, item ) )
    {
      if ( item->orphan() )
      {
        continue;
      }
      if ( !Items::move_into( *item, *bp ) )
      {
        to_feet( item );
        continue;
      }
      if ( chr->client )
        send_put_in_container( chr->client, item );
      bp->on_insert_add_item( chr, UContainer::MT_CORE_MOVED, item );
    }
    else
    {
      to_feet( item );
    }
  }
}


void cancel_trade( Mobile::Character* chr1 )
{
  Mobile::Character* chr2 = chr1->trading_with();

  return_traded_items( chr1 );
  chr1->trading_with( nullptr );
  chr1->clear_trade_currency();

  if ( chr1->client )
  {
    Network::PktHelper::PacketOut<Network::PktOut_6F> msg;
    msg->WriteFlipped<u16>( 17u );  // no name
    msg->Write<u8>( PKTBI_6F::ACTION_CANCEL );
    msg->Write<u32>( chr1->trade_container()->serial_ext );
    msg->offset += 9;  // u32 cont1_serial, cont2_serial, u8 havename
    msg.Send( chr1->client );
    send_full_statmsg( chr1->client, chr1 );
  }

  if ( chr2 )
  {
    return_traded_items( chr2 );
    chr2->trading_with( nullptr );
    chr2->clear_trade_currency();
    if ( chr2->client )
    {
      Network::PktHelper::PacketOut<Network::PktOut_6F> msg;
      msg->WriteFlipped<u16>( 17u );  // no name
      msg->Write<u8>( PKTBI_6F::ACTION_CANCEL );
      msg->Write<u32>( chr2->trade_container()->serial_ext );
      msg->offset += 9;  // u32 cont1_serial, cont2_serial, u8 havename
      msg.Send( chr2->client );
      send_full_statmsg( chr2->client, chr2 );
    }
  }
}

void send_trade_statuses( Mobile::Character* chr )
{
  unsigned int stat1 = chr->trade_accepted() ? 1 : 0;
  unsigned int stat2 = chr->trading_with()->trade_accepted() ? 1 : 0;

  Network::PktHelper::PacketOut<Network::PktOut_6F> msg;
  msg->WriteFlipped<u16>( 17u );  // no name
  msg->Write<u8>( PKTBI_6F::ACTION_STATUS );
  msg->Write<u32>( chr->trade_container()->serial_ext );
  msg->WriteFlipped<u32>( stat1 );
  msg->WriteFlipped<u32>( stat2 );
  msg->offset++;  // u8 havename
  Network::transmit( chr->client, &msg->buffer, msg->offset );
  msg->offset = 4;
  msg->Write<u32>( chr->trading_with()->trade_container()->serial_ext );
  msg->WriteFlipped<u32>( stat2 );
  msg->WriteFlipped<u32>( stat1 );
  msg->offset++;
  msg.Send( chr->trading_with()->client );
}


namespace
{
struct TradeCurrency
{
  u32 gold = 0;
  u32 platinum = 0;
};

// How long an accept is ignored after the other side lowered its offer. The accept packet does not
// say what was accepted, so this covers a click made while the client still showed the old amount.
constexpr polclock_t TRADE_ACCEPT_DELAY = POLCLOCKS_PER_SEC;

// The packet carries a u32, but the amounts also pass through scripts, whose integers are signed.
constexpr u32 MAX_TRADE_CURRENCY = static_cast<u32>( std::numeric_limits<s32>::max() );

bool trade_currency_enabled( const Network::Client* client )
{
  return settingsManager.ssopt.enable_trade_currency && client != nullptr &&
         ( client->ClientType & Network::CLIENTTYPE_704565 ) != 0;
}

// Reads one amount out of a hook's struct. A member the hook did not name leaves the amount alone.
void struct_amount( Bscript::BStruct* info, const char* name, u32* amount )
{
  const Bscript::BObjectImp* imp = info->FindMember( name );
  if ( imp == nullptr )
    return;

  double value;
  if ( imp->isa( Bscript::BObjectImp::OTLong ) )
    value = static_cast<const Bscript::BLong*>( imp )->value();
  else if ( imp->isa( Bscript::BObjectImp::OTDouble ) )
    value = static_cast<const Bscript::Double*>( imp )->value();
  else
    value = 0;

  if ( !( value > 0 ) )  // also true for NaN, which no integer can hold
    *amount = 0;
  else
    *amount = value >= MAX_TRADE_CURRENCY ? MAX_TRADE_CURRENCY : static_cast<u32>( value );
}

Bscript::BStruct* make_currency_struct( const TradeCurrency& amounts )
{
  auto* info = new Bscript::BStruct;
  info->addMember( "gold", new Bscript::BLong( amounts.gold ) );
  info->addMember( "platinum", new Bscript::BLong( amounts.platinum ) );
  return info;
}

u32 gold_carried( Mobile::Character* chr )
{
  UContainer* bp = chr->backpack();
  if ( bp == nullptr )
    return 0;
  return std::min<u32>( bp->find_sumof_objtype_noninuse( UOBJ_GOLD_COIN ), MAX_TRADE_CURRENCY );
}

// What this character may offer. There is no platinum item: only a TradeCurrencyBalance hook knows
// of any.
TradeCurrency trade_currency_balance( Mobile::Character* chr )
{
  TradeCurrency amounts{ gold_carried( chr ), 0 };

  if ( gamestate.system_hooks.trade_currency_balance != nullptr )
  {
    Bscript::BObject obj = gamestate.system_hooks.trade_currency_balance->call_object(
        new Module::ECharacterRefObjImp( chr ) );
    if ( Bscript::BStruct* info = obj.impptr_if<Bscript::BStruct>(); info != nullptr )
    {
      struct_amount( info, "gold", &amounts.gold );
      struct_amount( info, "platinum", &amounts.platinum );
    }
  }

  // Only the OnTradeComplete hook can hand platinum over, so without one none may be offered.
  if ( gamestate.system_hooks.on_trade_complete == nullptr )
    amounts.platinum = 0;

  return amounts;
}

TradeCurrency trade_currency_offered( Mobile::Character* chr )
{
  return { chr->trade_gold(), chr->trade_platinum() };
}

void send_trade_currency( Mobile::Character* to, u8 action, u32 cont_serial,
                          const TradeCurrency& amounts )
{
  if ( !trade_currency_enabled( to->client ) )
    return;

  Network::PktHelper::PacketOut<Network::PktOut_6F> msg;
  msg->WriteFlipped<u16>( 17u );  // no name
  msg->Write<u8>( action );
  msg->Write<u32>( cont_serial );
  msg->WriteFlipped<u32>( amounts.gold );
  msg->WriteFlipped<u32>( amounts.platinum );
  msg->offset++;  // u8 havename
  msg.Send( to->client );
}

// What the backpack refuses lands at the character's feet, as in return_traded_items().
void give_to_backpack( Mobile::Character* chr, Items::Item* item )
{
  UContainer* bp = chr->backpack();
  ItemRef itemref( item );

  if ( bp != nullptr )
  {
    // The CanInsert script can destroy or move the pile.
    Items::Item* stack = bp->find_addable_stack( item );
    ItemRef stackref( stack );
    if ( stack != nullptr &&
         bp->can_insert_increase_stack( chr, UContainer::MT_CORE_MOVED, stack, item->getamount(),
                                        item ) &&
         !item->orphan() && !stack->orphan() && stack->container() == bp )
    {
      u16 added = item->getamount();
      stack->add_to_self( item );  // destroys item
      update_item_to_inrange( stack );
      bp->on_insert_increase_stack( chr, UContainer::MT_CORE_MOVED, stack, added );
      return;
    }

    if ( !item->orphan() && bp->can_add( *item ) &&
         bp->can_insert_add_item( chr, UContainer::MT_CORE_MOVED, item ) && !item->orphan() &&
         Items::move_into( *item, *bp ) )
    {
      if ( chr->client != nullptr )
        send_put_in_container( chr->client, item );
      bp->on_insert_add_item( chr, UContainer::MT_CORE_MOVED, item );
      return;
    }
  }

  if ( !item->orphan() && Items::place_at( *item, chr->pos() ) )
    send_item_moved( item, item->pos() );
}

// Moves less than the amount if an insert script takes coins from the sender on the way.
void move_trade_gold( Mobile::Character* from, Mobile::Character* to, u32 amount )
{
  while ( amount != 0 )
  {
    // Looked up every time: the insert scripts can replace the backpack.
    UContainer* frombp = from->backpack();
    Items::Item* stack =
        frombp != nullptr ? frombp->find_objtype_noninuse( UOBJ_GOLD_COIN ) : nullptr;
    if ( stack == nullptr )
      break;

    u16 take = static_cast<u16>( std::min<u32>( amount, stack->getamount() ) );
    Items::Item* coins;
    if ( take == stack->getamount() )
    {
      coins = stack->clone();
      destroy_item( stack );
    }
    else
    {
      coins = stack->remove_part_of_stack( take );
      update_item_to_inrange( stack );
    }
    if ( coins == nullptr )
      break;

    amount -= take;
    give_to_backpack( to, coins );
  }

  if ( amount != 0 )
    POLLOG_ERRORLN( "Trade paid short: {} gold offered by {:#x} to {:#x} was gone.", amount,
                    from->serial, to->serial );
}
}  // namespace

// Tells a character's own client how much it may offer.
void send_trade_ledger( Mobile::Character* chr )
{
  // Checked before the balance is asked for: that runs a script.
  if ( !chr->is_trading() || !trade_currency_enabled( chr->client ) )
    return;
  send_trade_currency( chr, PKTBI_6F::ACTION_UPDATE_LEDGER, chr->trade_container()->serial_ext,
                       trade_currency_balance( chr ) );
}

// Tells the partner what this character offers. The packet names the receiving client's own trade
// container.
void send_trade_offer( Mobile::Character* chr )
{
  Mobile::Character* partner = chr->trading_with();
  if ( partner == nullptr )
    return;
  send_trade_currency( partner, PKTBI_6F::ACTION_UPDATE_GOLD,
                       partner->trade_container()->serial_ext, trade_currency_offered( chr ) );
}

// Nothing leaves the backpack here. The offer is checked again when the trade completes.
void set_trade_currency( Mobile::Character* chr, u32 gold, u32 platinum )
{
  if ( !chr->is_trading() )
    return;

  TradeCurrency balance = trade_currency_balance( chr );
  if ( !chr->is_trading() )  // the balance hook can close the window
    return;
  bool clamped = false;
  if ( gold > balance.gold )
  {
    gold = balance.gold;
    clamped = true;
  }
  if ( platinum > balance.platinum )
  {
    platinum = balance.platinum;
    clamped = true;
  }

  if ( chr->trade_gold() != gold || chr->trade_platinum() != platinum )
  {
    if ( gold < chr->trade_gold() || platinum < chr->trade_platinum() )
      chr->trading_with()->trade_accept_after( polclock() + TRADE_ACCEPT_DELAY );
    chr->trade_gold( gold );
    chr->trade_platinum( platinum );

    // Changing the offer invalidates an accept of either side, the same way adding an item does.
    chr->trade_accepted( false );
    chr->trading_with()->trade_accepted( false );
    send_trade_statuses( chr );

    send_trade_offer( chr );
  }

  // No packet writes the client's entry boxes, so only its balance can be corrected.
  if ( clamped )
    send_trade_ledger( chr );
}

Bscript::BObjectImp* get_trade_currency( Mobile::Character* chr )
{
  if ( !chr->is_trading() )
    return new Bscript::BError( "That has no active tradewindow" );
  return make_currency_struct( trade_currency_offered( chr ) );
}

namespace
{
// What is left to do for a trade both sides have accepted.
enum class TradeSettlement
{
  MoveGold,   // swap the items and move the offered gold
  ItemsOnly,  // swap the items, the OnTradeComplete hook settled the currency
  Retry,      // an offer is no longer covered, the window stays open
  Changed,    // the OnTradeComplete hook changed an offer, both sides have to accept again
  Cancel,     // the OnTradeComplete hook refused the trade
  Closed      // a hook closed the window
};

TradeSettlement settle_trade_currency( Mobile::Character* chr1, Mobile::Character* chr2 )
{
  TradeCurrency offer1 = trade_currency_offered( chr1 );
  TradeCurrency offer2 = trade_currency_offered( chr2 );
  bool has_currency = ( offer1.gold | offer1.platinum | offer2.gold | offer2.platinum ) != 0;

  // The offered coins stay in the backpack, so they can be gone by the time both accept.
  if ( has_currency )
  {
    TradeCurrency bal1 = trade_currency_balance( chr1 );
    TradeCurrency bal2 = trade_currency_balance( chr2 );
    if ( chr1->trading_with() != chr2 )  // the balance hook can close the window
      return TradeSettlement::Closed;
    if ( offer1.gold > bal1.gold || offer1.platinum > bal1.platinum || offer2.gold > bal2.gold ||
         offer2.platinum > bal2.platinum )
      return TradeSettlement::Retry;
  }

  if ( gamestate.system_hooks.on_trade_complete == nullptr )
    return TradeSettlement::MoveGold;

  int result = gamestate.system_hooks.on_trade_complete->call_long(
      new Module::ECharacterRefObjImp( chr1 ), new Module::ECharacterRefObjImp( chr2 ),
      make_currency_struct( offer1 ), make_currency_struct( offer2 ) );

  if ( chr1->trading_with() != chr2 )
    return TradeSettlement::Closed;
  if ( result == 0 )
    return TradeSettlement::Cancel;
  if ( chr1->trade_gold() != offer1.gold || chr1->trade_platinum() != offer1.platinum ||
       chr2->trade_gold() != offer2.gold || chr2->trade_platinum() != offer2.platinum )
    return TradeSettlement::Changed;
  return result == 2 ? TradeSettlement::ItemsOnly : TradeSettlement::MoveGold;
}

// Takes both accepts back and leaves the window open, so the offer can be corrected.
void reopen_trade( Mobile::Character* chr1, Mobile::Character* chr2 )
{
  chr1->trade_accepted( false );
  chr2->trade_accepted( false );
  send_trade_statuses( chr1 );

  for ( Mobile::Character* chr : { chr1, chr2 } )
  {
    send_trade_ledger( chr );
    if ( chr->client != nullptr )
      send_sysmessage( chr->client,
                       "The offered amount is no longer available, so the trade was not "
                       "completed." );
  }
}

void complete_trade( Mobile::Character* chr1, Mobile::Character* chr2 )
{
  UContainer* cont1 = chr1->trade_container();
  UContainer* cont2 = chr2->trade_container();
  if ( !cont1->can_swap( *cont2 ) )
  {
    POLLOG_ERRORLN( "Can't swap trade containers: ic0={},w0={}, ic1={},w1={}", cont1->item_count(),
                    cont1->weight(), cont2->item_count(), cont2->weight() );
    return;
  }

  TradeCurrency offer1 = trade_currency_offered( chr1 );
  TradeCurrency offer2 = trade_currency_offered( chr2 );
  TradeSettlement settlement = settle_trade_currency( chr1, chr2 );
  switch ( settlement )
  {
  case TradeSettlement::Retry:
    reopen_trade( chr1, chr2 );
    return;
  case TradeSettlement::Cancel:
    cancel_trade( chr1 );
    return;
  case TradeSettlement::Changed:  // setting an offer has already taken both accepts back
  case TradeSettlement::Closed:
    return;
  case TradeSettlement::MoveGold:
  case TradeSettlement::ItemsOnly:
    break;
  }

  // A balance hook can allow more gold than the backpack holds, and the core only moves coins.
  if ( settlement == TradeSettlement::MoveGold &&
       ( offer1.gold > gold_carried( chr1 ) || offer2.gold > gold_carried( chr2 ) ) )
  {
    POLLOG_ERRORLN(
        "Trade cancelled: the offered gold is not in the backpack. OnTradeComplete has to move "
        "it and return 2." );
    cancel_trade( chr1 );
    return;
  }

  // The hook can have put more items into the windows.
  if ( !cont1->can_swap( *cont2 ) )
  {
    cancel_trade( chr1 );
    return;
  }

  // Items first: moving the gold runs the insert scripts of the backpacks, and one of them can
  // close the window.
  cont1->swap( *cont2 );
  if ( settlement == TradeSettlement::MoveGold )
  {
    move_trade_gold( chr1, chr2, offer1.gold );
    move_trade_gold( chr2, chr1, offer2.gold );
  }
  if ( chr1->trading_with() == chr2 )
    cancel_trade( chr1 );
}
}  // namespace

void change_trade_status( Mobile::Character* chr, bool set )
{
  if ( set && !timer_expired( chr->trade_accept_after(), polclock() ) )
    set = false;
  chr->trade_accepted( set );
  send_trade_statuses( chr );
  if ( chr->trade_accepted() && chr->trading_with()->trade_accepted() )
    complete_trade( chr, chr->trading_with() );
}

void handle_secure_trade_msg( Network::Client* client, PKTBI_6F* msg )
{
  if ( !client->chr->is_trading() )
    return;
  switch ( msg->action )
  {
  case PKTBI_6F::ACTION_CANCEL:
    INFO_PRINTLN_TRACE( 5 )( "Cancel secure trade" );
    cancel_trade( client->chr );
    break;

  case PKTBI_6F::ACTION_STATUS:
    bool set;
    set = msg->cont1_serial ? true : false;
    if ( set )
    {
      INFO_PRINTLN_TRACE( 5 )( "Set secure trade indicator" );
    }
    else
    {
      INFO_PRINTLN_TRACE( 5 )( "Clear secure trade indicator" );
    }
    change_trade_status( client->chr, set );
    break;

  case PKTBI_6F::ACTION_UPDATE_GOLD:
    if ( !trade_currency_enabled( client ) )
      break;
    // The receive buffer is not cleared between messages: past the end of a short packet are the
    // bytes of an earlier one.
    if ( cfBEu16( msg->msglen ) < PKTBI_6F::CURRENCY_MSGLEN_IN )
    {
      INFO_PRINTLN_TRACE( 5 )( "Short secure trade currency packet: {}", cfBEu16( msg->msglen ) );
      break;
    }
    INFO_PRINTLN_TRACE( 5 )( "Update secure trade currency" );
    set_trade_currency( client->chr, cfBEu32( msg->cont1_serial ), cfBEu32( msg->cont2_serial ) );
    break;

  default:
    INFO_PRINTLN_TRACE( 5 )( "Unknown secure trade action: {}", (int)msg->action );
    break;
  }
}

void cancel_all_trades()
{
  for ( auto& client : networkManager.clients )
  {
    if ( client->ready && client->chr )
    {
      Mobile::Character* chr = client->chr;
      if ( chr->is_trading() )
        cancel_trade( chr );
    }
  }
}
}  // namespace Pol::Core
