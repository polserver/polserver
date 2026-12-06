/** @file
 *
 * @par History
 * - 2009/08/25 Shinigami: STLport-5.2.1 fix: init order changed of realm and saveonexit_
 * - 2009/09/14 MuadDib:   UObject::setgraphic added error printing.
 * - 2009/12/02 Turley:    added config.max_tile_id - Tomi
 */


#include "pol/uobject.h"

#include "pol/loadstats.h"

#include <atomic>
#include <iosfwd>
#include <stddef.h>
#include <string>
#include <utility>

#include "clib/cfgelem.h"
#include "clib/logfacility.h"
#include "clib/passert.h"
#include "clib/rawtypes.h"
#include "clib/refptr.h"
#include "clib/streamsaver.h"
#include "clib/strutil.h"
#include "plib/clidata.h"
#include "plib/objtype.h"
#include "plib/systemstate.h"
#include "plib/uconst.h"
#include "pol/baseobject.h"
#include "pol/dynproperties.h"
#include "pol/globals/state.h"
#include "pol/globals/uvars.h"
#include "pol/item/itemdesc.h"
#include "pol/proplist.h"
#include "pol/realms/realm.h"
#include "pol/realms/realms.h"
#include "pol/syshookscript.h"
#include "pol/tooltips.h"
#include "pol/uobjcnt.h"


namespace Pol::Core
{
std::set<UObject*> unreaped_orphan_instances;

void display_unreaped_orphan_instances()
{
  Clib::StreamWriter sw{ "orphans.txt" };

  for ( auto& obj : unreaped_orphan_instances )
  {
    sw.comment( "{}, {}", obj->name(), obj->ref_counted_count() );
    obj->printOnDebug( sw );
  }
  if ( !unreaped_orphan_instances.empty() )
    INFO_PRINT( "orphans detected, check orphans.txt" );
}


std::atomic<unsigned int> UObject::dirty_writes;
std::atomic<unsigned int> UObject::clean_writes;

UObject::UObject( u32 objtype, UOBJ_CLASS i_uobj_class )
    : ref_counted(),
      ULWObject( i_uobj_class ),
      DynamicPropsHolder(),
      serial_ext( 0 ),
      objtype_( objtype ),
      color( 0 ),
      facing( Core::FACING_N ),
      _rev( 0 ),
      name_( "" ),
      flags_(),
      proplist_( CPropProfiler::class_to_type( i_uobj_class ) )
{
  graphic = Items::getgraphic( objtype );
  flags_.set( OBJ_FLAGS::DIRTY );
  flags_.set( OBJ_FLAGS::SAVE_ON_EXIT );
  height = Plib::tileheight( graphic );
  ++stateManager.uobjcount.uobject_count;
}

UObject::~UObject()
{
  if ( ref_counted::count() != 0 )
  {
    POLLOG_INFOLN( "Ouch! UObject::~UObject() with count()=={}", ref_counted::count() );
  }
  passert( ref_counted::count() == 0 );
  if ( serial == 0 )
  {
    --stateManager.uobjcount.unreaped_orphans;
  }
  --stateManager.uobjcount.uobject_count;
}

size_t UObject::estimatedSize() const
{
  size_t size = sizeof( UObject ) + proplist_.estimatedSize();
  size += estimateSizeDynProps();
  return size;
}

//
//    Every UObject is registered with the objecthash after creation.
//    (This can't happen in the ctor since the object isn't fully created yet)
//
//    Scripts may still reference any object, so rather than outright delete,
//    we set its serial to 0 (marking it "orphan", though "zombie" would probably be a better term).
//    Later, when all _other_ references to the object have been deleted,
//    objecthash.Reap() will remove its reference to this object, deleting it.
//
void UObject::destroy()
{
  mark_orphan();  // the base object is in no registry, so there is nothing to leave first
}

void UObject::mark_orphan()
{
  if ( serial != 0 )
  {
    if ( ref_counted::count() < 1 )
    {
      POLLOG_INFOLN( "Ouch! UObject::destroy() with count()=={}", ref_counted::count() );
    }

    set_dirty();  // we will have to write a 'object deleted' directive once

    serial =
        0;  // used to set serial_ext to 0.  This way, if debugging, one can find out the old serial
    passert( ref_counted::count() >= 1 );

    ++stateManager.uobjcount.unreaped_orphans;
  }
}

bool UObject::dirty() const
{
  return flags_.get( OBJ_FLAGS::DIRTY );
}

void UObject::clear_dirty() const
{
  if ( dirty() )
    ++dirty_writes;
  else
    ++clean_writes;
  flags_.remove( OBJ_FLAGS::DIRTY );
}

bool UObject::getprop( const std::string& propname, std::string& propval ) const
{
  return proplist_.getprop( propname, propval );
}

void UObject::setprop( const std::string& propname, const std::string& propvalue )
{
  if ( propname[0] != '#' )
    set_dirty();
  proplist_.setprop( propname, propvalue );  // VOID_RETURN
}

void UObject::eraseprop( const std::string& propname )
{
  if ( propname[0] != '#' )
    set_dirty();
  proplist_.eraseprop( propname );  // VOID_RETURN
}

void UObject::copyprops( const UObject& from )
{
  set_dirty();
  proplist_.copyprops( from.proplist_ );
}

void UObject::copyprops( const PropertyList& proplist )
{
  set_dirty();
  proplist_.copyprops( proplist );
}

void UObject::getpropnames( std::vector<std::string>& propnames ) const
{
  proplist_.getpropnames( propnames );
}

const PropertyList& UObject::getprops() const
{
  return proplist_;
}

std::string UObject::name() const
{
  return name_;
}

std::string UObject::description() const
{
  return name_;
}

void UObject::setname( const std::string& newname )
{
  set_dirty();
  increv();
  send_object_cache_to_inrange( this );
  name_ = newname;
}

UObject* UObject::owner()
{
  return nullptr;
}

const UObject* UObject::owner() const
{
  return nullptr;
}

UObject* UObject::self_as_owner()
{
  return this;
}

const UObject* UObject::self_as_owner() const
{
  return this;
}

UObject* UObject::toplevel_owner()
{
  return this;
}

const UObject* UObject::toplevel_owner() const
{
  return this;
}

Pos3d UObject::local_position() const
{
  return pos3d();
}

bool UObject::has_world_position() const
{
  return true;
}

Realms::Realm* UObject::toplevel_realm() const
{
  // Whatever the walk ends at answers for itself rather than being interrogated from here, because
  // the end of the walk is not always the end of the question: a container held on a cursor holds
  // no world position, but the one holding it is standing somewhere, and only that container knows
  // to ask. Handing back its field instead would put everything inside it in no realm at all.
  if ( const UObject* top = toplevel_owner(); top != this )
    return top->toplevel_realm();

  // Nothing holds this, so the field is the answer -- but only if it names somewhere real.
  return has_world_position() ? stored_realm() : nullptr;
}

void UObject::setposition( Pos4d newpos )
{
  set_dirty();
  pos( std::move( newpos ) );
}

UFACING UObject::direction_toward( UObject* other ) const
{
  return pos2d().direction_toward( other->toplevel_owner()->pos2d() );
}
UFACING UObject::direction_toward( const Pos2d& other ) const
{
  return pos2d().direction_toward( other );
}
UFACING UObject::direction_away( UObject* other ) const
{
  return pos2d().direction_away( other->toplevel_owner()->pos2d() );
}
UFACING UObject::direction_away( const Pos2d& other ) const
{
  return pos2d().direction_away( other );
}

void UObject::printProperties( Clib::StreamWriter& sw ) const
{
  using namespace fmt::literals;
  using namespace fmt;

  if ( !name_.get().empty() )
    sw.add<"Name">( name_.get() );

  sw.add_hex<"Serial">( serial );
  sw.add_hex<"ObjType">( objtype_ );
  sw.add_hex<"Graphic">( graphic );

  if ( color != 0 )
    sw.add_hex<"Color">( color );

  const Pos3d local = local_position();
  sw.add<"X">( local.x() );
  sw.add<"Y">( local.y() );
  sw.add<"Z">( (int)local.z() );

  if ( facing )
    sw.add<"Facing">( static_cast<int>( facing ) );

  sw.add<"Revision">( rev() );
  // The world this can be reached in, which for anything held by something else is its holder's
  // -- the same value the borrowed copy used to carry. Something in no world at all still names the
  // default realm, as it always has: nothing reads the line back for those, and dropping it would
  // change the file format rather than just the value in it.
  if ( const Realms::Realm* in_world = toplevel_realm(); in_world != nullptr )
    sw.add<"Realm">( in_world->name() );
  else
    sw.add<"Realm">( "britannia" );


  if ( has_fire_resist() )
  {
    if ( s16 value = fire_resist().mod; value )
      sw.add<"FireResistMod">( value );
  }
  if ( has_cold_resist() )
  {
    if ( s16 value = cold_resist().mod; value )
      sw.add<"ColdResistMod">( value );
  }
  if ( has_energy_resist() )
  {
    if ( s16 value = energy_resist().mod; value )
      sw.add<"EnergyResistMod">( value );
  }
  if ( has_poison_resist() )
  {
    if ( s16 value = poison_resist().mod; value )
      sw.add<"PoisonResistMod">( value );
  }
  if ( has_physical_resist() )
  {
    if ( s16 value = physical_resist().mod; value )
      sw.add<"PhysicalResistMod">( value );
  }

  if ( has_fire_damage() )
  {
    if ( s16 value = fire_damage().mod; value )
      sw.add<"FireDamageMod">( value );
  }
  if ( has_cold_damage() )
  {
    if ( s16 value = cold_damage().mod; value )
      sw.add<"ColdDamageMod">( value );
  }
  if ( has_energy_damage() )
  {
    if ( s16 value = energy_damage().mod; value )
      sw.add<"EnergyDamageMod">( value );
  }
  if ( has_poison_damage() )
  {
    if ( s16 value = poison_damage().mod; value )
      sw.add<"PoisonDamageMod">( value );
  }
  if ( has_physical_damage() )
  {
    if ( s16 value = physical_damage().mod; value )
      sw.add<"PhysicalDamageMod">( value );
  }

  if ( has_lower_reagent_cost() )
  {
    if ( s16 value = lower_reagent_cost().mod; value )
      sw.add<"LowerReagentCostMod">( value );
  }
  if ( has_defence_increase() )
  {
    if ( s16 value = defence_increase().mod; value )
      sw.add<"DefenceIncreaseMod">( value );
  }
  if ( has_defence_increase_cap() )
  {
    if ( s16 value = defence_increase_cap().mod; value )
      sw.add<"DefenceIncreaseCapMod">( value );
  }
  if ( has_lower_mana_cost() )
  {
    if ( s16 value = lower_mana_cost().mod; value )
      sw.add<"LowerManaCostMod">( value );
  }
  if ( has_hit_chance() )
  {
    if ( s16 value = hit_chance().mod; value )
      sw.add<"HitChanceMod">( value );
  }
  if ( has_fire_resist_cap() )
  {
    if ( s16 value = fire_resist_cap().mod; value )
      sw.add<"FireResistCapMod">( value );
  }
  if ( has_cold_resist_cap() )
  {
    if ( s16 value = cold_resist_cap().mod; value )
      sw.add<"ColdResistCapMod">( value );
  }
  if ( has_energy_resist_cap() )
  {
    if ( s16 value = energy_resist_cap().mod; value )
      sw.add<"EnergyResistCapMod">( value );
  }
  if ( has_physical_resist_cap() )
  {
    if ( s16 value = physical_resist_cap().mod; value )
      sw.add<"PhysicalResistCapMod">( value );
  }
  if ( has_poison_resist_cap() )
  {
    if ( s16 value = poison_resist_cap().mod; value )
      sw.add<"PoisonResistCapMod">( value );
  }
  if ( has_spell_damage_increase() )
  {
    if ( s16 value = spell_damage_increase().mod; value )
      sw.add<"SpellDamageIncreaseMod">( value );
  }
  if ( has_faster_casting() )
  {
    if ( s16 value = faster_casting().mod; value )
      sw.add<"FasterCastingMod">( value );
  }
  if ( has_faster_cast_recovery() )
  {
    if ( s16 value = faster_cast_recovery().mod; value )
      sw.add<"FasterCastRecoveryMod">( value );
  }
  if ( has_luck() )
  {
    if ( s16 value = luck().mod; value )
      sw.add<"LuckMod">( value );
  }
  if ( has_swing_speed_increase() )
  {
    if ( s16 value = swing_speed_increase().mod; value )
      sw.add<"SwingSpeedIncreaseMod">( value );
  }
  if ( has_min_attack_range_increase() )
  {
    if ( s16 value = min_attack_range_increase().mod; value )
      sw.add<"MinAttackRangeIncreaseMod">( value );
  }
  if ( has_max_attack_range_increase() )
  {
    if ( s16 value = max_attack_range_increase().mod; value )
      sw.add<"MaxAttackRangeIncreaseMod">( value );
  }
  if ( has_damage_increase() )
  {
    if ( s16 value = damage_increase().mod; value )
      sw.add<"DamageIncreaseMod">( value );
  }


  proplist_.printProperties( sw );
}

void UObject::printDebugProperties( Clib::StreamWriter& sw ) const
{
  sw.comment( "uobj_class: {}", (int)uobj_class() );
}

/// Fixes invalid graphic, moving here to allow it to be overridden in subclass (see Multi)
void UObject::fixInvalidGraphic()
{
  if ( graphic > ( Plib::systemstate.config.max_tile_id ) )
    graphic = GRAPHIC_NODRAW;
}

void UObject::readProperties( Clib::ConfigElem& elem )
{
  name_ = elem.remove_string( "NAME", "" );

  // serial, objtype extracted by caller
  graphic = elem.remove_ushort( "GRAPHIC", static_cast<u16>( objtype_ ) );
  fixInvalidGraphic();

  height = Plib::tileheight( graphic );

  color = elem.remove_ushort( "COLOR", 0 );


  std::string realmstr = elem.remove_string( "Realm", "britannia" );
  auto* realm_tmp = find_realm( realmstr );
  if ( !realm_tmp )
  {
    ERROR_PRINTLN( "{} '{}' ({:#x}): has an invalid realm property '{}'.", classname(), name(),
                   serial, realmstr );
    throw std::runtime_error( "Data integrity error" );
  }
  setposition( Pos4d( elem.remove_ushort( "X" ), elem.remove_ushort( "Y" ),
                      static_cast<s8>( elem.remove_int( "Z" ) ), realm_tmp ) );

  unsigned short tmp = elem.remove_ushort( "FACING", 0 );
  setfacing( static_cast<unsigned char>( tmp ) );

  _rev = elem.remove_ulong( "Revision", 0 );

  s16 mod_value = static_cast<s16>( elem.remove_int( "FIRERESISTMOD", 0 ) );
  if ( mod_value != 0 )
    fire_resist( fire_resist().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "COLDRESISTMOD", 0 ) );
  if ( mod_value != 0 )
    cold_resist( cold_resist().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "ENERGYRESISTMOD", 0 ) );
  if ( mod_value != 0 )
    energy_resist( energy_resist().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "POISONRESISTMOD", 0 ) );
  if ( mod_value != 0 )
    poison_resist( poison_resist().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "PHYSICALRESISTMOD", 0 ) );
  if ( mod_value != 0 )
    physical_resist( physical_resist().setAsMod( mod_value ) );

  mod_value = static_cast<s16>( elem.remove_int( "FIREDAMAGEMOD", 0 ) );
  if ( mod_value != 0 )
    fire_damage( fire_damage().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "COLDDAMAGEMOD", 0 ) );
  if ( mod_value != 0 )
    cold_damage( cold_damage().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "ENERGYDAMAGEMOD", 0 ) );
  if ( mod_value != 0 )
    energy_damage( energy_damage().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "POISONDAMAGEMOD", 0 ) );
  if ( mod_value != 0 )
    poison_damage( poison_damage().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "PHYSICALDAMAGEMOD", 0 ) );
  if ( mod_value != 0 )
    physical_damage( physical_damage().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "DEFENCEINCREASEMOD", 0 ) );
  if ( mod_value != 0 )
    defence_increase( defence_increase().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "DEFENCEINCREASECAPMOD", 0 ) );
  if ( mod_value != 0 )
    defence_increase_cap( defence_increase_cap().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "LOWERMANACOSTMOD", 0 ) );
  if ( mod_value != 0 )
    lower_mana_cost( lower_mana_cost().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "HITCHANCEMOD", 0 ) );
  if ( mod_value != 0 )
    hit_chance( hit_chance().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "FIRERESISTCAPMOD", 0 ) );
  if ( mod_value != 0 )
    fire_resist_cap( fire_resist_cap().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "COLDRESISTCAPMOD", 0 ) );
  if ( mod_value != 0 )
    cold_resist_cap( cold_resist_cap().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "ENERGYRESISTCAPMOD", 0 ) );
  if ( mod_value != 0 )
    energy_resist_cap( energy_resist_cap().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "POISONRESISTCAPMOD", 0 ) );
  if ( mod_value != 0 )
    poison_resist_cap( poison_resist_cap().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "PHYSICALRESISTCAPMOD", 0 ) );
  if ( mod_value != 0 )
    physical_resist_cap( physical_resist_cap().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "LOWERREAGENTCOSTMOD", 0 ) );
  if ( mod_value != 0 )
    lower_reagent_cost( lower_reagent_cost().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "SPELLDAMAGEINCREASEMOD", 0 ) );
  if ( mod_value != 0 )
    spell_damage_increase( spell_damage_increase().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "FASTERCASTINGMOD", 0 ) );
  if ( mod_value != 0 )
    faster_casting( faster_casting().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "FASTERCASTRECOVERYMOD", 0 ) );
  if ( mod_value != 0 )
    faster_cast_recovery( faster_cast_recovery().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "LUCKMOD", 0 ) );
  if ( mod_value != 0 )
    luck( luck().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "SWINGSPEEDINCREASEMOD", 0 ) );
  if ( mod_value != 0 )
    swing_speed_increase( swing_speed_increase().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "MINATTACKRANGEINCREASEMOD", 0 ) );
  if ( mod_value != 0 )
    min_attack_range_increase( min_attack_range_increase().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "MAXATTACKRANGEINCREASEMOD", 0 ) );
  if ( mod_value != 0 )
    max_attack_range_increase( max_attack_range_increase().setAsMod( mod_value ) );
  mod_value = static_cast<s16>( elem.remove_int( "DAMAGEINCREASEMOD", 0 ) );
  if ( mod_value != 0 )
    damage_increase( damage_increase().setAsMod( mod_value ) );


  {
    // Timed here and not inside proplist.cpp: runecl compiles that file and has no loader to
    // report on.
    LoadPhase phase( &worldLoadStats.cprops_ns );
    proplist_.readProperties( elem,
                              [this] { return fmt::format( "{} {:#x}", classname(), serial ); } );
  }
}

void UObject::printSelfOn( Clib::StreamWriter& sw ) const
{
  printOn( sw );
}

void UObject::printOn( Clib::StreamWriter& sw ) const
{
  sw.begin( classname() );
  printProperties( sw );
  sw.end();
}

void UObject::printOnDebug( Clib::StreamWriter& sw ) const
{
  sw.begin( classname() );
  printProperties( sw );
  printDebugProperties( sw );
  sw.end();
}

bool UObject::setgraphic( u16 /*newgraphic*/ )
{
  ERROR_PRINTLN(
      "UOBject::SetGraphic used, object class does not have a graphic member! Object Serial: {:#x}",
      serial );
  return false;
}

bool UObject::setcolor( u16 newcolor )
{
  set_dirty();

  if ( color != newcolor )
  {
    color = newcolor;
    on_color_changed();
  }

  return true;
}

void UObject::on_color_changed() {}

void UObject::on_facing_changed() {}

bool UObject::saveonexit() const
{
  return flags_.get( OBJ_FLAGS::SAVE_ON_EXIT );
}

void UObject::saveonexit( bool newvalue )
{
  flags_.change( OBJ_FLAGS::SAVE_ON_EXIT, newvalue );
}

const char* UObject::target_tag() const
{
  return "object";
}

bool UObject::get_method_hook( const char* methodname, Bscript::Executor* ex, ExportScript** hook,
                               unsigned int* PC ) const
{
  return gamestate.system_hooks.get_method_hook( gamestate.system_hooks.uobject_method_script.get(),
                                                 methodname, ex, hook, PC );
}
}  // namespace Pol::Core
