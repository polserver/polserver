/** @file
 *
 * @par History
 * - 2005/06/06 Shinigami: added readobjects - to get a list of statics
 * - 2009/09/03 MuadDib:   Relocation of multi related cpp/h
 */

#ifndef _HOUSE_H
#define _HOUSE_H

#include <cstddef>
#include <functional>
#include <list>
#include <string>
#include <utility>
#include <vector>

#include "clib/rawtypes.h"
#include "plib/udatfile.h"
#include "pol/item/item.h"
#include "pol/multi/customhouses.h"
#include "pol/multi/multi.h"
#include "pol/reftypes.h"

namespace Pol
{
namespace Bscript
{
class Executor;
}  // namespace Bscript
namespace Clib
{
class ConfigElem;
class StreamWriter;
}  // namespace Clib
namespace Core
{
class UObject;
class UOExecutor;
class ExportScript;
}  // namespace Core
namespace Items
{
class ItemDesc;
}  // namespace Items
namespace Mobile
{
class Character;
}  // namespace Mobile
namespace Plib
{
class MapShapeList;
}  // namespace Plib
namespace Realms
{
class Realm;
}  // namespace Realms
}  // namespace Pol


namespace Pol::Multi
{
using ItemList = std::list<Items::Item*>;
using MobileList = std::list<Mobile::Character*>;
class MultiDef;

class UHouse final : public UMulti
{
  using base = UMulti;

  // Components are not removed from the list when destroyed by the core,
  // so you should always check if the component is an orphan.
  using Component = Core::ItemRef;
  using Components = std::vector<Component>;

public:
  static Bscript::BObjectImp* scripted_create( const Items::ItemDesc& descriptor,
                                               const Core::Pos4d& pos, int flags );

  static bool is_valid_position( const Multi::MultiDef* md, const Core::Pos4d& pos, int flags,
                                 std::string& why_not, Multi::UMulti* existing );

  void destroy_components();
  void change_multiid( u16 multiid, bool recreate_components );

  CustomHouseDesign CurrentDesign;
  CustomHouseDesign WorkingDesign;
  CustomHouseDesign BackupDesign;
  // Doors and teleporters of CurrentDesign, while a commit waits with the editor closed
  std::vector<CUSTOM_HOUSE_ELEMENT> replaced_component_tiles;
  std::vector<u8> CurrentCompressed;
  std::vector<u8> WorkingCompressed;

  bool IsCustom() const { return custom; };
  void SetCustom( bool custom );
  void CustomHouseSetInitialState();
  static UHouse* FindWorkingHouse( u32 chrserial );
  bool IsEditing() const { return editing; }
  bool IsWaitingForAccept() const { return waiting_for_accept; }
  bool editing;
  bool waiting_for_accept;
  int editing_floor_num;
  u32 revision;

  void register_object( Core::UObject* obj ) override;
  void unregister_object( Core::UObject* obj ) override;

  Core::Range3d current_box() const override;

  void ClearSquatters();
  bool add_component( Items::Item* item, s32 xoff, s32 yoff, s16 zoff );
  bool add_component( Component component );
  bool erase_component( Items::Item* item );
  static void list_contents( const UHouse* house, ItemList& items_in, MobileList& chrs_in );
  static ItemList get_working_design_items( UHouse* house );
  void AcceptHouseCommit( Mobile::Character* chr, bool accept );
  // Puts the character on the front step, unless stay_in_place is set.
  void CustomHousesQuit( Mobile::Character* chr, bool drop_changes, bool send_pkts = true,
                         bool stay_in_place = false );

  ~UHouse() override = default;
  size_t estimatedSize() const override;
  bool get_method_hook( const char* methodname, Bscript::Executor* ex, Core::ExportScript** hook,
                        unsigned int* PC ) const override;

  void readProperties( Clib::ConfigElem& elem ) override;
  void printProperties( Clib::StreamWriter& sw ) const override;

  /// Visit each component that still exists. The list keeps entries for components the core has
  /// destroyed, so skipping orphans belongs here rather than at every caller.
  void for_each_component( const std::function<void( Items::Item& )>& f ) const;

protected:
  explicit UHouse( const Items::ItemDesc& itemdesc );
  void create_components();

  Bscript::BObjectImp* script_method_id( const int id, Core::UOExecutor& ex ) override;
  Bscript::BObjectImp* get_script_member( const char* membername ) const override;
  Bscript::BObjectImp* get_script_member_id( const int id ) const override;  /// id test
  bool script_isa( unsigned isatype ) const override;
  class UHouse* as_house() override;
  bool readshapes( Plib::MapShapeList& vec, short shape_x, short shape_y, short zbase ) override;
  bool readobjects( Plib::StaticList& vec, short obj_x, short obj_y, short zbase ) override;
  Bscript::ObjArray* component_list() const;
  Bscript::ObjArray* items_list() const;
  Bscript::ObjArray* mobiles_list() const;

  friend class UMulti;
  friend class CustomHouseDesign;

  Components* get_components() { return &components_; }
  bool custom;

private:
  using Squatter = Core::UObjectRef;
  using Squatters = std::vector<Squatter>;
  Squatters squatters_;

  /**
   * Checks if item can be added as component: an Item can't be a component in two houses, and it
   * has to be standing in the world, which is where every part of a house is.
   *
   * The second half is what makes erase_component enough to keep the list honest: an item that
   * leaves the world is dropped from it, so nothing else can put a contained one back in.
   *
   * @param item Pointer to the item to be added
   */
  inline bool can_add_component( const Items::Item* item )
  {
    return item->house() == nullptr && item->location().holds<Items::InWorld>();
  }
  /**
   * Adds an Item as component, performs no checks, internal usage
   */
  inline void add_component_no_check( Component item )
  {
    item->house( this );
    components_.push_back( std::move( item ) );
  }

  /**
   * Stores ItemRefs that are part of this house (eg. sign, doors, etc...)
   *
   * @warning Do not add items directly, use add_component(component) instead, because
   *          the mattching house() dinamyc property must be set on the item being added
   * @see add_component
   */
  Components components_;
};


Bscript::BObjectImp* destroy_house( UHouse* house );
}  // namespace Pol::Multi

#endif
