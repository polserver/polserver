/** @file
 *
 * @par History
 * - 2009/09/03 MuadDib:   Relocation of multi related cpp/h
 */


#ifndef _CUSTOMHOUSES_H
#define _CUSTOMHOUSES_H

#include <cstddef>  // for size_t
#include <iosfwd>   // for testprint()
#include <list>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "clib/rawtypes.h"

namespace Pol
{
namespace Bscript
{
class ObjArray;
}
namespace Clib
{
class ConfigElem;
class StreamWriter;
}  // namespace Clib
namespace Network
{
class Client;
}
namespace Items
{
class Item;
}
namespace Mobile
{
class Character;
}
namespace Multi
{
class UHouse;
}
namespace Core
{
struct PKTBI_D7;
}
namespace Multi
{
#define CUSTOM_HOUSE_NUM_PLANES 6
#define DIRTY_TILE 0x31F4
#define TELEPORTER_START 0x181D
#define TELEPORTER_END 0x1828

class UHouse;
enum class StairDir;

enum
{
  HOUSE_DESIGN_CURRENT = 1,
  HOUSE_DESIGN_WORKING
};

struct CUSTOM_HOUSE_ELEMENT
{
  u8 z;
  u16 graphic;
  s32 xoffset;
  s32 yoffset;
};

struct CUSTOM_HOUSE_TILE_PACKET
{
  u32 uncompr_length;
  u32 compr_length;
  std::unique_ptr<unsigned char[]> data;
};

using HouseFloor = std::vector<std::vector<std::list<CUSTOM_HOUSE_ELEMENT>>>;  // vector of N-S rows
using HouseFloorRow = std::vector<std::list<CUSTOM_HOUSE_ELEMENT>>;  // vector of Z columns
using HouseFloorZColumn = std::list<CUSTOM_HOUSE_ELEMENT>;
// [][][][][][] - Xoffset vector
// | | | | | |  - vec of yoffsets
// v v v v v v
// [][][][][][] - lists of zoffsets
// [][][][][][]
using ItemList = std::list<Items::Item*>;

class CustomHouseElements
{
public:
  CustomHouseElements();
  CustomHouseElements( u32 _height, u32 _width, s32 xoffset, s32 yoffset );
  ~CustomHouseElements();

  void SetHeight( u32 _height );
  void SetWidth( u32 _width );
  size_t estimatedSize() const;
  HouseFloorZColumn* GetElementsAt( s32 xoffset, s32 yoffset );

  void AddElement( const CUSTOM_HOUSE_ELEMENT& elem );

  HouseFloor data;
  u32 height, width;
  s32 xoff, yoff;
};

class CustomHouseDesign
{
public:
  CustomHouseDesign();
  CustomHouseDesign( u32 _height, u32 _width, s32 xoffset, s32 yoffset );
  ~CustomHouseDesign();
  size_t estimatedSize() const;
  void InitDesign( u32 _height, u32 _width, s32 xoffset, s32 yoffset );

  CustomHouseDesign& operator=( const CustomHouseDesign& design );
  void Add( const CUSTOM_HOUSE_ELEMENT& elem );
  void AddOrReplace( const CUSTOM_HOUSE_ELEMENT& elem );
  void AddMultiAtOffset( u16 multiid, s8 x, s8 y, s8 z );

  bool Erase( u32 xoffset, u32 yoffset, u8 z, int minheight = 0 );
  // Prefers the element at exactly that z. Without one, any_z_on_plane takes another on its plane.
  bool EraseGraphicAt( u16 graphic, s32 xoffset, s32 yoffset, u8 z, bool any_z_on_plane = true );

  void ReplaceDirtFloor( s32 xoffset, s32 yoffset );
  void Clear();
  bool IsEmpty() const;

  std::vector<CUSTOM_HOUSE_TILE_PACKET> Compress( int floor, bool* success );

  unsigned int TotalSize() const;
  unsigned char NumUsedPlanes() const;

  void readProperties( Clib::ConfigElem& elem, const std::string& prefix );
  void printProperties( Clib::StreamWriter& sw, const std::string& prefix ) const;

  int floor_sizes[CUSTOM_HOUSE_NUM_PLANES];

  bool DeleteStairs( u16 id, s32 xoffset, s32 yoffset, s8 z );

  // assumes x,y already added with xoff and yoff
  inline bool ValidLocation( u32 xidx, u32 yidx ) { return !( xidx >= width || yidx >= height ); }
  static std::optional<StairDir> stair_direction( u16 id );
  static bool is_stair_block( u16 id );

  u32 height, width;  // total sizes including front steps
  s32 xoff, yoff;     // offsets from center west-most and north-most indicies are 0
  CustomHouseElements Elements[CUSTOM_HOUSE_NUM_PLANES];  // 5 planes

  static const u8 custom_house_z_xlate_table[CUSTOM_HOUSE_NUM_PLANES];
  // for testing
  void testprint( std::ostream& os ) const;

  void AddComponents( UHouse* house );
  void FillComponents( UHouse* house, bool add_as_component = true );
  void ClearComponents( UHouse* house );
  // Removes the door and teleporter tiles from the design and returns them.
  std::vector<CUSTOM_HOUSE_ELEMENT> take_component_tiles();
  Bscript::ObjArray* list_parts() const;

private:
  bool isEditableItem( UHouse* house, Items::Item* item );
  static int z_to_custom_house_table( u8 z );
};

// House Tool Command Implementations:
void CustomHousesAdd( Core::PKTBI_D7* msg );
void CustomHousesAddMulti( Core::PKTBI_D7* msg );
void CustomHousesErase( Core::PKTBI_D7* msg );
void CustomHousesClear( Core::PKTBI_D7* msg );
void CustomHousesQuit( Core::PKTBI_D7* msg );
void CustomHousesCommit( Core::PKTBI_D7* msg );
void CustomHousesSelectFloor( Core::PKTBI_D7* msg );
void CustomHousesBackup( Core::PKTBI_D7* msg );
void CustomHousesRestore( Core::PKTBI_D7* msg );
void CustomHousesSynch( Core::PKTBI_D7* msg );
void CustomHousesRevert( Core::PKTBI_D7* msg );
void CustomHousesRoofSelect( Core::PKTBI_D7* msg );
void CustomHousesRoofRemove( Core::PKTBI_D7* msg );
void CustomHousesSendFull( UHouse* house, Network::Client* client,
                           int design = HOUSE_DESIGN_CURRENT );
void CustomHousesSendFullToInRange( UHouse* house, int design );
void CustomHousesSendShort( UHouse* house, Network::Client* client );
void CustomHouseStopEditing( Mobile::Character* chr, UHouse* house, ItemList& itemlist,
                             bool send_pkts = true, bool stay_in_place = false );
}  // namespace Multi
}  // namespace Pol
#endif
