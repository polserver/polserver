/** @file
 *
 * @par History
 * - 2009/09/03 MuadDib:   Relocation of multi related cpp/h
 * - 2009/12/02 Turley:    added config.max_tile_id - Tomi
 */

#include <algorithm>
#include <optional>

#include "clib/rawtypes.h"
#include "clib/stlutil.h"
#include "plib/systemstate.h"
#include "pol/multi/customhouses.h"
#include "pol/multi/customhousestairs.h"


namespace Pol::Multi
{
bool CustomHouseDesign::is_stair_block( u16 id )
{
  id &= Plib::systemstate.config.max_tile_id;
  return std::ranges::find( STAIR_STYLES, id, &StairStyle::block ) != STAIR_STYLES.end();
}

std::optional<StairDir> CustomHouseDesign::stair_direction( u16 id )
{
  id &= Plib::systemstate.config.max_tile_id;
  if ( id == 0 )
    return std::nullopt;

  for ( const auto& style : STAIR_STYLES )
  {
    if ( auto itr = std::ranges::find( style.stairs, id ); itr != style.stairs.end() )
      return static_cast<StairDir>( itr - style.stairs.begin() );
  }
  return std::nullopt;
}

bool CustomHouseDesign::DeleteStairs( u16 id, s32 xoffset, s32 yoffset, s8 z )
{
  int floor_num = z_to_custom_house_table( z );
  if ( floor_num == -1 )
    return false;

  u32 xidx = xoffset + xoff;
  u32 yidx = yoffset + yoff;
  if ( !ValidLocation( xidx, yidx ) )
    return false;

  if ( is_stair_block( id ) )
  {
    for ( const auto& elem : Elements[floor_num].data.at( xidx ).at( yidx ) )
    {
      if ( elem.z == ( z + 5 ) )
      {
        id = elem.graphic;
        z = elem.z;
        if ( !is_stair_block( id ) )
          break;
      }
    }
  }

  const auto dir = stair_direction( id );
  if ( !dir )
    return false;

  int erase_height = ( ( z - 7 ) % 20 ) / 5;

  int xStart = xoffset, yStart = yoffset;
  int xInc = 0, yInc = 0;

  switch ( *dir )
  {
  case StairDir::North:
    yStart += erase_height;
    yInc = -1;
    break;
  case StairDir::West:
    xStart += erase_height;
    xInc = -1;
    break;
  case StairDir::South:
    yStart -= erase_height;
    yInc = 1;
    break;
  case StairDir::East:
    xStart -= erase_height;
    xInc = 1;
    break;
  }

  int zStart = z - ( erase_height * 5 );

  for ( int i = 0; i < 4; ++i )
  {
    xoffset = xStart + ( i * xInc );
    yoffset = yStart + ( i * yInc );

    for ( int j = 0; j <= i; ++j )
      Erase( xoffset, yoffset, static_cast<u8>( zStart + ( j * 5 ) ), 2 );

    ReplaceDirtFloor( xoffset, yoffset );
  }

  return true;
}

CustomHouseElements::CustomHouseElements() : data(), height( 0 ), width( 0 ), xoff( 0 ), yoff( 0 )
{
}

CustomHouseElements::CustomHouseElements( u32 _height, u32 _width, s32 xoffset, s32 yoffset )
    : height( _height ), width( _width ), xoff( xoffset ), yoff( yoffset )
{
  SetWidth( _width );
  SetHeight( _height );
}
CustomHouseElements::~CustomHouseElements() = default;

void CustomHouseElements::SetHeight( u32 _height )
{
  height = _height;
  for ( size_t i = 0; i < width; i++ )
    data.at( i ).resize( height );
}

void CustomHouseElements::SetWidth( u32 _width )
{
  width = _width;
  data.resize( width );
}

size_t CustomHouseElements::estimatedSize() const
{
  size_t size = sizeof( CustomHouseElements ) + Clib::memsize( data );
  for ( const auto& row : data )
  {
    size += Clib::memsize( row );
    for ( const auto& column : row )
    {
      size += Clib::memsize( column );
    }
  }
  return size;
}

HouseFloorZColumn* CustomHouseElements::GetElementsAt( s32 xoffset, s32 yoffset )
{
  u32 x = xoffset + xoff;
  u32 y = yoffset + yoff;
  return &( data.at( x ).at( y ) );
}
void CustomHouseElements::AddElement( const CUSTOM_HOUSE_ELEMENT& elem )
{
  u32 x = elem.xoffset + xoff;
  u32 y = elem.yoffset + yoff;

  data.at( x ).at( y ).push_back( elem );
}
}  // namespace Pol::Multi
