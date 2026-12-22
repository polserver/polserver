// Shared state and helpers for the secure trade window tests.
//
// The window only exists while both characters have an active client, so every
// one of those tests drives the two test clients. Both characters are parked next
// to each other: AllowMovingTrade is off in the test shard, which cancels a trade
// as soon as the two walk more than 3 tiles apart.

use os;
use uo;

include "testutil";
include "communication";
include "clientpkt";

var char;
var char2;

var clientcon := getClientConnection();

// Finds the two client characters and parks them next to each other. To be
// called from the program of every trade test file.
function trade_setup()
  var a := FindAccount( "testclient0" );
  char := a.getcharacter( 1 );
  if ( !char )
    return ret_error( "Could not find char at slot 1" );
  endif
  a := FindAccount( "testclient1" );
  char2 := a.getcharacter( 1 );
  if ( !char2 )
    return ret_error( "Could not find char2 at slot 1" );
  endif

  // one at a time: waitForClient() throws away the events of the other client
  MoveObjectToLocation( char2, 101, 50, 0, flags := MOVEOBJECT_FORCELOCATION );
  var res := wait_for_own_create( 1 );
  if ( !res )
    return res;
  endif
  MoveObjectToLocation( char, 100, 50, 0, flags := MOVEOBJECT_FORCELOCATION );
  return wait_for_own_create( 0 );
endfunction

// Opens a trade window and returns the init event of both clients.
function open_trade()
  close_trades();

  Clear_Event_Queue();
  var res := SecureTradeWin( char, char2 );
  if ( !res )
    return ret_error( $"Could not open the trade window: {res}" );
  endif

  return wait_for_trades( TRADE_ACTION_INIT );
endfunction

// Closes whatever window is open and waits for both clients to hear about it. A
// case that failed halfway through leaves one behind, and the core refuses to
// open a second one for the same character. Cancelling one side cancels the
// other, so one call is enough.
//
// The waiting matters: the cancel travels through the test client, and a case
// that asserts the clients are told nothing would otherwise catch the tail of
// the one before it.
function close_trades()
  var open := char.tradewindow or char2.tradewindow;
  if ( char.tradewindow )
    CloseTradeWindow( char );
  elseif ( char2.tradewindow )
    CloseTradeWindow( char2 );
  endif
  if ( open )
    wait_for_trades( TRADE_ACTION_CANCEL );
  endif
  Clear_Event_Queue();
endfunction

// Waits for a trade window event of the given action on both clients and returns
// the two of them, client 0 first. Every action of the window is sent to both
// sides, and which of the two arrives first is not fixed, so they have to be
// collected in one loop - waiting for them one after the other would throw the
// event of the client not waited for away.
//
// Offering an item sends three status updates of its own, and those are still on
// their way through the test client when the next step clears the event queue,
// so the accept indicators are waited for by value, not just by action. Pass a
// struct{ cont1, cont2 } per client to do so, 0 to take any.
function wait_for_trades( action, expected := 0, expected2 := 0, timeout := 10 )
  var wanted := { expected, expected2 };
  var found := { 0, 0 };
  var deadline := ReadMillisecondClock() + timeout * 1000;

  while ( ReadMillisecondClock() < deadline )
    var ev := Wait_For_Event( 1 );
    if ( !ev or ev.type != EVT_TRADE or ev.action != action )
      continue;
    endif
    // the client events come out of UnpackJson, so every number in them is a
    // Double - and indexing an array with one of those hands back the whole
    // array instead of the element
    var idx := CInt( ev.id ) + 1;
    if ( idx < 1 or idx > 2 or found[idx] )
      continue;
    endif
    var expect := wanted[idx];
    if ( expect and ( ev.cont1 != expect.cont1 or ev.cont2 != expect.cont2 ) )
      continue;
    endif
    found[idx] := ev;
    if ( found[1] and found[2] )
      return found;
    endif
  endwhile

  var missing := found[1] ? 1 : 0;
  var expect := wanted[missing + 1];
  if ( expect )
    return ret_error( $"client {missing} never saw the trade indicators {expect.cont1}/{expect.cont2} within {timeout}s" );
  endif
  return ret_error( $"client {missing} received no trade action {action} within {timeout}s" );
endfunction

// Asserts neither client hears about the trade window. One barrier each, since
// either client being told is the failure.
function wait_for_no_trade()
  var res := no_event_before_sync( sync_con(), 0, { EVT_TRADE },
      @( ev ) { return $"was told about the trade window: action {ev.action}"; } );
  if ( !res )
    return res;
  endif
  return no_event_before_sync( sync_con(), 1, { EVT_TRADE },
      @( ev ) { return $"was told about the trade window: action {ev.action}"; } );
endfunction

// Accepts or un-accepts the trade for the given client. Only a client can do
// this, there is no module function for it.
function send_accept( id, flag )
  clientcon.sendevent( struct{ todo := "trade",
                               arg := struct{ action := TRADE_ACTION_STATUS, flag := flag },
                               id := id } );
endfunction

function send_trade_cancel( id )
  clientcon.sendevent( struct{ todo := "trade", arg := struct{
                                                action := TRADE_ACTION_CANCEL }, id := id } );
endfunction

// Offers gold and platinum in the running trade, what the currency boxes of the
// trade window do. Only a client can do this; SetTradeCurrencyOffer is the module
// function that does the same thing from the other side.
function send_trade_currency( id, gold, platinum := 0 )
  clientcon.sendevent( struct{ todo := "trade",
                               arg := struct{ action := TRADE_ACTION_UPDATE_GOLD,
                                              gold := gold, platinum := platinum },
                               id := id } );
endfunction

// Makes the core read the client as another version. The barrier is answered behind the version
// packet, so the core has read it by then.
//
// A caller has to put the old version back: it decides the shape of many packets, for every case
// that runs afterwards.
function set_client_version( id, chr, version )
  var res := send_client_packet( clientcon, id, struct{ packet := "version", text := version } );
  if ( !res )
    return res;
  endif
  res := client_sync( clientcon, id );
  if ( !res )
    return res;
  endif
  if ( chr.clientversion != version )
    return ret_error( $"client {id} is at version {chr.clientversion}, not {version}" );
  endif
  return 1;
endfunction

// The currency amounts a client event carries, or 0 for any other event.
function currency_of( ev )
  if ( !ev or ev.type != EVT_TRADE )
    return 0;
  endif
  if ( ev.action != TRADE_ACTION_UPDATE_GOLD and ev.action != TRADE_ACTION_UPDATE_LEDGER )
    return 0;
  endif
  // Numbers in client events are Doubles. cont1/cont2 are the two amounts for these actions.
  return struct{ id := CInt( ev.id ), action := CInt( ev.action ),
                 gold := CInt( ev.cont1 ), platinum := CInt( ev.cont2 ) };
endfunction

// Collects the currency events of both clients until as many as wanted have come in. One change
// to the window can send several, and waiting for them one by one would drop the others.
function collect_currency( wanted, timeout := 5 )
  var found := array{};
  var deadline := ReadMillisecondClock() + timeout * 1000;
  while ( found.size() < wanted )
    var remaining := deadline - ReadMillisecondClock();
    if ( remaining <= 0 )
      break;
    endif
    var amounts := currency_of( Wait_For_Event( remaining / 1000.0 ) );
    if ( amounts )
      found.append( amounts );
    endif
  endwhile
  return found;
endfunction

// Everything about currency the two clients are sent for what either has done so far. A packet one
// client sent can produce one for the other, so client 0 is synchronised again after client 1.
function currency_before_sync( timeout := 5 )
  var found := array{};
  foreach id in ( { 0, 1, 0 } )
    var token := sync_send( clientcon, id );
    if ( !token )
      return token;
    endif
    var deadline := ReadMillisecondClock() + timeout * 1000;
    while ( 1 )
      var remaining := deadline - ReadMillisecondClock();
      if ( remaining <= 0 )
        return ret_error( $"client {id} never answered the barrier" );
      endif
      var ev := Wait_For_Event( remaining / 1000.0 );
      if ( ev and ev.type == EVT_SYNC and ev.token == token )
        break;
      endif
      var amounts := currency_of( ev );
      if ( amounts )
        found.append( amounts );
      endif
    endwhile
  endforeach
  return found;
endfunction

// Looks for one currency event in what collect_currency() gathered.
function has_currency( events, id, action, gold, platinum := 0 )
  foreach ev in ( events )
    if ( ev.id == id and ev.action == action and ev.gold == gold and ev.platinum == platinum )
      return 1;
    endif
  endforeach
  return 0;
endfunction

// Names what collect_currency() gathered, for the message of a case that did not
// find what it was looking for.
function currency_events_str( events )
  var parts := array{};
  foreach ev in ( events )
    parts.append( $"client {ev.id} action {ev.action} {ev.gold}/{ev.platinum}" );
  endforeach
  if ( !parts.size() )
    return "nothing";
  endif
  return parts;
endfunction

// Drops everything the clients were already sent. Opening a window sends four currency packets of
// its own, some with the very amounts a case asserts.
function settle_trade_events()
  var events := currency_before_sync();
  Clear_Event_Queue();
  return events == error ? events : 1;
endfunction

// Asserts neither client was told a currency amount.
function wait_for_no_currency()
  var events := currency_before_sync();
  if ( events == error )
    return events;
  elseif ( events.size() )
    return ret_error( $"a client was told a trade currency amount: {currency_events_str( events )}" );
  endif
  return 1;
endfunction

// Picks an item up with client 0. There is no success answer for a lift, only a
// rejection, so this waits a moment for one not to arrive.
function lift_item( serial )
  Clear_Event_Queue();
  clientcon.sendevent( struct{ todo := "lift_item", arg := serial, id := 0 } );
  var ev := waitForClient( 0, { EVT_LIFT_ITEM } );
  if ( !ev )
    return ret_error( $"client 0 did not lift 0x{serial:x}: {ev}" );
  endif
  return no_event_before_sync( clientcon, 0, { EVT_MOVE_ITEM_REJECTED },
      @( ev ) { return $"had the lift of 0x{serial:x} rejected: reason {ev.reason}"; } );
endfunction

// Drops the item client 0 is holding onto a mobile. Does not wait for the drop
// to be approved: opening a trade window sends the init to both clients first,
// and waiting for the approval would throw those away.
function drop_on_mobile( serial, target_serial )
  Clear_Event_Queue();
  clientcon.sendevent( struct{ todo := "drop_item",
                               arg := struct{ serial := serial, x := 0xFFFF,
                                              y := 0xFFFF, z := 0, dropped_on_serial := target_serial },
                               id := 0 } );
  var ev := waitForClient( 0, { EVT_DROP_ITEM } );
  if ( !ev )
    return ret_error( $"client 0 did not drop 0x{serial:x}: {ev}" );
  endif
  return 1;
endfunction

// Drops the held item onto a mobile and expects the core to refuse it.
function drop_on_mobile_rejected( serial, target_serial )
  var res := drop_on_mobile( serial, target_serial );
  if ( !res )
    return res;
  endif
  var ev := waitForClient( 0, { EVT_MOVE_ITEM_REJECTED } );
  if ( !ev )
    return ret_error( $"dropping 0x{serial:x} on 0x{target_serial:x} was not rejected" );
  endif
  return 1;
endfunction

// Tries to pick an item up with client 0 and expects the core to refuse. The
// counterpart of lift_item(): a serial the client may not reach is answered with
// a rejection, and the reason says which of the refusals it was.
function lift_item_denied( serial, expected_reason := MOVE_ITEM_FAILURE_CANNOT_PICK_THAT_UP )
  Clear_Event_Queue();
  clientcon.sendevent( struct{ todo := "lift_item", arg := serial, id := 0 } );
  var ev := waitForClient( 0, { EVT_LIFT_ITEM } );
  if ( !ev )
    return ret_error( $"client 0 did not lift 0x{serial:x}: {ev}" );
  endif
  ev := waitForClient( 0, { EVT_MOVE_ITEM_REJECTED } );
  if ( !ev )
    return ret_error( $"lifting 0x{serial:x} was allowed" );
  endif
  if ( ev.reason != expected_reason )
    return ret_error( $"lifting 0x{serial:x} was refused with reason {ev.reason}, expected {expected_reason}" );
  endif
  return 1;
endfunction

// Drops the held item into a container, addressing it the way a client does: by
// the container's serial and a cell within its gump. A cell is what separates
// this from drop_on_mobile() above -- the core reads a drop with x 0xFFFF as
// "onto that object" and anything else as "into that container".
function drop_in_container( serial, cont_serial )
  Clear_Event_Queue();
  clientcon.sendevent( struct{ todo := "drop_item",
                               arg := struct{ serial := serial, x := 20, y := 20, z := 0,
                                              dropped_on_serial := cont_serial },
                               id := 0 } );
  var ev := waitForClient( 0, { EVT_DROP_ITEM } );
  if ( !ev )
    return ret_error( $"client 0 did not drop 0x{serial:x}: {ev}" );
  endif
  ev := waitForClient( 0, { EVT_DROP_APPROVED } );
  if ( !ev )
    return ret_error( $"dropping 0x{serial:x} into 0x{cont_serial:x} was not approved" );
  endif
  return 1;
endfunction

// The same drop, expected to be refused. A refused drop is undone by the core,
// which puts the item back rather than leaving it on the cursor, so nothing has
// to be cleaned up afterwards.
function drop_in_container_denied( serial, cont_serial )
  Clear_Event_Queue();
  clientcon.sendevent( struct{ todo := "drop_item",
                               arg := struct{ serial := serial, x := 20, y := 20, z := 0,
                                              dropped_on_serial := cont_serial },
                               id := 0 } );
  var ev := waitForClient( 0, { EVT_DROP_ITEM } );
  if ( !ev )
    return ret_error( $"client 0 did not drop 0x{serial:x}: {ev}" );
  endif
  ev := waitForClient( 0, { EVT_MOVE_ITEM_REJECTED } );
  if ( !ev )
    return ret_error( $"dropping 0x{serial:x} into 0x{cont_serial:x} was allowed" );
  endif
  return 1;
endfunction
