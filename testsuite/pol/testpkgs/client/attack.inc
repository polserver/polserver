// Attack requests from a test client. Needs testutil and communication.

use attributes;

// The core divides the swing delay by 1 + swing_speed_increase/100, so this makes
// a swing about 190ms instead of two seconds. Nothing here asserts a rate.
const ATTACK_SWING_SPEED := 900;

// Makes the character hit hard and fast until the end of the test.
function strengthen_attacker( resources, char )
  resources.AddCleanup( struct{ char := char,
                                strength := GetAttributeBaseValue( char, "Strength" ),
                                tactics := GetAttributeBaseValue( char, "Tactics" ),
                                swing_speed := char.swing_speed_increase_mod },
                        @restore_attacker );
  SetAttributeBaseValue( char, "Strength", 1000 );
  SetAttributeBaseValue( char, "Tactics", 1000 );
  char.swing_speed_increase_mod := ATTACK_SWING_SPEED;
endfunction

function restore_attacker( saved )
  SetAttributeBaseValue( saved.char, "Strength", saved.strength );
  SetAttributeBaseValue( saved.char, "Tactics", saved.tactics );
  saved.char.swing_speed_increase_mod := saved.swing_speed;
  return 1;
endfunction

// Sends an attack request for the given serial and waits for the server to
// highlight the expected object.
function send_attack( clientcon, serial, expected )
  Clear_Event_Queue();
  clientcon.sendevent( struct{ todo := "attack", arg := serial, id := 0 } );
  while ( 1 )
    var ev := waitForClient( 0, { EVT_ATTACK } );
    if ( !ev )
      return ret_error( $"No highlight of 0x{expected:x} received: {ev}" );
    endif
    if ( ev.serial == expected )
      return ev;
    endif
  endwhile
endfunction
