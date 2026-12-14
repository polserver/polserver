// NPC combat helpers shared by the tests of this package. Each NPC reports to the
// calling test through its #TestPid cprop.
use uo;
use os;

include "testutil";
include "sysevent";

const BOW := 0x40A001;
const ARROW := 0x40A000;
const SHIELD := 0x40A002;
const BACKPACK := 0xE75;

function make_npc( resmgr, name, x )
  var npc := resmgr.CreateNPCFromTemplate( ":testattack:test_attack", x, 120, 0 );
  if ( !npc )
    return ret_error( $"could not create {name}: {npc}" );
  endif
  npc.hitchance_mod := 1000;
  SetName( npc, name );
  SetObjProperty( npc, "#TestPid", GetPid() );
  // the ai script starts on a later tick, and an event sent before then is lost
  var deadline := ReadMillisecondClock() + 2000;
  while ( !npc.process && ReadMillisecondClock() < deadline )
    sleepms( 10 );
  endwhile
  if ( !npc.process )
    return ret_error( $"the ai script of {name} did not start" );
  endif
  return npc;
endfunction

function equip_new( resmgr, npc, objtype )
  var item := resmgr.CreateItemAtLocation( npc.x, npc.y, npc.z, objtype );
  if ( !item )
    return ret_error( $"could not create 0x{objtype:x}: {item}" );
  endif
  var res := EquipItem( npc, item );
  if ( !res )
    return ret_error( $"could not equip 0x{objtype:x}: {res}" );
  endif
  return item;
endfunction

// The next hit landed by the named attacker, or an error once the timeout passes.
function next_hit_by( name, timeout := 5 )
  var deadline := ReadMillisecondClock() + timeout * 1000;
  while ( ReadMillisecondClock() < deadline )
    var ev := Wait_For_Event( 1 );
    if ( ev && ev.type == "HIT" && ev.attacker.name == name )
      return ev;
    endif
  endwhile
  return ret_error( $"{name} landed no hit within {timeout}s" );
endfunction

// The ai reports what SetOpponent answered, so a refusal shows here rather than as no swing.
function engage( attacker, defender )
  Clear_Event_Queue();
  attacker.process.sendevent( struct{ type := "set_opponent", source := defender } );
  var deadline := ReadMillisecondClock() + 5000;
  while ( ReadMillisecondClock() < deadline )
    var ev := Wait_For_Event( 1 );
    if ( ev && ev.type == "set_opponent_result" )
      if ( !ev.result )
        return ret_error( $"SetOpponent refused: {ev.errortext}" );
      endif
      return 1;
    endif
  endwhile
  return ret_error( "the ai never answered set_opponent" );
endfunction

function disengage( npc )
  npc.process.sendevent( struct{ type := SYSEVENT_DISENGAGED } );
endfunction
