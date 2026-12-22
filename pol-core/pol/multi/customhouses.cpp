/** @file
 *
 * @par History
 * - 2005/08/19 Shinigami: ZLib functionality linked directly into Core
 * - 2005/09/26 Shinigami: wrong styled break condition in CustomHouseDesign::Compress
 * - 2009/09/03 MuadDib:   Relocation of multi related cpp/h
 * - 2009/12/02 Turley:    added config.max_tile_id - Tomi
 *
 * @todo Will require a special Character member to check in all kinds of places.
 * Character.EditHouse=0/1
 * The purpose, is to make NPCs IGNORE THIS PERSON, and to NOT send ANY packets about this person
 * to ANYONE. This will also need to be checked when using all sorts of crap. Like when triggering
 * equip/insert/item use/etc. This char should be able to do NOTHING except edit the house when
 * in edit house mode, etc.
 * Enabling this mode can be internal only, simply by linking it with the Custom housing tool.
 * Have a script that can be made to run additional stuff with using the tool, so scripters can
 * check extra stuff if they want, etc, and that script's return decides if to activate the housing
 * tool. Should suffice.
 */


#include "pol/multi/customhouses.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <ranges>
#include <stdlib.h>
#include <string.h>
#include <string>

#include "bscript/barray.h"
#include "bscript/blong.h"
#include "bscript/bstruct.h"
#include "clib/cfgelem.h"
#include "clib/clib.h"
#include "clib/clib_endian.h"
#include "clib/logfacility.h"
#include "clib/passert.h"
#include "clib/stlutil.h"
#include "clib/streamsaver.h"
#include "plib/clidata.h"
#include "plib/systemstate.h"
#include "plib/ustruct.h"

#include "pol/core.h"
#include "pol/globals/uvars.h"
#include "pol/item/item.h"
#include "pol/item/itemdesc.h"
#include "pol/mkscrobj.h"
#include "pol/mobile/charactr.h"
#include "pol/multi/customhousestairs.h"
#include "pol/multi/house.h"
#include "pol/multi/multidef.h"
#include "pol/network/cgdata.h"
#include "pol/network/client.h"
#include "pol/network/packethelper.h"
#include "pol/network/packets.h"
#include "pol/network/pktboth.h"
#include "pol/network/pktout.h"
#include "pol/network/pktoutid.h"
#include "pol/realms/realm.h"
#include "pol/scrdef.h"
#include "pol/scrsched.h"
#include "pol/syshook.h"
#include "pol/ufunc.h"
#include "pol/uoscrobj.h"
#include "pol/uworld.h"

#include <zlib.h>


namespace Pol::Multi
{
// bytes per tile - currently only mode 0 works, meaning we send u16 graphic, s8 x,y,z offsets
#define BYTES_PER_TILE 5

// fixed z offsets for each floor
const u8 CustomHouseDesign::custom_house_z_xlate_table[CUSTOM_HOUSE_NUM_PLANES] = { 0,  7,  27,
                                                                                    47, 67, 80 };

// translate z offset to floor number, use floor below passed-in z value, unless exact match
int CustomHouseDesign::z_to_custom_house_table( u8 z )
{
  for ( u8 i = 0; i < CUSTOM_HOUSE_NUM_PLANES; i++ )
  {
    if ( z == custom_house_z_xlate_table[i] )
      return i;
    if ( z < custom_house_z_xlate_table[i] )
      return i - 1;
  }
  return -1;
}

CustomHouseDesign::CustomHouseDesign() : height( 0 ), width( 0 ), xoff( 0 ), yoff( 0 )
{
  for ( int& floor_size : floor_sizes )
    floor_size = 0;
}

// fixme: need a copy ctor?

CustomHouseDesign::CustomHouseDesign( u32 _height, u32 _width, s32 xoffset, s32 yoffset )
{
  InitDesign( _height, _width, xoffset, yoffset );
}

CustomHouseDesign::~CustomHouseDesign() = default;

size_t CustomHouseDesign::estimatedSize() const
{
  size_t size = sizeof( CustomHouseDesign );
  for ( const auto& element : Elements )
    size += element.estimatedSize();
  return size;
}

// init the geometry of the design. the design cannot exist outside the multi foundation boundary
// (exception: front steps)
void CustomHouseDesign::InitDesign( u32 _height, u32 _width, s32 xoffset, s32 yoffset )
{
  height = _height;
  width = _width;
  xoff = xoffset;
  yoff = yoffset;
  for ( int i = 0; i < CUSTOM_HOUSE_NUM_PLANES; i++ )
  {
    floor_sizes[i] = 0;
    Elements[i].SetWidth( _width );
    Elements[i].SetHeight( _height );
    Elements[i].xoff = xoffset;
    Elements[i].yoff = yoffset;
  }
}

CustomHouseDesign& CustomHouseDesign::operator=( const CustomHouseDesign& design )
{
  for ( int i = 0; i < CUSTOM_HOUSE_NUM_PLANES; i++ )
  {
    Elements[i] = design.Elements[i];
    floor_sizes[i] = design.floor_sizes[i];
  }
  return *this;
}

// Adds the element to the design
void CustomHouseDesign::Add( const CUSTOM_HOUSE_ELEMENT& elem )
{
  int floor_num = z_to_custom_house_table( elem.z );
  if ( floor_num == -1 )
    return;
  u32 xidx = elem.xoffset + xoff;
  u32 yidx = elem.yoffset + yoff;
  if ( !ValidLocation( xidx, yidx ) )
    return;
  Elements[floor_num].AddElement( elem );
  floor_sizes[floor_num]++;
}

// fixme: low walls not being replaced
// Replaces an existing object of the same kind on the same floor: roof, floor tile (height 0) or
// anything else.
void CustomHouseDesign::AddOrReplace( const CUSTOM_HOUSE_ELEMENT& elem )
{
  const int plane = z_to_custom_house_table( elem.z );
  if ( plane == -1 )
    return;

  const u32 xidx = elem.xoffset + xoff;
  const u32 yidx = elem.yoffset + yoff;
  if ( !ValidLocation( xidx, yidx ) )
    return;

  auto is_roof = []( const CUSTOM_HOUSE_ELEMENT& e )
  { return ( Plib::tile_uoflags( e.graphic ) & Plib::USTRUCT_TILE::FLAG_ROOF ) != 0; };
  auto is_floor_tile = []( const CUSTOM_HOUSE_ELEMENT& e )
  { return Plib::tileheight( e.graphic ) == 0; };
  // A roof sits between 3 below and 12 above the z of its floor, so the lowest one is on the plane
  // of the floor beneath. Capped below plane 5, because floor 4 is the highest to build on.
  auto roof_floor = []( const CUSTOM_HOUSE_ELEMENT& e )
  { return z_to_custom_house_table( std::min( e.z + 3, custom_house_z_xlate_table[5] - 1 ) ); };

  auto replace_in_plane = [&]( int floor_num, auto&& same_kind )
  {
    HouseFloorZColumn& column = Elements[floor_num].data.at( xidx ).at( yidx );
    auto itr = std::ranges::find_if( column, same_kind );
    if ( itr == column.end() )
      return false;
    column.erase( itr );
    floor_sizes[floor_num]--;
    return true;
  };

  if ( is_roof( elem ) )
  {
    const int floor = roof_floor( elem );
    auto same_roof = [&]( const CUSTOM_HOUSE_ELEMENT& e )
    { return is_roof( e ) && roof_floor( e ) == floor; };
    if ( !replace_in_plane( floor, same_roof ) && floor > 0 )
      replace_in_plane( floor - 1, same_roof );
  }
  else
  {
    replace_in_plane( plane, [&]( const CUSTOM_HOUSE_ELEMENT& e )
                      { return !is_roof( e ) && is_floor_tile( e ) == is_floor_tile( elem ); } );
  }
  Add( elem );
}

bool CustomHouseDesign::Erase( u32 xoffset, u32 yoffset, u8 z, int minheight )
{
  int floor_num = z_to_custom_house_table( z );
  if ( floor_num == -1 )
    return false;

  u32 xidx = xoffset + xoff;
  u32 yidx = yoffset + yoff;
  if ( !ValidLocation( xidx, yidx ) )
    return false;

  HouseFloorZColumn* column = &Elements[floor_num].data.at( xidx ).at( yidx );
  for ( HouseFloorZColumn::iterator itr = column->begin(), itrend = column->end(); itr != itrend;
        ++itr )
  {
    char t_height = Plib::tileheight( itr->graphic );
    if ( ( itr->z == z ) && ( t_height >= minheight ) )
    {
      column->erase( itr );
      floor_sizes[floor_num]--;
      return true;
    }
  }
  return false;
}


bool CustomHouseDesign::EraseGraphicAt( u16 graphic, s32 xoffset, s32 yoffset, u8 z,
                                        bool any_z_on_plane )
{
  int floor_num = z_to_custom_house_table( z );
  if ( floor_num == -1 )
    return false;

  u32 xidx = xoffset + xoff;
  u32 yidx = yoffset + yoff;
  if ( !ValidLocation( xidx, yidx ) )
    return false;
  HouseFloorZColumn& column = Elements[floor_num].data.at( xidx ).at( yidx );
  // Two roofs of one graphic can share a plane, so an exact z wins. Otherwise any z on the plane
  // will do, because a client can send the z of the floor instead of the z of the tile.
  auto itr = std::ranges::find_if(
      column, [&]( const CUSTOM_HOUSE_ELEMENT& e ) { return e.graphic == graphic && e.z == z; } );
  if ( itr == column.end() && any_z_on_plane )
    itr = std::ranges::find( column, graphic, &CUSTOM_HOUSE_ELEMENT::graphic );
  if ( itr == column.end() )
    return false;
  column.erase( itr );
  floor_sizes[floor_num]--;
  return true;
}

void CustomHouseDesign::ReplaceDirtFloor( s32 xoffset, s32 yoffset )
{
  int floor_num = 1;  // dirt always goes on floor 1 (z=7)

  // don't replace dirt at the far-west and far-north sides, nor on the front
  // step row - the last row of the design, which the house itself does not cover
  if ( xoffset + xoff == 0 || yoffset + yoff == 0 ||
       Clib::clamp_convert<u32>( yoffset + yoff ) == height - 1 )
    return;

  bool floor_exists = false;

  u32 xidx = xoffset + xoff;
  u32 yidx = yoffset + yoff;
  if ( !ValidLocation( xidx, yidx ) )
    return;
  HouseFloorZColumn* column = &Elements[floor_num].data.at( xidx ).at( yidx );
  for ( const auto& elem : *column )
  {
    if ( Plib::tileheight( elem.graphic ) == 0 )  // a floor tile exists
    {
      floor_exists = true;
      break;
    }
  }

  if ( floor_exists == false )  // add a dirt tile
  {
    CUSTOM_HOUSE_ELEMENT elem;
    elem.graphic = DIRTY_TILE;
    elem.xoffset = xoffset;
    elem.yoffset = yoffset;
    elem.z = 7;

    Add( elem );
  }
}

void CustomHouseDesign::Clear()
{
  // delete contents of all z column lists
  for ( int i = 0; i < CUSTOM_HOUSE_NUM_PLANES; i++ )
  {
    for ( auto& floor : Elements[i].data )
    {
      for ( auto& row : floor )
      {
        row.clear();
      }
    }
    floor_sizes[i] = 0;
  }
}

// assume type 0
std::vector<CUSTOM_HOUSE_TILE_PACKET> CustomHouseDesign::Compress( int floor, bool* success )
{
  std::vector<CUSTOM_HOUSE_TILE_PACKET> datas;
  const int max_index = 0xFFF;
  const int max_tiles = max_index / 5;

  int numtiles = floor_sizes[floor];
  int nextindex = 0;
  unsigned int ubuflen = std::min( numtiles, max_tiles ) * BYTES_PER_TILE;
  thread_local std::array<u8, max_tiles * BYTES_PER_TILE> uncompressed;
  memset( uncompressed.data(), 0, max_tiles * BYTES_PER_TILE );

  auto do_compression = [&]() -> bool
  {
    unsigned long cbuflen =
        ( ( (unsigned long)( ( (float)( ubuflen ) ) * 1.001f ) ) + 12 );  // as per zlib spec
    std::unique_ptr<unsigned char[]> compressed( new unsigned char[cbuflen] );
    memset( compressed.get(), 0, cbuflen );
    const auto uncompr_length = nextindex;

    int ret = compress2( compressed.get(), &cbuflen, uncompressed.data(), nextindex,
                         Z_DEFAULT_COMPRESSION );
    if ( ret == Z_OK )
    {
      const auto compr_length = cbuflen;
      datas.push_back( CUSTOM_HOUSE_TILE_PACKET{ static_cast<u32>( uncompr_length ),
                                                 static_cast<u32>( compr_length ),
                                                 std::move( compressed ) } );
      return true;
    }
    return false;
  };

  int i = 0;
  for ( const auto& row : Elements[floor].data )
  {
    i = 0;
    for ( const auto& column : row )
    {
      for ( const auto& ele : column )
      {
        // assume type 0, I don't know how to deal with stair pieces at odd Z values for mode 1,
        // and mode 2 is just wacky. (position implied from list position, needs alot of null tiles
        // to make that work (but they compress very well)
        if ( i < numtiles )
        {
          uncompressed[nextindex++] = (u8)( ( ele.graphic >> 8 ) & 0xFF );
          uncompressed[nextindex++] = (u8)( ele.graphic & 0xFF );
          uncompressed[nextindex++] = (u8)ele.xoffset;
          uncompressed[nextindex++] = (u8)ele.yoffset;
          uncompressed[nextindex++] = (u8)ele.z;

          if ( nextindex >= max_index )
          {
            if ( !do_compression() )
            {
              *success = false;
              return {};
            }
            nextindex = 0;

            // Probably not needed, since we'll only use `nextindex` amount of
            // bytes from `uncompressed` inside `do_compression()`, which will
            // always be correctly filled.
            memset( uncompressed.data(), 0, max_tiles * BYTES_PER_TILE );
          }
        }
        ++i;
      }
    }
  }

  if ( nextindex > 0 && !do_compression() )
  {
    *success = false;
    return {};
  }

  *success = true;
  return datas;
}

bool CustomHouseDesign::IsEmpty() const
{
  int total = 0;
  for ( int floor_size : floor_sizes )
    total += floor_size;
  return total == 0 ? true : false;
}

unsigned int CustomHouseDesign::TotalSize() const
{
  unsigned int size = 0;
  for ( int floor_size : floor_sizes )
  {
    size += floor_size;
  }
  return size;
}

unsigned char CustomHouseDesign::NumUsedPlanes() const
{
  const int max_tiles = 0xFFF / 5;
  unsigned char size = 0;
  for ( int floor_size : floor_sizes )
  {
    if ( floor_size > 0 )
      size += static_cast<unsigned char>( std::ceil( (float)floor_size / max_tiles ) );
  }
  return size;
}

// used to add the base foundation to initialize a design, and multi stairs. not tested with
// anything else.
// I guess you could add a boat or something inside a house, but deleting would be impossible.
// Deleting stairs is handled explicitly (CustomHouseDesign::DeleteStairs).
void CustomHouseDesign::AddMultiAtOffset( u16 multiid, s8 x, s8 y, s8 z )
{
  const MultiDef* multidef = MultiDefByMultiID( multiid );
  if ( multidef == nullptr )
  {
    ERROR_PRINTLN(
        "Trying to add Multi to customhouse, multiid {:#x} multi definition doesn't exist!",
        multiid );
    return;
  }

  for ( auto m_elem : multidef->components | std::views::values )
  {
    if ( ( ( m_elem->objtype ) & Plib::systemstate.config.max_tile_id ) ==
         1 )  // don't add the invisible multi tile
      continue;
    // cout << "0x" << hex << m_elem->graphic
    //     << " 0x" << hex << m_elem->flags
    //     << ":" << dec <<  m_elem->x << "," << m_elem->y << "," << m_elem->z << endl;
    CUSTOM_HOUSE_ELEMENT ch_elem;
    ch_elem.graphic = m_elem->objtype;
    ch_elem.xoffset = m_elem->relpos.x() + x;
    ch_elem.yoffset = m_elem->relpos.y() + y;
    ch_elem.z = static_cast<u8>( m_elem->relpos.z() + z );
    Add( ch_elem );
  }
}

void CustomHouseDesign::readProperties( Clib::ConfigElem& elem, const std::string& prefix )
{
  std::string line;

  while ( elem.remove_prop( prefix.c_str(), &line ) )
  {
    ISTRINGSTREAM is( line );
    u16 graphic;
    s32 x, y;
    u16 z;
    is >> graphic;
    is >> x;
    is >> y;
    is >> z;

    CUSTOM_HOUSE_ELEMENT _elem;
    _elem.graphic = graphic;
    _elem.xoffset = x;
    _elem.yoffset = y;
    _elem.z = (u8)z;
    Add( _elem );
  }
}

void CustomHouseDesign::printProperties( Clib::StreamWriter& sw, const std::string& prefix ) const
{
  using namespace fmt::literals;
  if ( !IsEmpty() )
  {
    for ( const auto& element : Elements )
    {
      for ( const auto& row : element.data )
      {
        for ( const auto& column : row )
        {
          for ( const auto& ele : column )
          {
            sw.key( prefix );
            sw.raw( "{} {} {} {}"_cf, ele.graphic, ele.xoffset, ele.yoffset, (u16)ele.z );
            sw.eol();
          }
        }
      }
    }
  }
}

// for testing, prints each floor's x,y,z rows
void CustomHouseDesign::testprint( std::ostream& os ) const
{
  if ( !IsEmpty() )
  {
    for ( const auto& element : Elements )
    {
      int x = 0, y = 0;
      for ( const auto& row : element.data )
      {
        os << "X: " << x << std::endl;
        for ( const auto& column : row )
        {
          os << "\tY: " << y << std::endl;
          for ( const auto& ele : column )
          {
            os << "\t\t" << ele.graphic << " " << ele.xoffset << " " << ele.yoffset << " "
               << (u16)ele.z << std::endl;
          }
          ++y;
        }
        ++x;
      }
    }
  }
}

/// Tells wether an item should be show in custom house design or not
bool CustomHouseDesign::isEditableItem( UHouse* house, Items::Item* item )
{
  // Give scripters the chance to keep an item alive
  if ( item->invisible() )
    return false;

  // Some items could be part of the house, but not inside the house (e.g. an exterior lamp post)
  // hide them to avoid an exception later, since this is not supported
  // only test foodprint: find_supporting_multis would also work, as long as readshapes includes the
  // teleporter components
  s32 shape_x = static_cast<s32>( item->x() ) - house->x();
  s32 shape_y = static_cast<s32>( item->y() ) - house->y();
  if ( shape_x + xoff < 0 || shape_x + xoff >= static_cast<s32>( width ) || shape_y + yoff < 0 ||
       shape_y + yoff >= static_cast<s32>( height - 1 ) )  // y is +1
  {
    return false;
  }

  return true;
}

void CustomHouseDesign::ClearComponents( UHouse* house )
{
  UHouse::Components* comp = house->get_components();
  UHouse::Components::iterator itr = comp->begin();

  while ( itr != comp->end() )
  {
    Items::Item* item = ( *itr ).get();
    if ( item != nullptr && !item->orphan() )
    {
      if ( isEditableItem( house, item ) )
      {
        itr = comp->erase( itr );
        destroy_item( item );
        continue;
      }
    }
    ++itr;
  }
}

void CustomHouseDesign::AddComponents( UHouse* house )
{
  UHouse::Components* comp = house->get_components();
  for ( const auto& itr : *comp )
  {
    Items::Item* item = itr.get();
    if ( item != nullptr && !item->orphan() )
    {
      if ( isEditableItem( house, item ) )  // give scripters the chance to keep an item alive
      {
        CUSTOM_HOUSE_ELEMENT elem;
        elem.graphic = item->graphic;
        elem.xoffset = item->x() - house->x();
        elem.yoffset = item->y() - house->y();
        elem.z = item->z() - house->z();
        AddOrReplace( elem );  // A teleporter could replace a floortile
      }
    }
  }
}

std::vector<CUSTOM_HOUSE_ELEMENT> CustomHouseDesign::take_component_tiles()
{
  auto is_component = []( const CUSTOM_HOUSE_ELEMENT& e )
  {
    return ( e.graphic >= TELEPORTER_START && e.graphic <= TELEPORTER_END ) ||
           Items::find_itemdesc( e.graphic ).type == Items::ItemDesc::DOORDESC;
  };
  std::vector<CUSTOM_HOUSE_ELEMENT> taken;
  for ( int i = 0; i < CUSTOM_HOUSE_NUM_PLANES; i++ )
  {
    for ( auto& row : Elements[i].data )
    {
      for ( auto& column : row )
      {
        std::ranges::copy_if( column, std::back_inserter( taken ), is_component );
        floor_sizes[i] -= static_cast<int>( std::erase_if( column, is_component ) );
      }
    }
  }
  return taken;
}

void CustomHouseDesign::FillComponents( UHouse* house, bool add_as_component )
{
  UHouse::Components* comp = house->get_components();
  for ( int i = 0; i < CUSTOM_HOUSE_NUM_PLANES; i++ )
  {
    for ( auto& row : Elements[i].data )
    {
      for ( auto& column : row )
      {
        HouseFloorZColumn::iterator ele = column.begin();
        while ( ele != column.end() )
        {
          const Items::ItemDesc& id = Items::find_itemdesc( ele->graphic );
          if ( id.type == Items::ItemDesc::DOORDESC )
          {
            if ( add_as_component )
            {
              Items::Item* component = Items::Item::create( id.objtype );
              if ( component != nullptr )
              {
                bool res = house->add_component( component, ele->xoffset, ele->yoffset, ele->z );
                passert_always_r( res,
                                  "Couldn't add newly created door as house component. Please "
                                  "report this bug on the forums." );
              }
            }
            else
            {
              u16 c_x = static_cast<u16>( house->x() + ele->xoffset );
              u16 c_y = static_cast<u16>( house->y() + ele->yoffset );
              s8 c_z = static_cast<s8>( house->z() + ele->z );
              // if component already exists erase from design, otherwise keep it
              bool exists = false;
              for ( const auto& c : *comp )
              {
                Items::Item* item = c.get();
                if ( item == nullptr || item->orphan() )
                  continue;
                if ( c_x == item->x() && c_y == item->y() && c_z == item->z() &&
                     ele->graphic == item->graphic )
                {
                  exists = true;
                  break;
                }
              }
              if ( !exists )
              {
                ++ele;
                continue;
              }
            }
            ele = column.erase( ele );
            floor_sizes[i]--;
          }
          else if ( ele->graphic >= TELEPORTER_START &&
                    ele->graphic <= TELEPORTER_END )  // teleporters
          {
            if ( add_as_component )
            {
              Items::Item* component = Items::Item::create( ele->graphic );
              if ( component != nullptr )
              {
                bool res = house->add_component( component, ele->xoffset, ele->yoffset, ele->z );
                passert_always_r( res,
                                  "Couldn't add newly created teleporter as house component. "
                                  "Please report this bug on the forums." );
              }
            }
            else
            {
              u16 c_x = static_cast<u16>( house->x() + ele->xoffset );
              u16 c_y = static_cast<u16>( house->y() + ele->yoffset );
              s8 c_z = static_cast<s8>( house->z() + ele->z );
              // if component already exists erase from design, otherwise keep it
              bool exists = false;
              for ( const auto& c : *comp )
              {
                Items::Item* item = c.get();
                if ( item == nullptr || item->orphan() )
                  continue;
                if ( c_x == item->x() && c_y == item->y() && c_z == item->z() &&
                     ele->graphic == item->graphic )
                {
                  exists = true;
                  break;
                }
              }
              if ( !exists )
              {
                ++ele;
                continue;
              }
            }
            ele = column.erase( ele );
            floor_sizes[i]--;
          }
          else
            ++ele;
        }
      }
    }
  }
}

Bscript::ObjArray* CustomHouseDesign::list_parts() const
{
  std::unique_ptr<Bscript::ObjArray> arr( new Bscript::ObjArray );
  for ( const auto& floor : Elements )
  {
    for ( const auto& row : floor.data )
    {
      for ( const auto& column : row )
      {
        for ( const auto& ele : column )
        {
          std::unique_ptr<Bscript::BStruct> itemstruct( new Bscript::BStruct );
          itemstruct->addMember( "graphic", new Bscript::BLong( ele.graphic ) );
          itemstruct->addMember( "xoffset", new Bscript::BLong( ele.xoffset ) );
          itemstruct->addMember( "yoffset", new Bscript::BLong( ele.yoffset ) );
          itemstruct->addMember( "z", new Bscript::BLong( ele.z ) );
          arr->addElement( itemstruct.release() );
        }
      }
    }
  }
  return arr.release();
}

void CustomHouseStopEditing( Mobile::Character* chr, UHouse* house, ItemList& itemlist,
                             bool send_pkts, bool stay_in_place )
{
  if ( send_pkts && chr->client )
  {
    Network::PktHelper::PacketOut<Network::PktOut_BF_Sub20> msg;
    msg->WriteFlipped<u16>( 17u );
    msg->offset += 2;  // sub
    msg->Write<u32>( house->serial_ext );
    msg->Write<u8>( 0x5u );          // end
    msg->offset += 2;                // u16 unk2 FIXME what's the meaning
    msg->Write<u32>( 0xFFFFFFFFu );  // fixme
    msg->Write<u8>( 0xFFu );         // fixme
    msg.Send( chr->client );
  }
  // before the move, because move_character_to quits the session of a character leaving its house
  if ( chr->client )
  {
    chr->client->gd->custom_house_serial = 0;
    chr->client->gd->custom_house_chrserial = 0;
  }
  if ( !stay_in_place )
  {
    const MultiDef& def = house->multidef();
    Core::Pos4d newpos = house->pos() + Core::Vec2d( def.minrxyz.x(), def.maxrxyz.y() + 1 );
    move_character_to( chr, newpos, Core::MOVEITEM_FORCELOCATION );
  }
  house->editing = false;
  if ( send_pkts && chr->client )
  {
    while ( !itemlist.empty() )
    {
      Items::Item* item = itemlist.front();
      if ( chr->in_visual_range( item ) )
        send_item( chr->client, item );
      itemlist.pop_front();
    }
  }
}

void CustomHousesAdd( Core::PKTBI_D7* msg )
{
  u32 serial = cfBEu32( msg->serial );
  UHouse* house = UHouse::FindWorkingHouse( serial );
  if ( house == nullptr )
    return;

  Core::CH_ADD add = msg->ch_add;
  CUSTOM_HOUSE_ELEMENT elem;
  elem.graphic = cfBEu16( add.tileID );
  elem.xoffset = cfBEu32( add.xoffset );
  elem.yoffset = cfBEu32( add.yoffset );
  elem.z = CustomHouseDesign::custom_house_z_xlate_table[house->editing_floor_num];

  // the south side of the house can have stairs at z=0
  // int ysize = house->multidef().maxry - house->multidef().minry;

  if ( elem.yoffset == house->multidef().maxrxyz.y() + 1 )
    elem.z = 0;

  house->WorkingDesign.AddOrReplace( elem );

  // invalidate stored packet
  std::vector<u8> newvec;
  house->WorkingCompressed.swap( newvec );

  house->revision++;
}

void CustomHousesAddMulti( Core::PKTBI_D7* msg )
{
  u32 serial = cfBEu32( msg->serial );
  UHouse* house = UHouse::FindWorkingHouse( serial );
  if ( house == nullptr )
    return;

  u16 itemID = cfBEu16( msg->ch_add_multi.multiID );
  s8 x = static_cast<s8>( cfBEu32( msg->ch_add_multi.xoffset ) ),
     y = static_cast<s8>( cfBEu32( msg->ch_add_multi.yoffset ) );
  s8 z = CustomHouseDesign::custom_house_z_xlate_table[house->editing_floor_num];

  // only allow stairs IDs
  if ( !is_stair_multi( itemID ) )
  {
    Mobile::Character* chr = Core::find_character( serial );
    if ( chr != nullptr && chr->client != nullptr )
      CustomHousesSendFull( house, chr->client, HOUSE_DESIGN_WORKING );
    return;
  }

  house->WorkingDesign.AddMultiAtOffset( itemID, x, y, z );

  // invalidate stored packet
  std::vector<u8> newvec;
  house->WorkingCompressed.swap( newvec );

  house->revision++;
}

void CustomHousesErase( Core::PKTBI_D7* msg )
{
  u32 serial = cfBEu32( msg->serial );
  UHouse* house = UHouse::FindWorkingHouse( serial );
  if ( house == nullptr )
    return;

  s32 x = static_cast<s32>( cfBEu32( msg->ch_erase.xoffset ) );
  s32 y = static_cast<s32>( cfBEu32( msg->ch_erase.yoffset ) );
  u8 z = static_cast<u8>( cfBEu32( msg->ch_erase.z ) );
  u16 graphic = cfBEu16( msg->ch_erase.tileID );

  u32 realx = x + house->WorkingDesign.xoff;
  u32 realy = y + house->WorkingDesign.yoff;

  // foundation walls should not be deleted
  if ( z == 0 && realx < house->WorkingDesign.width && realy < ( house->WorkingDesign.height - 1 ) )
  {
    Mobile::Character* chr = Core::find_character( serial );
    if ( chr && chr->client )
      CustomHousesSendFull( house, chr->client, HOUSE_DESIGN_WORKING );
    return;
  }

  // CustomHousesAdd stores tiles on the front step row at z 0, but the client can send the z of the
  // current floor. Stair multis and roofs keep their own z there, so a miss falls through.
  const bool erased_front_step =
      realy == house->WorkingDesign.height - 1 &&
      house->WorkingDesign.EraseGraphicAt( graphic, x, y, 0, /*any_z_on_plane*/ false );

  // check if not deleting a stairs piece (if we are, DeleteStairs will do it)
  // check z == 0 to make sure all exterior stairs are deleted with EraseGraphicAt
  if ( !erased_front_step && ( z == 0 || !house->WorkingDesign.DeleteStairs( graphic, x, y, z ) ) )
  {
    house->WorkingDesign.EraseGraphicAt( graphic, x, y, z );
    // maybe replace empty ground floor with dirt tile
    if ( z == CustomHouseDesign::custom_house_z_xlate_table[1] )
      house->WorkingDesign.ReplaceDirtFloor( x, y );
  }

  // invalidate stored packet
  std::vector<u8> newvec;
  house->WorkingCompressed.swap( newvec );

  house->revision++;

  Mobile::Character* chr = Core::find_character( serial );
  if ( chr && chr->client )
    CustomHousesSendFull( house, chr->client, HOUSE_DESIGN_WORKING );
}

namespace
{
// For replacing the whole design while a commit waits: the doors and teleporters that commit has
// put into the world belong to the old design.
void drop_committed_components( UHouse* house )
{
  if ( house->IsWaitingForAccept() )
    house->WorkingDesign.ClearComponents( house );
}
}  // namespace

void CustomHousesClear( Core::PKTBI_D7* msg )
{
  u32 serial = cfBEu32( msg->serial );
  Mobile::Character* chr = Core::find_character( serial );
  UHouse* house = UHouse::FindWorkingHouse( serial );
  if ( house == nullptr )
    return;

  drop_committed_components( house );
  house->WorkingDesign.Clear();

  // invalidate stored packet
  std::vector<u8> newvec;
  house->WorkingCompressed.swap( newvec );

  // add foundation back to design
  house->WorkingDesign.AddMultiAtOffset( house->multiid(), 0, 0, 0 );

  house->revision++;

  if ( chr != nullptr && chr->client != nullptr )
    CustomHousesSendFull( house, chr->client, HOUSE_DESIGN_WORKING );
}

// if the client closed his tool
void CustomHousesQuit( Core::PKTBI_D7* msg )
{
  u32 serial = cfBEu32( msg->serial );
  UHouse* house = UHouse::FindWorkingHouse( serial );
  if ( house == nullptr )
    return;
  Mobile::Character* chr = Core::find_character( serial );
  house->CustomHousesQuit( chr, false );
}

void CustomHousesCommit( Core::PKTBI_D7* msg )
{
  u32 serial = cfBEu32( msg->serial );
  UHouse* house = UHouse::FindWorkingHouse( serial );
  Mobile::Character* chr = Core::find_character( serial );
  if ( house == nullptr || chr == nullptr )
    return;

  if ( house->waiting_for_accept )  // dont allow multiple commits
    return;

  // remove dynamic bits (teleporters, doors)
  house->WorkingDesign.FillComponents( house );
  std::vector<u8> newvec;
  house->WorkingCompressed.swap( newvec );

  // call a script to do post processing (calc cost, yes/no confirm, consume cost, link teleporters)
  Core::ScriptDef sd;
  if ( sd.config_nodie( "misc/customhousecommit.ecl", nullptr, nullptr ) )
  {
    if ( sd.exists() )
    {
      house->waiting_for_accept = true;
      // former part list as param is now possible via house member
      if ( Core::start_script( sd, make_mobileref( chr ), new Module::EMultiRefObjImp( house ) ) !=
           nullptr )
        return;
    }
  }
  house->AcceptHouseCommit( chr, true );

  // if no commit script exists, but the closehook call this instead
  if ( Core::gamestate.system_hooks.close_customhouse_hook )
  {
    Core::gamestate.system_hooks.close_customhouse_hook->call(
        make_mobileref( chr ), new Module::EMultiRefObjImp( house ) );
  }
}

void CustomHousesSelectFloor( Core::PKTBI_D7* msg )
{
  u32 serial = cfBEu32( msg->serial );
  UHouse* house = UHouse::FindWorkingHouse( serial );
  Mobile::Character* chr = Core::find_character( serial );
  if ( house == nullptr )
    return;
  u8 floor = msg->ch_select_floor.floornumber;

  if ( floor < 1 || floor > 4 )
    floor = 1;

  house->editing_floor_num = floor;

  if ( chr )
  {
    Core::Pos4d newpos = chr->pos();
    newpos.z( house->z() + CustomHouseDesign::custom_house_z_xlate_table[floor] );
    move_character_to( chr, newpos, Core::MOVEITEM_FORCELOCATION );
    if ( chr->client )
      CustomHousesSendFull( house, chr->client, HOUSE_DESIGN_WORKING );
  }
}

void CustomHousesBackup( Core::PKTBI_D7* msg )
{
  u32 serial = cfBEu32( msg->serial );
  UHouse* house = UHouse::FindWorkingHouse( serial );
  if ( house == nullptr )
    return;

  house->BackupDesign = house->WorkingDesign;
  // the commit has turned the doors and teleporters into items
  if ( house->IsWaitingForAccept() )
    house->BackupDesign.AddComponents( house );
}

void CustomHousesRestore( Core::PKTBI_D7* msg )
{
  u32 serial = cfBEu32( msg->serial );
  UHouse* house = UHouse::FindWorkingHouse( serial );
  Mobile::Character* chr = Core::find_character( serial );
  if ( house == nullptr )
    return;

  if ( !house->BackupDesign.IsEmpty() )
  {
    drop_committed_components( house );
    house->WorkingDesign = house->BackupDesign;
  }

  std::vector<u8> newvec;
  house->WorkingCompressed.swap( newvec );
  if ( chr != nullptr && chr->client != nullptr )
    CustomHousesSendFull( house, chr->client, HOUSE_DESIGN_WORKING );
}

void CustomHousesSynch( Core::PKTBI_D7* msg )
{
  u32 serial = cfBEu32( msg->serial );
  Mobile::Character* chr = Core::find_character( serial );
  UHouse* house = UHouse::FindWorkingHouse( serial );
  if ( chr != nullptr && chr->client != nullptr && house != nullptr )
    CustomHousesSendFull( house, chr->client, HOUSE_DESIGN_WORKING );
}

// replace working design with currently committed design
void CustomHousesRevert( Core::PKTBI_D7* msg )
{
  u32 serial = cfBEu32( msg->serial );
  UHouse* house = UHouse::FindWorkingHouse( serial );

  if ( house == nullptr )
    return;

  drop_committed_components( house );
  house->WorkingDesign = house->CurrentDesign;
  std::vector<u8> newvec;
  house->WorkingCompressed.swap( newvec );
  Mobile::Character* chr = Core::find_character( serial );
  if ( chr != nullptr && chr->client != nullptr )
    CustomHousesSendFull( house, chr->client, HOUSE_DESIGN_WORKING );
}

void CustomHousesRoofSelect( Core::PKTBI_D7* msg )
{
  u32 serial = cfBEu32( msg->serial );
  UHouse* house = UHouse::FindWorkingHouse( serial );
  if ( house == nullptr )
    return;

  Core::CH_SELECT_ROOF add = msg->ch_select_roof;
  CUSTOM_HOUSE_ELEMENT elem;
  elem.graphic = cfBEu16( add.tileID );
  elem.xoffset = cfBEu32( add.xoffset );
  elem.yoffset = cfBEu32( add.yoffset );
  s8 z = static_cast<s8>( cfBEu32( add.zoffset ) );
  if ( z < -3 || z > 12 || z % 3 != 0 )
    z = -3;
  elem.z = z + CustomHouseDesign::custom_house_z_xlate_table[house->editing_floor_num];

  house->WorkingDesign.AddOrReplace( elem );

  // invalidate stored packet
  std::vector<u8> newvec;
  house->WorkingCompressed.swap( newvec );

  house->revision++;
}
void CustomHousesRoofRemove( Core::PKTBI_D7* msg )
{
  u32 serial = cfBEu32( msg->serial );
  UHouse* house = UHouse::FindWorkingHouse( serial );
  if ( house == nullptr )
    return;

  Core::CH_DELETE_ROOF remove = msg->ch_delete_roof;
  s32 x = cfBEu32( remove.xoffset ), y = cfBEu32( remove.yoffset );
  u8 z = static_cast<u8>( cfBEu32( remove.zoffset ) );
  u16 graphic = cfBEu16( remove.tileID );
  if ( !house->WorkingDesign.EraseGraphicAt( graphic, x, y, z ) )
  {
    Mobile::Character* chr = Core::find_character( serial );
    if ( chr != nullptr && chr->client != nullptr )
      CustomHousesSendFull( house, chr->client, HOUSE_DESIGN_WORKING );
    return;
  }

  // invalidate stored packet
  std::vector<u8> newvec;
  house->WorkingCompressed.swap( newvec );

  house->revision++;
}

void CustomHousesSendFull( UHouse* house, Network::Client* client, int design )
{
  bool success;
  // unsigned char** stored_packet;
  std::vector<u8>* stored_packet;

  u32 planeheader = 0;
  u32 buffer_len = 0;
  CustomHouseDesign* pdesign;
  const unsigned int data_offset = 17;
  const u32 mode = 0;  // we only know how to do mode 0 at this point.

  // choose between sending working or current designs
  switch ( design )
  {
  case HOUSE_DESIGN_CURRENT:
    if ( house->CurrentCompressed.empty() )  // no design stored, create below
    {
      pdesign = &house->CurrentDesign;
      stored_packet = &house->CurrentCompressed;
    }
    else  // send stored packet
    {
      Core::networkManager.clientTransmit->AddToQueue(
          client, &house->CurrentCompressed[0],
          cfBEu16( Clib::load_unaligned<u16>( &house->CurrentCompressed[1] ) ) );
      return;
    }
    break;
  case HOUSE_DESIGN_WORKING:
    if ( house->WorkingCompressed.empty() )  // no design stored, create below
    {
      pdesign = &house->WorkingDesign;
      stored_packet = &house->WorkingCompressed;
    }
    else  // send stored packet
    {
      Core::networkManager.clientTransmit->AddToQueue(
          client, &house->WorkingCompressed[0],
          cfBEu16( Clib::load_unaligned<u16>( &house->WorkingCompressed[1] ) ) );
      return;
    }
    break;
  default:
    return;
  }

  // create compressed house message

  unsigned char planes = pdesign->NumUsedPlanes();
  unsigned long sbuflen =
      ( (unsigned long)( ( (float)( pdesign->TotalSize() * BYTES_PER_TILE ) ) * 1.001f ) + 12 );
  sbuflen += planes * BYTES_PER_TILE;  // for plane header dword
  sbuflen += 17;                       // for packet header

  std::vector<u8> packet( sbuflen );


  Core::PKTOUT_D8* msg = reinterpret_cast<Core::PKTOUT_D8*>( &packet[0] );
  msg->msgtype = Core::PKTOUT_D8_ID;
  msg->compressiontype = 0x3;
  msg->unk = 0;
  msg->serial = house->serial_ext;
  msg->revision = ctBEu32( house->revision );
  msg->numtiles = ctBEu16( static_cast<u16>( pdesign->TotalSize() ) );

  msg->buffer->planecount = planes;
  buffer_len = 1;
  for ( int i = 0; i < CUSTOM_HOUSE_NUM_PLANES; i++ )
  {
    // Skip empty floors
    if ( pdesign->floor_sizes[i] == 0 )
    {
      continue;
    }

    auto datas = pdesign->Compress( i, &success );
    if ( !success )  // compression error
    {
      return;
    }
    for ( const auto& data : datas )
    {
      const auto ulen = data.uncompr_length;
      const auto clen = ulen == 0 ? 0 : data.compr_length;
      planeheader = 0;
      planeheader |= ( ( mode << 4 ) << 24 );
      planeheader |= ( ( i & 0xF ) << 24 );
      planeheader |= ( ( ulen & 0xFF ) << 16 );
      planeheader |= ( ( clen & 0xFF ) << 8 );
      planeheader |= ( ( ( ulen >> 4 ) & 0xF0 ) | ( ( clen >> 8 ) & 0xF ) );
      // sbuflen is an estimate of the compressed size; check the real one before each write.
      if ( buffer_len + data_offset + 4 + clen > sbuflen )
      {
        POLLOG_ERRORLN( "Custom house {:#x}: compressed design does not fit its packet",
                        house->serial );
        return;
      }
      Clib::store_unaligned<u32>( &packet[buffer_len + data_offset], ctBEu32( planeheader ) );
      buffer_len += 4;
      memcpy( &( packet[buffer_len + data_offset] ), data.data.get(), clen );
      buffer_len += clen;
    }
  }
  if ( buffer_len + data_offset > 0xFFFF )
  {
    POLLOG_ERRORLN( "Custom house {:#x}: design needs {} bytes, more than one packet holds",
                    house->serial, buffer_len + data_offset );
    return;
  }
  msg->msglen = ctBEu16( static_cast<u16>( buffer_len ) + data_offset );
  msg->planebuffer_len = ctBEu16( static_cast<u16>( buffer_len ) );

  Core::networkManager.clientTransmit->AddToQueue( client, &packet[0], cfBEu16( msg->msglen ) );
  stored_packet->swap( packet );
}

void CustomHousesSendFullToInRange( UHouse* house, int design )
{
  Core::WorldIterator<Core::OnlinePlayerFilter>::InMaxVisualRange(
      house,
      [&]( Mobile::Character* chr )
      {
        if ( chr->in_visual_range( house ) )
          CustomHousesSendFull( house, chr->client, design );
      } );
}

void CustomHousesSendShort( UHouse* house, Network::Client* client )
{
  Network::PktHelper::PacketOut<Network::PktOut_BF_Sub1D> msg;
  msg->WriteFlipped<u16>( 13u );
  msg->offset += 2;
  msg->Write<u32>( house->serial_ext );
  msg->WriteFlipped<u32>( house->revision );
  msg.Send( client );
}

void UHouse::SetCustom( bool _custom )
{
  if ( custom == false && _custom == true )
    CustomHouseSetInitialState();

  custom = _custom;
}
void UHouse::CustomHouseSetInitialState()
{
  const MultiDef& def = multidef();
  auto size =
      Core::Pos2d( 1, 2 ) +
      ( def.maxrxyz.xy() - def.minrxyz.xy() );  //+1 to include offset 0 in -3..3, additional y+1
                                                // for front steps outside of multidef footprint
  Core::Vec2d xybase( (short)std::abs( def.minrxyz.x() ), (short)std::abs( def.minrxyz.y() ) );

  CurrentDesign.Clear();
  CurrentDesign.InitDesign( size.y(), size.x(), xybase.x(), xybase.y() );
  WorkingDesign.Clear();
  WorkingDesign.InitDesign( size.y(), size.x(), xybase.x(), xybase.y() );
  BackupDesign.Clear();
  BackupDesign.InitDesign( size.y(), size.x(), xybase.x(), xybase.y() );

  CurrentDesign.AddMultiAtOffset( multiid_, 0, 0, 0 );
  WorkingDesign = CurrentDesign;
  BackupDesign = CurrentDesign;
  std::vector<u8> newvec;
  WorkingCompressed.swap( newvec );

  std::vector<u8> newvec2;
  CurrentCompressed.swap( newvec2 );
}

void UHouse::CustomHousesQuit( Mobile::Character* chr, bool drop_changes, bool send_pkts,
                               bool stay_in_place )
{
  // a commit has already put its doors and teleporters into the world
  if ( waiting_for_accept && drop_changes )
  {
    WorkingDesign.ClearComponents( this );
    waiting_for_accept = false;
  }

  ItemList itemlist = get_working_design_items( this );

  // While a commit waits, its components stay, because the script may have set them up already. The
  // tiles of the old ones are kept aside until AcceptHouseCommit settles both designs.
  if ( waiting_for_accept )
    replaced_component_tiles = CurrentDesign.take_component_tiles();
  else
  {
    CurrentDesign.FillComponents( this );
    if ( drop_changes )
      WorkingDesign = CurrentDesign;
    else
      WorkingDesign.FillComponents( this, false );  // keep in sync
  }
  revision++;
  std::vector<u8> newvec;
  WorkingCompressed.swap( newvec );

  std::vector<u8> newvec2;
  CurrentCompressed.swap( newvec2 );
  if ( chr )
  {
    CustomHouseStopEditing( chr, this, itemlist, send_pkts, stay_in_place );
    if ( chr->client && send_pkts && chr->in_visual_range( this ) )
      CustomHousesSendFull( this, chr->client, HOUSE_DESIGN_CURRENT );
    if ( Core::gamestate.system_hooks.close_customhouse_hook )
    {
      Core::gamestate.system_hooks.close_customhouse_hook->call(
          send_pkts ? make_mobileref( chr ) : new Module::EOfflineCharacterRefObjImp( chr ),
          new Module::EMultiRefObjImp( this ) );
    }
  }
}
}  // namespace Pol::Multi
