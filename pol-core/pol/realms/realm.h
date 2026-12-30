/** @file
 *
 * @par History
 * - 2005/06/01 Shinigami: added getmapshapes - to get access to mapshapes
 * - added getstatics - to fill a list with statics
 * - 2005/06/06 Shinigami: added readmultis derivative - to get a list of statics
 */


#ifndef POL_REALM_H
#define POL_REALM_H

#include <memory>
#include <set>
#include <stddef.h>
#include <string>
#include <vector>

#include "plib/mapcell.h"
#include "plib/mapshape.h"
#include "plib/maptile.h"
#include "plib/realmdescriptor.h"
#include "plib/uconst.h"
#include "plib/udatfile.h"

#include "pol/base/position.h"
#include "pol/base/range.h"
#include "pol/realms/WorldChangeReasons.h"
#include "pol/zone.h"

namespace Pol
{
namespace Core
{
class ItemsVector;
class ULWObject;
}  // namespace Core
namespace Mobile
{
class Character;
}
namespace Items
{
class Item;
}
namespace Multi
{
class UBoat;
class UMulti;
}
namespace Plib
{
class MapServer;
class MapTileServer;
class StaticEntryList;
class StaticServer;
}  // namespace Plib
namespace Realms
{
using MultiList = std::vector<Multi::UMulti*>;

class Realm
{
public:
  explicit Realm( const std::string& realm_name, const std::string& realm_path = "" );
  explicit Realm( const std::string& realm_name, Realm* realm );
  ~Realm();
  bool is_shadowrealm;
  Realm* baserealm;
  const std::string shadowname;
  bool has_decay;

  unsigned short width() const;
  unsigned short height() const;
  unsigned short grid_width() const;
  unsigned short grid_height() const;
  const Core::Range2d& area() const;
  const Core::Range2d& gridarea() const;

  Core::Zone& getzone_grid( const Core::Pos2d& pos ) const;
  Core::Zone& getzone( const Core::Pos2d& p ) const;

  unsigned season() const;

  bool valid( const Core::Pos2d& p ) const;
  bool valid( const Core::Pos3d& p ) const;
  const std::string name() const;

  // functions to broadcast entered- and leftarea events to items and npcs in the realm
  // boat: the boat that moved the mobile. Nothing else it carries gets an area event.
  void notify_moved( Mobile::Character& whomoved, const Multi::UBoat* boat = nullptr );
  void notify_unhid( Mobile::Character& whounhid );
  void notify_resurrected( Mobile::Character& whoressed );
  void notify_entered( Mobile::Character& whoentered );
  void notify_left( Mobile::Character& wholeft, const Multi::UBoat* boat = nullptr );

  void add_mobile( const Mobile::Character& chr, WorldChangeReason reason );
  void remove_mobile( const Mobile::Character& chr, WorldChangeReason reason );

  void add_toplevel_item( const Items::Item& item );
  void remove_toplevel_item( const Items::Item& item );

  void add_multi( const Multi::UMulti& multi );
  void remove_multi( const Multi::UMulti& multi );

  unsigned int mobile_count() const;
  unsigned int offline_mobile_count() const;
  unsigned int toplevel_item_count() const;
  unsigned int multi_count() const;

  bool walkheight( const Core::Pos2d& p, short oldz, short* newz, Multi::UMulti** pmulti,
                   Items::Item** pwalkon, bool doors_block, Plib::MOVEMODE movemode,
                   short* gradual_boost = nullptr, Multi::UMulti* skip_shapes_for = nullptr );
  bool walkheight( const Mobile::Character* chr, const Core::Pos2d& p, short oldz, short* newz,
                   Multi::UMulti** pmulti, Items::Item** pwalkon, short* gradual_boost = nullptr );

  bool lowest_walkheight( const Core::Pos2d& p, short oldz, short* newz, Multi::UMulti** pmulti,
                          Items::Item** pwalkon, bool doors_block, Plib::MOVEMODE movemode,
                          short* gradual_boost = nullptr );

  [[nodiscard]] std::vector<std::tuple<short, Multi::UMulti*, Items::Item*>> get_walkheights(
      const Core::Pos2d& pos, short minz, short maxz, Plib::MOVEMODE movemode,
      bool doors_block ) const;

  bool dropheight( const Core::Pos3d& drop, short chrz, short* newz, Multi::UMulti** pmulti );

  bool has_los( const Core::ULWObject& att, const Core::ULWObject& tgt ) const;

  bool navigable( const Core::Pos3d& p, short height ) const;

  Multi::UMulti* find_supporting_multi( const Core::Pos3d& pos ) const;

  bool lowest_standheight( const Core::Pos2d& pos, short* z ) const;
  bool findstatic( const Core::Pos2d& pos, unsigned short objtype ) const;
  void getstatics( Plib::StaticEntryList& statics, const Core::Pos2d& pos ) const;
  bool groundheight( const Core::Pos2d& pos, short* z ) const;
  Plib::MAPTILE_CELL getmaptile( const Core::Pos2d& pos ) const;
  void getmapshapes( Plib::MapShapeList& shapes, const Core::Pos2d& pos,
                     unsigned int anyflags ) const;
  void readmultis( Plib::MapShapeList& vec, const Core::Pos2d& pos, unsigned int flags ) const;
  void readmultis( Plib::MapShapeList& vec, const Core::Pos2d& pos, unsigned int flags,
                   MultiList& mvec, Multi::UMulti* skip_shapes_for = nullptr ) const;
  void readmultis( Plib::StaticList& vec, const Core::Pos2d& pos ) const;

  void readdynamics( Plib::MapShapeList& vec, const Core::Pos2d& pos,
                     Core::ItemsVector& walkon_items, bool doors_block, unsigned int flags,
                     Multi::UMulti* skip_dynamics_for = nullptr ) const;

  void read_walkable_dynamics( Plib::MapShapeList& vec, const Core::Pos2d& pos,
                               Core::ItemsVector& walkon_items, bool doors_block,
                               Multi::UMulti* skip_dynamics_for = nullptr ) const
  {
    return readdynamics( vec, pos, walkon_items, doors_block, Plib::FLAG::WALKBLOCK,
                         skip_dynamics_for );
  }

  std::set<unsigned int> global_hulls;  // xy-smashed together
  unsigned getUOMapID() const;
  unsigned getNumStaticPatches() const;
  unsigned getNumMapPatches() const;
  static unsigned int encode_global_hull( const Core::Pos2d& pos );

protected:
  struct LosCache
  {
    LosCache() : last_pos(), shapes(), dyn_items(){};
    Core::Pos2d last_pos;
    Plib::MapShapeList shapes;
    std::vector<Items::Item*> dyn_items;
  };

  static void standheight( Plib::MOVEMODE movemode, Plib::MapShapeList& shapes, short oldz,
                           bool* result, short* newz, short* gradual_boost = nullptr );

  static void lowest_standheight( Plib::MOVEMODE movemode, Plib::MapShapeList& shapes, short oldz,
                                  bool* result, short* newz, short* gradual_boost = nullptr );

  static Plib::MapShapeList get_standheights( Plib::MOVEMODE movemode, Plib::MapShapeList shapes,
                                              short minz, short maxz );

  static bool dropheight( Plib::MapShapeList& shapes, short dropz, short chrz, short* newz );

  static bool dynamic_item_blocks_los( const Core::Pos3d& pos, LosCache& cache );
  bool static_item_blocks_los( const Core::Pos3d& pos, LosCache& cache ) const;
  bool los_blocked( const Core::ULWObject& att, const Core::ULWObject& target,
                    const Core::Pos3d& pos, LosCache& cache ) const;

  Multi::UMulti* find_supporting_multi( MultiList& mvec, short z ) const;

private:
  const Plib::RealmDescriptor _descriptor;
  unsigned int _mobile_count;
  unsigned int _offline_count;
  unsigned int _toplevel_item_count;
  unsigned int _multi_count;
  std::unique_ptr<Plib::MapServer> _mapserver;
  std::unique_ptr<Plib::StaticServer> _staticserver;
  std::unique_ptr<Plib::MapTileServer> _maptileserver;
  Core::Zone** zone;  // y first
  Core::Range2d _area;
  Core::Range2d _gridarea;

public:
  size_t sizeEstimate() const;
  Realm& operator=( const Realm& ) = delete;
  Realm( const Realm& ) = delete;
};


inline unsigned int Realm::mobile_count() const
{
  return _mobile_count;
}
inline unsigned int Realm::offline_mobile_count() const
{
  return _offline_count;
}
inline unsigned int Realm::toplevel_item_count() const
{
  return _toplevel_item_count;
}
inline unsigned int Realm::multi_count() const
{
  return _multi_count;
}

inline void Realm::add_toplevel_item( const Items::Item& /*item*/ )
{
  ++_toplevel_item_count;
}
inline void Realm::remove_toplevel_item( const Items::Item& /*item*/ )
{
  --_toplevel_item_count;
}

inline void Realm::add_multi( const Multi::UMulti& /*multi*/ )
{
  ++_multi_count;
}
inline void Realm::remove_multi( const Multi::UMulti& /*multi*/ )
{
  --_multi_count;
}

inline unsigned Realm::getUOMapID() const
{
  return _descriptor.uomapid;
};
inline unsigned Realm::getNumStaticPatches() const
{
  return _descriptor.num_static_patches;
};
inline unsigned Realm::getNumMapPatches() const
{
  return _descriptor.num_map_patches;
};
inline unsigned int Realm::encode_global_hull( const Core::Pos2d& pos )
{
  return ( static_cast<unsigned int>( pos.x() ) << 16 ) | pos.y();
}

inline unsigned short Realm::width() const
{
  return _descriptor.width;
}
inline unsigned short Realm::height() const
{
  return _descriptor.height;
}
inline const Core::Range2d& Realm::area() const
{
  return _area;
}
inline const Core::Range2d& Realm::gridarea() const
{
  return _gridarea;
}

inline Core::Zone& Realm::getzone_grid( const Core::Pos2d& p ) const
{
  return zone[p.y()][p.x()];
}
inline Core::Zone& Realm::getzone( const Core::Pos2d& p ) const
{
  return getzone_grid( Core::Pos2d( p.x() >> Plib::WGRID_SHIFT, p.y() >> Plib::WGRID_SHIFT ) );
}


}  // namespace Realms
}  // namespace Pol
#endif
