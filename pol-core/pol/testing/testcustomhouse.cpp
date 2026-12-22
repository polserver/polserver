#include <string>

#include "clib/rawtypes.h"
#include "plib/systemstate.h"
#include "pol/multi/customhouses.h"
#include "pol/multi/customhousestairs.h"
#include "pol/testing/testenv.h"

namespace Pol::Testing
{
namespace
{
static_assert( Multi::is_stair_multi( 0x1DB0 ), "the first staircase" );
static_assert( Multi::is_stair_multi( 0x1DFB ), "the last staircase" );
static_assert( !Multi::is_stair_multi( 0x1DAF ) && !Multi::is_stair_multi( 0x1DFC ) );
static_assert( !Multi::is_stair_multi( 0 ), "0 marks a missing staircase" );

// The way the stair climbs: North, West, South or East, or "-" for a graphic that is no stair.
std::string stair_direction( u16 graphic )
{
  const auto dir = Multi::CustomHouseDesign::stair_direction( graphic );
  if ( !dir )
    return "-";
  switch ( *dir )
  {
  case Multi::StairDir::North:
    return "N";
  case Multi::StairDir::West:
    return "W";
  case Multi::StairDir::South:
    return "S";
  case Multi::StairDir::East:
    return "E";
  }
  return "?";
}

std::string stair_directions( u16 first, u16 last )
{
  std::string res;
  for ( u16 graphic = first; graphic <= last; ++graphic )
    res += stair_direction( graphic );
  return res;
}

// How many of the graphics in the range are stair blocks.
int stair_blocks( u16 first, u16 last )
{
  int count = 0;
  for ( u16 graphic = first; graphic <= last; ++graphic )
    count += Multi::CustomHouseDesign::is_stair_block( graphic );
  return count;
}
}  // namespace

// DeleteStairs erases along the direction stair_direction gives, so a wrong one takes out other
// tiles.
void customhouse_stair_test()
{
  // the gargish graphics are above the tile range of an old client
  auto& max_tile_id = Plib::systemstate.config.max_tile_id;
  const auto saved = max_tile_id;
  max_tile_id = 0xFFFF;

  // each range includes the block in front of the stairs and the graphic after them
  UnitTest( [] { return stair_directions( 0x3EE, 0x3F3 ); }, std::string( "-NWSE-" ), "sandstone" );
  UnitTest( [] { return stair_directions( 0x750, 0x755 ); }, std::string( "-NWSE-" ),
            "light stone" );
  UnitTest( [] { return stair_directions( 0x71E, 0x720 ); }, std::string( "-N-" ),
            "granite north" );
  UnitTest( [] { return stair_directions( 0x735, 0x738 ); }, std::string( "-WS-" ),
            "granite west and south" );
  UnitTest( [] { return stair_directions( 0x748, 0x74A ); }, std::string( "-E-" ), "granite east" );
  UnitTest( [] { return stair_directions( 0x7BA, 0x7BC ); }, std::string( "-NW" ), "red" );
  UnitTest( [] { return stair_directions( 0x35D2, 0x35D7 ); }, std::string( "-WNES-" ), "crystal" );
  UnitTest( [] { return stair_directions( 0x3609, 0x360E ); }, std::string( "-WNES-" ), "shadow" );
  UnitTest( [] { return stair_directions( 0x435A, 0x4365 ); }, std::string( "WSNEWSNEWSNE" ),
            "gargish" );
  UnitTest( [] { return stair_directions( 0x4B03, 0x4B06 ); }, std::string( "-WN-" ),
            "gothic west and north" );
  UnitTest( [] { return stair_directions( 0x4B32, 0x4B35 ); }, std::string( "-ES-" ),
            "gothic east and south" );
  UnitTest( [] { return stair_directions( 0x7807, 0x780C ); }, std::string( "-WNSE-" ),
            "board and batten" );
  UnitTest( [] { return stair_directions( 0x9AEA, 0x9AEF ); }, std::string( "-NWSE-" ), "jungle" );
  UnitTest( [] { return stair_directions( 0x9B4F, 0x9B54 ); }, std::string( "-NWSE-" ),
            "shadowguard" );

  UnitTest( [] { return stair_direction( 0 ); }, std::string( "-" ), "graphic 0 is no stair" );

  UnitTest( [] { return stair_blocks( 0x3EE, 0x3EE ); }, 1, "the first stair block" );
  UnitTest( [] { return stair_blocks( 0x35D2, 0x35D2 ); }, 1, "the crystal stair block" );
  UnitTest( [] { return stair_blocks( 0x4317, 0x4318 ); }, 2, "the gargish stair blocks" );
  UnitTest( [] { return stair_blocks( 0, 0xA000 ); }, 18, "no other graphic is a stair block" );

  max_tile_id = saved;
}
}  // namespace Pol::Testing
