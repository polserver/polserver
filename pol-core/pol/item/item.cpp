/** @file
 *
 * @par History
 * - 2006/03/01 MuadDib:   Altered the decayat_gameclock_ check (to check for != 0).
 * - 2008/12/17 MuadDub:   Added item.tile_layer - returns layer entry from tiledata/tiles.cfg
 * - 2009/08/06 MuadDib:   Added gotten_by code for items.
 * - 2009/08/25 Shinigami: STLport-5.2.1 fix: new_ar not used
 * - 2009/09/03 MuadDib:   Changes for account related source file relocation
 *                         Changes for multi related source file relocation
 * - 2009/12/02 Turley:    added config.max_tile_id - Tomi
 */

#include "pol/item/item.h"

#include <exception>
#include <map>
#include <string>
#include <vector>

#include "bscript/berror.h"
#include "bscript/blong.h"
#include "bscript/eprog.h"
#include "bscript/executor.h"
#include "clib/cfgelem.h"
#include "clib/passert.h"
#include "clib/refptr.h"
#include "clib/streamsaver.h"
#include "plib/clidata.h"
#include "plib/mapcell.h"
#include "plib/objtype.h"
#include "plib/systemstate.h"

#include "pol/containr.h"
#include "pol/eventid.h"
#include "pol/gameclck.h"
#include "pol/globals/settings.h"
#include "pol/globals/uvars.h"
#include "pol/item/itemdesc.h"
#include "pol/mobile/charactr.h"
#include "pol/module/uomod.h"
#include "pol/multi/boat.h"
#include "pol/network/client.h"
#include "pol/network/packetdefs.h"
#include "pol/proplist.h"
#include "pol/regions/resource.h"
#include "pol/scrdef.h"
#include "pol/scrsched.h"
#include "pol/scrstore.h"
#include "pol/syshookscript.h"
#include "pol/tooltips.h"
#include "pol/ufunc.h"
#include "pol/uoscrobj.h"
#include "pol/uworld.h"


namespace Pol::Items
{
const u32 Item::SELLPRICE_DEFAULT = UINT_MAX;
const u32 Item::BUYPRICE_DEFAULT = UINT_MAX;

/**
 * This is a pretty good clone. Somewhat inefficient, but does
 * work for derived classes that do not have data.
 * (since it calls Item::create, virtual tables are copied)
 */
Item* Item::clone() const
{
  Item* item = Item::create( objtype_ );
  item->color = color;
  item->graphic = graphic;
  item->setposition( pos() );
  item->facing = facing;
  item->setamount( amount_ );
  item->tile_layer = tile_layer;
  item->sellprice_( sellprice_() );
  item->buyprice_( buyprice_() );
  item->newbie( newbie() );
  item->insured( insured() );

  item->invisible( invisible() );  // dave 12-20
  item->cursed( cursed() );
  item->movable( movable() );  // dave 12-20
  item->hp_ = hp_;
  item->quality( quality() );

  item->on_use_script_ = on_use_script_;    // dave 12-20
  item->equip_script_ = equip_script_;      // dave 12-20
  item->unequip_script_ = unequip_script_;  // dave 12-20

  item->name_ = name_;
  item->increv();

  item->copyprops( *this );

  item->saveonexit( saveonexit() );

  item->fire_resist( fire_resist() );
  item->cold_resist( cold_resist() );
  item->energy_resist( energy_resist() );
  item->poison_resist( poison_resist() );
  item->physical_resist( physical_resist() );

  item->fire_damage( fire_damage() );
  item->cold_damage( cold_damage() );
  item->energy_damage( energy_damage() );
  item->poison_damage( poison_damage() );
  item->physical_damage( physical_damage() );
  item->lower_reagent_cost( lower_reagent_cost() );
  item->spell_damage_increase( spell_damage_increase() );
  item->faster_casting( faster_casting() );
  item->faster_cast_recovery( faster_cast_recovery() );
  item->defence_increase( defence_increase() );
  item->defence_increase_cap( defence_increase_cap() );
  item->lower_mana_cost( lower_mana_cost() );
  item->hit_chance( hit_chance() );
  item->fire_resist_cap( fire_resist_cap() );
  item->cold_resist_cap( cold_resist_cap() );
  item->energy_resist_cap( energy_resist_cap() );
  item->poison_resist_cap( poison_resist_cap() );
  item->physical_resist_cap( physical_resist_cap() );
  item->luck( luck() );
  item->swing_speed_increase( swing_speed_increase() );
  item->weight_multiplier_mod( weight_multiplier_mod() );
  item->min_attack_range_increase( min_attack_range_increase() );
  item->max_attack_range_increase( max_attack_range_increase() );
  item->damage_increase( damage_increase() );


  item->maxhp_mod( maxhp_mod() );
  item->name_suffix( name_suffix() );

  item->no_drop( no_drop() );
  // copy the raw flag
  item->flags_.change( Core::OBJ_FLAGS::ATTACKABLE, flags_.get( Core::OBJ_FLAGS::ATTACKABLE ) );
  return item;
}

std::string Item::name() const
{
  if ( !name_.get().empty() )
  {
    return name_;
  }

  const ItemDesc& id = this->itemdesc();

  if ( id.desc.get().empty() )
    return Plib::tile_desc( graphic );
  return id.desc;
}

const ItemDesc& Item::itemdesc() const
{
  if ( _itemdesc == nullptr )
    _itemdesc = &find_itemdesc( objtype_ );
  return *_itemdesc;
}

/**
 * there are four forms of 'name' in objinfo:
 * - name                   (normal)
 * - name%s                 (percent followed by plural-part, then null-term)
 * - name%s%                (percent followed by plural-part, then percent, then more)
 * - wheat shea%ves/f%      ( '%', plural part, '/', single part, '%', rest )
 *
 * Some examples:
 * - pil%es/e% of hides
 * - banana%s%
 * - feather%s
 *
 * Known bugs:
 * - 1 gold coin displays as "gold coin".  There must be a bit somewhere
 *   that I just don't understand yet.
 */
std::string Item::description() const
{
  std::string suffix = name_suffix();
  if ( specific_name() )
  {
    return Core::format_description( 0, name(), amount_, suffix );  // dave monkeyed with this 2/4/3
  }

  const ItemDesc& id = this->itemdesc();
  if ( id.desc.get().empty() )
  {
    return Core::format_description( Plib::tile_flags( graphic ), Plib::tile_desc( graphic ),
                                     amount_, suffix );
  }

  return Core::format_description( Plib::tile_flags( graphic ), id.desc, amount_, suffix );
}

std::string Item::get_use_script_name() const
{
  return on_use_script_;
}

std::string Item::merchant_description() const
{
  std::string suffix = name_suffix();
  if ( specific_name() )
  {
    return Core::format_description( 0, name(), 1, suffix );
  }

  const ItemDesc& id = this->itemdesc();
  if ( id.desc.get().empty() )
  {
    return Core::format_description( 0, Plib::tile_desc( graphic ), 1, suffix );
  }

  return Core::format_description( 0, id.desc, 1, suffix );
}

u32 Item::sellprice() const
{
  u32 price = sellprice_();
  if ( price == SELLPRICE_DEFAULT )
    return itemdesc().vendor_sells_for;
  return price;
}
void Item::sellprice( u32 value )
{
  sellprice_( value );
}

// Dave add buyprice() 11/28. Dont know wtf getbuyprice() is trying to do.
//  Dave, getbuyprice() was trying to return false if the vendor wasn't interested in buying.
//        it would return true if the vendor was interested in buying.
//   -Eric
u32 Item::buyprice() const
{
  u32 price = buyprice_();
  if ( price == BUYPRICE_DEFAULT )
    return itemdesc().vendor_buys_for;
  return price;
}

void Item::buyprice( u32 value )
{
  buyprice_( value );
}

bool Item::getbuyprice( u32& bp ) const
{
  bp = buyprice();
  if ( bp > 0 )
    return true;
  return false;
}

Core::UObject* Item::owner()
{
  if ( Core::UContainer* cont = container(); cont != nullptr )
    return cont->self_as_owner();
  return nullptr;
}

const Core::UObject* Item::owner() const
{
  if ( const Core::UContainer* cont = container(); cont != nullptr )
    return cont->self_as_owner();
  return nullptr;
}

Core::UObject* Item::toplevel_owner()
{
  Item* item = this;
  for ( Core::UContainer* cont = item->container(); cont != nullptr; cont = item->container() )
    item = cont;

  // A character's worn items hang in a container that is part of the character rather than an
  // object of its own, so the walk ends one step short of what holds them. self_as_owner() is what
  // takes that last step; for every other container it is the container itself.
  return item->self_as_owner();
}

const Core::UObject* Item::toplevel_owner() const
{
  const Item* item = this;
  for ( const Core::UContainer* cont = item->container(); cont != nullptr;
        cont = item->container() )
    item = cont;

  return item->self_as_owner();
}

bool Item::has_world_position() const
{
  // Everywhere else an item can be, its coordinates are somebody else's business: a cell in a
  // gump, a layer on a character, a cursor, a storage area, or nowhere at all.
  return location().holds<Items::InWorld>();
}

Core::Pos3d Item::local_position() const
{
  // A gump has columns and rows but no depth, hence the zero z -- which is also what the container
  // used to write into the position field.
  const Items::Location loc = location();
  if ( loc.holds<Items::InContainer>() || loc.holds<Items::OnCorpse>() )
    return Core::Pos3d( loc.grid(), 0 );
  // Worn or held, the item is wherever the one wearing or holding it is standing, and it moves when
  // they do. The two are spelled separately because the walk up to an owner treats them
  // differently: it ends at the character for something worn, and deliberately stops short of the
  // holder for something on a cursor.
  if ( const auto* equipped = loc.get_if<Items::Equipped>() )
    return equipped->chr->pos3d();
  if ( const auto* on_cursor = loc.get_if<Items::OnCursor>() )
    return on_cursor->holder->pos3d();
  return pos3d();
}

Realms::Realm* Item::toplevel_realm() const
{
  // The cursor is the one home the walk deliberately stops short of -- toplevel_owner() must not
  // terminate at the holder, or an item somebody is carrying becomes reachable through every lookup
  // that goes looking for an owner. It is still in that holder's world, though, so it is named here
  // rather than by widening the walk.
  const Items::Location loc = location();
  if ( const auto* on_cursor = loc.get_if<Items::OnCursor>() )
    return on_cursor->holder->toplevel_realm();
  return base::toplevel_realm();
}

std::string_view Item::classname() const
{
  return "Item";
}

bool Item::default_movable() const
{
  if ( itemdesc().movable == ItemDesc::DEFAULT )
    return ( ( Plib::tile_flags( graphic ) & Plib::FLAG::MOVABLE ) != 0 );
  return itemdesc().movable ? true : false;
}

bool Item::default_invisible() const
{
  return itemdesc().invisible;
}

bool Item::default_cursed() const
{
  return itemdesc().cursed;
}

bool Item::default_newbie() const
{
  return itemdesc().newbie;
}

bool Item::default_insured() const
{
  return itemdesc().insured;
}

/// Returns current insurance value and resets it to false
bool Item::use_insurance()
{
  if ( insured() )
  {
    set_dirty();
    insured( false );
    increv();
    return true;
  }
  return false;
}

bool Item::no_drop() const
{
  return flags_.get( Core::OBJ_FLAGS::NO_DROP );
}

void Item::no_drop( bool newvalue )
{
  flags_.change( Core::OBJ_FLAGS::NO_DROP, newvalue );
}

bool Item::default_no_drop() const
{
  return itemdesc().no_drop;
}

unsigned short Item::maxhp() const
{
  int maxhp = itemdesc().maxhp + maxhp_mod();

  if ( maxhp < 1 )
    return 1;
  if ( maxhp <= USHRT_MAX )
    return static_cast<u16>( maxhp );
  return USHRT_MAX;
}

void Item::printProperties( Clib::StreamWriter& sw ) const
{
  using namespace fmt::literals;
  using namespace fmt;

  base::printProperties( sw );

  short maxhp_mod_ = maxhp_mod();
  std::string suffix = name_suffix();

  if ( amount_ != 1 )
    sw.add<"Amount">( amount_ );

  // Where the item is, not something it carries: only a worn item and the equipment a corpse
  // renders have a layer, and the loader reads this back as one of the two.
  if ( u8 worn_on = location().layer(); worn_on != 0 )
    sw.add<"Layer">( (int)worn_on );

  // Same category as Layer: which cell of a container's grid the item occupies. Zero for every
  // shard not using slots -- relocate refuses to record one there -- so nothing new is written
  // into their world files.
  if ( u8 slot = location().slot(); slot != 0 )
    sw.add<"SlotIndex">( (int)slot );

  if ( movable() != default_movable() )
    sw.add<"Movable">( movable() );

  if ( invisible() != default_invisible() )
    sw.add<"Invisible">( invisible() );

  if ( cursed() != default_cursed() )
    sw.add<"Cursed">( cursed() );

  if ( const Core::UContainer* cont = container(); cont != nullptr )
    sw.add_hex<"Container">( cont->serial );

  if ( !on_use_script_.get().empty() )
    sw.add<"OnUseScript">( on_use_script_.get() );

  if ( equip_script_ != itemdesc().equip_script )
    sw.add<"EquipScript">( equip_script_.get() );

  if ( unequip_script_ != itemdesc().unequip_script )
    sw.add<"UnequipScript">( unequip_script_.get() );

  if ( !snoop_script_.get().empty() )
    sw.add<"SnoopScript">( snoop_script_.get() );

  if ( decayat_gameclock_ != 0 )
    sw.add<"DecayAt">( decayat_gameclock_ );

  if ( has_sellprice_() )
    sw.add<"SellPrice">( sellprice_() );
  if ( has_buyprice_() )
    sw.add<"BuyPrice">( buyprice_() );

  if ( newbie() != default_newbie() )
    sw.add<"Newbie">( newbie() );

  if ( insured() != default_insured() )
    sw.add<"Insured">( insured() );
  // new prop stuff
  if ( has_fire_resist() )
    sw.add<"FireResist">( fire_resist().value );
  if ( has_cold_resist() )
    sw.add<"ColdResist">( cold_resist().value );
  if ( has_energy_resist() )
    sw.add<"EnergyResist">( energy_resist().value );
  if ( has_poison_resist() )
    sw.add<"PoisonResist">( poison_resist().value );
  if ( has_physical_resist() )
    sw.add<"PhysicalResist">( physical_resist().value );

  if ( has_fire_damage() )
    sw.add<"FireDamage">( fire_damage().value );
  if ( has_cold_damage() )
    sw.add<"ColdDamage">( cold_damage().value );
  if ( has_energy_damage() )
    sw.add<"EnergyDamage">( energy_damage().value );
  if ( has_poison_damage() )
    sw.add<"PoisonDamage">( poison_damage().value );
  if ( has_physical_damage() )
    sw.add<"PhysicalDamage">( physical_damage().value );
  if ( has_lower_reagent_cost() )
    sw.add<"LowerReagentCost">( lower_reagent_cost().value );
  if ( has_spell_damage_increase() )
    sw.add<"SpellDamageIncrease">( spell_damage_increase().value );
  if ( has_faster_casting() )
    sw.add<"FasterCasting">( faster_casting().value );
  if ( has_faster_cast_recovery() )
    sw.add<"FasterCastRecovery">( faster_cast_recovery().value );
  if ( has_defence_increase() )
    sw.add<"DefenceIncrease">( defence_increase().value );
  if ( has_defence_increase_cap() )
    sw.add<"DefenceIncreaseCap">( defence_increase_cap().value );
  if ( has_lower_mana_cost() )
    sw.add<"LowerManaCost">( lower_mana_cost().value );
  if ( has_hit_chance() )
    sw.add<"HitChance">( hit_chance().value );
  if ( has_fire_resist_cap() )
    sw.add<"FireResistCap">( fire_resist_cap().value );
  if ( has_cold_resist_cap() )
    sw.add<"ColdResistCap">( cold_resist_cap().value );
  if ( has_energy_resist_cap() )
    sw.add<"EnergyResistCap">( energy_resist_cap().value );
  if ( has_physical_resist_cap() )
    sw.add<"PhysicalResistCap">( physical_resist_cap().value );
  if ( has_poison_resist_cap() )
    sw.add<"PoisonResistCap">( poison_resist_cap().value );
  if ( has_luck() )
    sw.add<"Luck">( luck().value );
  if ( has_swing_speed_increase() )
    sw.add<"SwingSpeedIncrease">( swing_speed_increase().value );
  if ( has_min_attack_range_increase() )
    sw.add<"MinAttackRangeIncrease">( min_attack_range_increase().value );
  if ( has_max_attack_range_increase() )
    sw.add<"MaxAttackRangeIncrease">( max_attack_range_increase().value );
  if ( has_damage_increase() )
    sw.add<"DamageIncrease">( damage_increase().value );
  // end new prop stuf
  if ( maxhp_mod_ )
    sw.add<"MaxHp_mod">( maxhp_mod_ );
  if ( hp_ != itemdesc().maxhp )
    sw.add<"Hp">( hp_ );
  double quali = quality();
  if ( quali != getItemdescQuality() )
    sw.add<"Quality">( quali );
  if ( !suffix.empty() )
    sw.add<"NameSuffix">( suffix );
  if ( no_drop() != default_no_drop() )
    sw.add<"NoDrop">( no_drop() );
  if ( has_weight_multiplier_mod() )
    sw.add<"WeightMultiplierMod">( weight_multiplier_mod() );
}

void Item::printDebugProperties( Clib::StreamWriter& sw ) const
{
  base::printDebugProperties( sw );
}

void Item::readProperties( Clib::ConfigElem& elem )
{
  base::readProperties( elem );

  // Changed from Valid Color Mask to cfg mask in ssopt.
  color &= Core::settingsManager.ssopt.item_color_mask;

  amount_ = elem.remove_ushort( "AMOUNT", 1 );
  movable( elem.remove_bool( "MOVABLE", default_movable() ) );
  invisible( elem.remove_bool( "INVISIBLE", default_invisible() ) );

  // NOTE, container and layer are handled specially - they say where the item goes rather than
  // what it is, so the loader reads them itself and hands them to whatever places the item.

  on_use_script_ = elem.remove_string( "ONUSESCRIPT", "" );
  equip_script_ = elem.remove_string( "EQUIPSCRIPT", equip_script_.get().c_str() );
  unequip_script_ = elem.remove_string( "UNEQUIPSCRIPT", unequip_script_.get().c_str() );
  snoop_script_ = elem.remove_string( "SNOOPSCRIPT", snoop_script_.get().c_str() );

  decayat_gameclock_ = elem.remove_ulong( "DECAYAT", 0 );
  sellprice_( elem.remove_ulong( "SELLPRICE", SELLPRICE_DEFAULT ) );
  buyprice_( elem.remove_ulong( "BUYPRICE", BUYPRICE_DEFAULT ) );

  // buyprice used to be read in with remove_int (which was wrong).
  // the UINT_MAX values used to be written out (which was wrong).
  // when UINT_MAX is read in by atoi, it returned 2147483647 (0x7FFFFFFF)
  // correct for this.
  if ( buyprice_() == 2147483647 )
    buyprice_( BUYPRICE_DEFAULT );
  newbie( elem.remove_bool( "NEWBIE", default_newbie() ) );
  insured( elem.remove_bool( "INSURED", default_insured() ) );
  cursed( elem.remove_bool( "CURSED", default_cursed() ) );
  hp_ = elem.remove_ushort( "HP", itemdesc().maxhp );
  quality( elem.remove_double( "QUALITY", itemdesc().quality ) );

  maxhp_mod( static_cast<s16>( elem.remove_int( "MAXHP_MOD", 0 ) ) );
  name_suffix( elem.remove_string( "NAMESUFFIX", "" ) );
  no_drop( elem.remove_bool( "NODROP", default_no_drop() ) );

  s16 value = static_cast<s16>( elem.remove_int( "FIRERESIST", 0 ) );
  if ( value != 0 )
    fire_resist( fire_resist().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "COLDRESIST", 0 ) );
  if ( value != 0 )
    cold_resist( cold_resist().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "ENERGYRESIST", 0 ) );
  if ( value != 0 )
    energy_resist( energy_resist().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "POISONRESIST", 0 ) );
  if ( value != 0 )
    poison_resist( poison_resist().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "PHYSICALRESIST", 0 ) );
  if ( value != 0 )
    physical_resist( physical_resist().setAsValue( value ) );

  value = static_cast<s16>( elem.remove_int( "FIREDAMAGE", 0 ) );
  if ( value != 0 )
    fire_damage( fire_damage().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "COLDDAMAGE", 0 ) );
  if ( value != 0 )
    cold_damage( cold_damage().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "ENERGYDAMAGE", 0 ) );
  if ( value != 0 )
    energy_damage( energy_damage().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "POISONDAMAGE", 0 ) );
  if ( value != 0 )
    poison_damage( poison_damage().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "PHYSICALDAMAGE", 0 ) );
  if ( value != 0 )
    physical_damage( physical_damage().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "DEFENCEINCREASE", 0 ) );
  if ( value != 0 )
    defence_increase( defence_increase().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "DEFENCEINCREASECAP", 0 ) );
  if ( value != 0 )
    defence_increase_cap( defence_increase_cap().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "LOWERMANACOST", 0 ) );
  if ( value != 0 )
    lower_mana_cost( lower_mana_cost().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "HITCHANCE", 0 ) );
  if ( value != 0 )
    hit_chance( hit_chance().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "FIRERESISTCAP", 0 ) );
  if ( value != 0 )
    fire_resist_cap( fire_resist_cap().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "COLDRESISTCAP", 0 ) );
  if ( value != 0 )
    cold_resist_cap( cold_resist_cap().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "ENERGYRESISTCAP", 0 ) );
  if ( value != 0 )
    energy_resist_cap( energy_resist_cap().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "POISONRESISTCAP", 0 ) );
  if ( value != 0 )
    poison_resist_cap( poison_resist_cap().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "PHYSICALRESISTCAP", 0 ) );
  if ( value != 0 )
    physical_resist_cap( physical_resist_cap().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "LOWERREAGENTCOST", 0 ) );
  if ( value != 0 )
    lower_reagent_cost( lower_reagent_cost().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "SPELLDAMAGEINCREASE", 0 ) );
  if ( value != 0 )
    spell_damage_increase( spell_damage_increase().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "FASTERCASTING", 0 ) );
  if ( value != 0 )
    faster_casting( faster_casting().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "FASTERCASTRECOVERY", 0 ) );
  if ( value != 0 )
    faster_cast_recovery( faster_cast_recovery().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "LUCK", 0 ) );
  if ( value != 0 )
    luck( luck().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "SWINGSPEEDINCREASE", 0 ) );
  if ( value != 0 )
    swing_speed_increase( swing_speed_increase().setAsValue( value ) );

  weight_multiplier_mod( elem.remove_double( "WEIGHTMULTIPLIERMOD", 1.0 ) );

  value = static_cast<s16>( elem.remove_int( "MINATTACKRANGEINCREASE", 0 ) );
  if ( value != 0 )
    min_attack_range_increase( min_attack_range_increase().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "MAXATTACKRANGEINCREASE", 0 ) );
  if ( value != 0 )
    max_attack_range_increase( max_attack_range_increase().setAsValue( value ) );
  value = static_cast<s16>( elem.remove_int( "DAMAGEINCREASE", 0 ) );
  if ( value != 0 )
    damage_increase( damage_increase().setAsValue( value ) );
}

void Item::builtin_on_use( Network::Client* client )
{
  Core::send_sysmessage( client, "I can't think of a way to use that." );
}

void Item::snoop( Network::Client* client, Mobile::Character* owner )
{
  const ItemDesc& itemdesc = this->itemdesc();

  if ( client->chr->skill_ex_active() || client->chr->casting_spell() )
  {
    Core::send_sysmessage( client, "I am already doing something else." );
    return;
  }

  ref_ptr<Bscript::EScriptProgram> prog;

  if ( !snoop_script_.get().empty() )
  {
    Core::ScriptDef sd( snoop_script_, nullptr, "" );
    prog = find_script2( sd,
                         true,  // complain if not found
                         Plib::systemstate.config.cache_interactive_scripts );
  }
  else if ( !itemdesc.snoop_script.empty() )
  {
    prog = find_script2( itemdesc.snoop_script, true,
                         Plib::systemstate.config.cache_interactive_scripts );
  }

  if ( prog.get() != nullptr )
  {
    if ( client->chr->start_snoop_script( prog.get(), this, owner ) )
      return;
    // else log the fact?
  }
}

void Item::double_click( Network::Client* client )
{
  const ItemDesc& itemdesc = this->itemdesc();

  if ( itemdesc.requires_attention &&
       ( client->chr->skill_ex_active() || client->chr->casting_spell() ) )
  {
    Core::send_sysmessage( client, "I am already doing something else." );
    return;
  }

  if ( itemdesc.requires_attention && client->chr->hidden() )
    client->chr->unhide();

  ref_ptr<Bscript::EScriptProgram> prog;

  if ( !on_use_script_.get().empty() )
  {
    Core::ScriptDef sd( on_use_script_, nullptr, "" );
    prog = find_script2( sd,
                         true,  // complain if not found
                         Plib::systemstate.config.cache_interactive_scripts );
  }
  else if ( !itemdesc.on_use_script.empty() )
  {
    prog = find_script2( itemdesc.on_use_script, true,
                         Plib::systemstate.config.cache_interactive_scripts );
  }

  if ( prog.get() != nullptr )
  {
    if ( client->chr->start_itemuse_script( prog.get(), this, itemdesc.requires_attention ) )
      return;
    // else log the fact?
  }
  else
  {
    builtin_on_use( client );
  }
}


unsigned short Item::get_senditem_amount() const
{
  return amount_;
}

bool Item::stackable() const
{
  if ( flags_.get( Core::OBJ_FLAGS::ATTACKABLE ) )
    return false;
  return ( Plib::tile_flags( graphic ) & Plib::FLAG::STACKABLE ) ? true : false;
}

void Item::setamount( u16 amount )
{
  set_dirty();
  int oldweight = weight();

  if ( amount > amount_ )  // adding stuff
    remove_resources( objtype_, amount - amount_ );
  else
    return_resources( objtype_, amount_ - amount );

  amount_ = amount;
  int newweight = weight();
  if ( Core::UContainer* outer = container(); outer != nullptr )
    outer->add_bulk( 0, newweight - oldweight );

  increv();
  send_object_cache_to_inrange( this );
}

void Item::subamount( u16 amount_subtract )
{
  setamount( amount_ - amount_subtract );
  increv();
}

void Item::add_to_self( Item*& item )
{
#ifdef PERGON
  ct_merge_stacks_pergon(
      item );  // Pergon: Re-Calculate Property CreateTime after Merging of two Stacks
#endif

  setamount( amount_ + item->amount_ );

  if ( !item->newbie() )
    newbie( false );

  if ( !item->insured() )
    insured( false );

  if ( !item->cursed() )
    cursed( false );

  item->destroy();
  item = nullptr;
}

void Item::increv_send_object_recursive()
{
  auto item = this;
  do
  {
    item->increv();
    send_object_cache_to_inrange( item );
    item = item->container();
  } while ( item != nullptr );
}

#ifdef PERGON
// Pergon: Re-Calculate Property CreateTime after Merging of two Stacks
void Item::ct_merge_stacks_pergon( Item*& item_sub )
{
  int time_self, time_sub, time;
  std::string value_self, value_sub;

  // get "ct" of first stack - if error, init
  if ( getprop( "ct", value_self ) )
  {
    Bscript::BObject imp( Bscript::BObjectImp::unpack( value_self.c_str() ) );
    if ( imp.impptr() != nullptr && imp->isa( Bscript::BObjectImp::OTLong ) )
      time_self = imp.impptr<Bscript::BLong>()->value();
    else
      time_self = Core::read_gameclock();
  }
  else
    time_self = Core::read_gameclock();

  // get "ct" of second stack - if error, init
  if ( item_sub->getprop( "ct", value_sub ) )
  {
    Bscript::BObject imp( Bscript::BObjectImp::unpack( value_sub.c_str() ) );
    if ( imp.impptr() != nullptr && imp->isa( Bscript::BObjectImp::OTLong ) )
      time_sub = imp.impptr<Bscript::BLong>()->value();
    else
      time_sub = Core::read_gameclock();
  }
  else
    time_sub = Core::read_gameclock();

  // calculate new time
  if ( time_self < time_sub )
  {
    double factor = ( item_sub->amount_ * 1.0 ) / ( amount_ + item_sub->amount_ );
    time = int( ( time_sub - time_self ) * factor + time_self );
  }
  else if ( time_self > time_sub )
  {
    double factor = ( amount_ * 1.0 ) / ( amount_ + item_sub->amount_ );
    time = int( ( time_self - time_sub ) * factor + time_sub );
  }
  else
    time = time_self;

  setprop( "ct", "i" + Clib::tostring( time ) );
  increv();
}

// Pergon: Re-Calculate Property CreateTime after Adding Items to a Stack
void Item::ct_merge_stacks_pergon( u16 amount_sub )
{
  int time_self, time_sub, time;
  std::string value_self;

  // get "ct" of first stack - if error, init
  if ( getprop( "ct", value_self ) )
  {
    Bscript::BObject imp( Bscript::BObjectImp::unpack( value_self.c_str() ) );
    if ( imp.impptr() != nullptr && imp->isa( Bscript::BObjectImp::OTLong ) )
      time_self = imp.impptr<Bscript::BLong>()->value();
    else
      time_self = Core::read_gameclock();
  }
  else
    time_self = Core::read_gameclock();

  // set "ct" of second new stack
  time_sub = Core::read_gameclock();

  // calculate new time
  if ( time_self != time_sub )
  {
    double factor = ( amount_sub * 1.0 ) / ( amount_ + amount_sub );
    time = int( ( time_sub - time_self ) * factor + time_self );
  }
  else
    time = time_self;

  setprop( "ct", "i" + Clib::tostring( time ) );
  increv();
}
#endif

bool Item::can_add_to_self( unsigned short amount, bool force_stacking ) const
{
  if ( !force_stacking && !stackable() )
    return false;

  unsigned int amount1 = (unsigned int)amount_;
  unsigned int amount2 = (unsigned int)amount;

  if ( ( amount1 + amount2 ) > this->itemdesc().stack_limit )
    return false;

  if ( const Core::UContainer* outer = container(); outer != nullptr )
  {
    int more_weight = weight_of( amount_ + amount ) - weight_of( amount_ );
    if ( more_weight > USHRT_MAX /*std::numeric_limits<unsigned short>::max()*/ )
      return false;
    return outer->can_add( static_cast<unsigned short>( more_weight ) );
  }

  return true;
}

bool Item::can_add_to_self( const Item& item, bool force_stacking )
    const  // dave 1/26/03 totally changed this function to handle the cprop comparisons.
{
  bool res =
      ( ( item.objtype_ == objtype_ ) && ( item.newbie() == newbie() ) &&
        ( item.insured() == insured() ) && ( item.cursed() == cursed() ) &&
        ( item.graphic == graphic ) && ( item.color == color ) && ( item.quality() == quality() ) &&
        ( item.weight_multiplier_mod() == weight_multiplier_mod() ) && ( !inuse() ) &&
        ( can_add_to_self( item.amount_, force_stacking ) ) );
  if ( res == true )
  {
    // NOTE! this logic is copied in Item::has_only_default_cprops(), so make any necessary changes
    // there too
    Core::PropertyList myprops( getprops() );  // make a copy :(
    myprops -= itemdesc().ignore_cprops;
    myprops -= Core::gamestate.Global_Ignore_CProps;

    Core::PropertyList yourprops( item.getprops() );  // make a copy :(
    yourprops -= item.itemdesc().ignore_cprops;
    yourprops -= Core::gamestate.Global_Ignore_CProps;

    res = ( myprops == yourprops );
  }
  return res;
}

/**
 * @author dave 5/11/3
 */
bool Item::has_only_default_cprops( const ItemDesc* compare ) const
{
  if ( compare == nullptr )
    compare = &( itemdesc() );
  // logic same as Item::can_add_to_self()
  Core::PropertyList myprops( getprops() );  // make a copy :(
  myprops -= itemdesc().ignore_cprops;
  myprops -= Core::gamestate.Global_Ignore_CProps;

  Core::PropertyList yourprops( compare->props );  // make a copy :(
  yourprops -= compare->ignore_cprops;
  yourprops -= Core::gamestate.Global_Ignore_CProps;

  return ( myprops == yourprops );
}

bool Item::amount_to_remove_is_partial( u16 this_item_new_amount ) const
{
  return ( ( this_item_new_amount < amount_ ) &&  // less than what we have
           ( amount_ > 1 ) &&                     // we are a stack
           ( this_item_new_amount > 0 ) );        // if new size 0, assume whole stack
}

/**
 * Slice_stacked_item
 *
 * Used when a portion of a stack is dragged.
 * Given ITEM1, with, for example, amount 75.
 * If 25 units are dragged off, this function will get called
 * with 25.  What happens then:
 * - ITEM2 is created, with Amount 50. It it placed where ITEM1 used to be.
 * - ITEM1's Amount is set to 25.
 *
 * In short, we go from:
 * ITEM1 (Amount:75)
 * TO
 * ITEM1 (Amount:25) -under cursor, ITEM2(Amount:50) where ITEM1 was.
 */
Item* Item::slice_stacked_item( u16 this_item_new_amount )
{
  Item* new_item = clone();
  if ( new_item != nullptr )
  {
    new_item->setamount( new_item->amount_ - this_item_new_amount );
    setamount( this_item_new_amount );
  }
  return new_item;
}

Item* Item::remove_part_of_stack( u16 amount_to_remove )
{
  Item* new_item = clone();
  if ( new_item != nullptr )
  {
    new_item->setamount( amount_to_remove );
    subamount( amount_to_remove );
  }
  return new_item;
}


void Item::set_use_script( const std::string& scriptname )
{
  set_dirty();
  on_use_script_ = scriptname;
}

bool Item::setgraphic( u16 newgraphic )
{
  /// Can't set the graphic of an equipped item, unless the new graphic has the same layer
  if ( u8 worn_on = location().layer(); worn_on && worn_on != Plib::tilelayer( newgraphic ) )
  {
    return false;
  }

  if ( graphic <= Plib::systemstate.config.max_tile_id &&
       newgraphic <= Plib::systemstate.config.max_tile_id )
  {
    set_dirty();
    graphic = newgraphic;
    height = Plib::tileheight( graphic );
    tile_layer = Plib::tilelayer( graphic );

    /// Update facing on graphic change
    const ItemDesc& id = this->itemdesc();

    if ( id.facing == 127 )
      facing = tile_layer;
    else
      facing = id.facing;

    increv();
    update_item_to_inrange( this );
    return true;
  }

  return false;
}

bool Item::setcolor( u16 newcolor )
{
  /// return false if the color is invalid (high nibble set)
  bool res = true;
  u16 theMask = (u16)Core::settingsManager.ssopt.item_color_mask;
  if ( ( newcolor & ( ~theMask ) ) != 0 )
    res = false;

  set_dirty();
  newcolor &= ( theMask );

  if ( color != newcolor )
  {
    color = newcolor;
    on_color_changed();
  }

  return res;
}

void Item::on_color_changed()
{
  update_item_to_inrange( this );
}

void Item::on_movable_changed()
{
  update_item_to_inrange( this );
}

void Item::on_invisible_changed()
{
  update_item_to_inrange( this );
}

void Item::setfacing( u8 newfacing )
{
  /// allow 0-127 (all but MSB)
  if ( newfacing > 127 )
    newfacing = 0;

  if ( facing != newfacing )
  {
    facing = newfacing;
    on_facing_changed();
  }
}

void Item::on_facing_changed()
{
  update_item_to_inrange( this );
}

void Item::spill_contents() {}

unsigned int Item::weight_of( unsigned short amount ) const
{
  const ItemDesc& id = this->itemdesc();
  unsigned int amt = amount;
  amt *= id.weightmult;
  if ( id.weightdiv != 1 && id.weightdiv != 0 )
  {
    amt = ( amt + id.weightdiv - 1 ) / id.weightdiv;
  }
  return static_cast<unsigned int>( amt * weight_multiplier_mod() );
}

unsigned int Item::weight() const
{
  return weight_of( amount_ );
}
unsigned int Item::item_count() const
{
  return 1;
}

/////////////////////////////////////////////////////////////////////////////
// Decay-related functions
/////////////////////////////////////////////////////////////////////////////


void Item::set_decay_after( unsigned int seconds )
{
  set_dirty();
  // Why alter it, if it should not have it to begin with??
  if ( decayat_gameclock_ != 0 )
  {
    decayat_gameclock_ = Core::read_gameclock() + seconds;
  }
}

bool Item::can_decay() const
{
  return !inuse() && ( movable() || ( objtype_ == UOBJ_CORPSE ) ) && decayat_gameclock_;
}

bool Item::should_decay( unsigned int gameclock ) const
{
  return can_decay() && ( gameclock > decayat_gameclock_ );
}

void Item::restart_decay_timer()
{
  // Why restart it, if it shouldn't have it to begin with??
  if ( decayat_gameclock_ != 0 )
  {
    unsigned int dtime = itemdesc().decay_time * 60;
    if ( should_decay( Core::read_gameclock() + dtime ) )
    {
      set_decay_after( dtime );
    }
  }
}

void Item::disable_decay()
{
  set_dirty();
  decayat_gameclock_ = 0;
}

/////////////////////////////////////////////////////////////////////////////
// Equip-Script related functions
/////////////////////////////////////////////////////////////////////////////
bool Item::has_equip_script() const
{
  return !equip_script_.get().empty();
}

Bscript::BObjectImp* Item::run_equip_script( Mobile::Character* who, bool startup )
{
  return run_equip_script( who, who, startup );
}

Bscript::BObjectImp* Item::run_equip_script( Mobile::Character* equip_on,
                                             Mobile::Character* equip_by, bool startup )
{
  Core::ScriptDef sd;

  try
  {
    sd.config( equip_script_, itemdesc().pkg, "scripts/control/" );
  }
  catch ( std::exception& ex )
  {
    return new Bscript::BError( std::string( "Script descriptor error" ) + ex.what() );
  }

  try
  {
    auto* by_chr_imp = equip_by == nullptr ? new Module::EOfflineCharacterRefObjImp( equip_on )
                                           : new Module::EOfflineCharacterRefObjImp( equip_by );
    return Core::run_script_to_completion( sd, new Module::EOfflineCharacterRefObjImp( equip_on ),
                                           new Module::EItemRefObjImp( this ),
                                           new Bscript::BLong( startup ? 1 : 0 ), by_chr_imp );
  }
  catch ( std::exception& ex )
  {
    return new Bscript::BError( std::string( "Script execution error" ) + ex.what() );
  }
}

Bscript::BObjectImp* Item::run_unequip_script( Mobile::Character* unequip_on,
                                               Mobile::Character* unequip_by )
{
  Core::ScriptDef sd;

  try
  {
    sd.config( unequip_script_, itemdesc().pkg, "scripts/control/" );
  }
  catch ( std::exception& ex )
  {
    return new Bscript::BError( std::string( "Script descriptor error: " ) + ex.what() );
  }

  try
  {
    auto* by_chr_imp = unequip_by == nullptr ? new Module::EOfflineCharacterRefObjImp( unequip_on )
                                             : new Module::EOfflineCharacterRefObjImp( unequip_by );

    return Core::run_script_to_completion( sd, new Module::EOfflineCharacterRefObjImp( unequip_on ),
                                           new Module::EItemRefObjImp( this ), by_chr_imp );
  }
  catch ( std::exception& ex )
  {
    return new Bscript::BError( std::string( "Script execution error:" ) + ex.what() );
  }
}


bool Item::check_equip_script( Mobile::Character* chr, bool startup )
{
  return check_equip_script( chr, chr, startup );
}

bool Item::check_equip_script( Mobile::Character* equip_on, Mobile::Character* equip_by,
                               bool startup )
{
  if ( has_equip_script() )
  {
    Bscript::BObject obj( run_equip_script( equip_on, equip_by, startup ) );
    return obj.isTrue();
  }

  return true;
}

bool Item::check_unequip_script( Mobile::Character* unequip_by )
{
  Mobile::Character* chr = wearer();
  if ( !unequip_script_.get().empty() && chr != nullptr )
  {
    passert_always( chr->is_equipped( this ) );

    Bscript::BObject obj( run_unequip_script( chr, unequip_by ) );
    return obj.isTrue();
  }

  return true;
}

namespace
{
/**
 * Where a test script -- equiptest.ecl, unequiptest.ecl -- is actually installed: the core copy
 * and each package that has one.
 *
 * Cached, because check_test_scripts() runs for every equipped item on every character and NPC
 * while a world loads. Leaving out the packages with no such file loses nothing: script_loaded()
 * can only say yes for a script that was read off disk.
 */
const std::vector<Core::ScriptDef>& test_script_locations( const std::string& script_ecl,
                                                           bool refresh = false )
{
  static std::map<std::string, std::vector<Core::ScriptDef>> locations_by_name;

  auto itr = locations_by_name.find( script_ecl );
  if ( itr != locations_by_name.end() && !refresh )
    return itr->second;

  std::vector<Core::ScriptDef> locations;
  Core::ScriptDef sd;
  sd.quickconfig( "scripts/misc/" + script_ecl );
  if ( sd.exists() )
    locations.push_back( sd );
  for ( const auto& pkg : Plib::systemstate.packages )
  {
    sd.quickconfig( pkg, script_ecl );
    if ( sd.exists() )
      locations.push_back( sd );
  }

  if ( itr != locations_by_name.end() )
  {
    itr->second = std::move( locations );
    return itr->second;
  }
  return locations_by_name.emplace( script_ecl, std::move( locations ) ).first->second;
}
}  // namespace

void preload_test_scripts( const std::string& script_ecl )
{
  // Re-taken here rather than trusted: this also runs after a script is unloaded, and one may
  // have been installed since the list was last built.
  for ( const Core::ScriptDef& sd : test_script_locations( script_ecl, true ) )
  {
    find_script2( sd, true, true );
  }
}
void preload_test_scripts()
{
  preload_test_scripts( "equiptest.ecl" );
  preload_test_scripts( "unequiptest.ecl" );
}

bool Item::check_test_scripts( Mobile::Character* on_chr, Mobile::Character* by_chr,
                               const std::string& script_ecl, bool startup )
{
  this->inuse( true );
  // Where the script lives is fixed, but whether it is loaded is not -- a shard can unload one
  // while it runs -- so that is still asked per location.
  for ( const Core::ScriptDef& sd : test_script_locations( script_ecl ) )
  {
    if ( !script_loaded( sd ) )
      continue;

    auto* by_chr_imp = by_chr == nullptr ? new Module::ECharacterRefObjImp( on_chr )
                                         : new Module::ECharacterRefObjImp( by_chr );
    bool res = Core::call_script( sd, new Module::ECharacterRefObjImp( on_chr ),
                                  new Module::EItemRefObjImp( this ), new Bscript::BLong( startup ),
                                  by_chr_imp );
    this->inuse( false );
    if ( !res )
      return false;
  }

  this->inuse( false );
  return true;
}

bool Item::check_equiptest_scripts( Mobile::Character* chr, bool startup )
{
  return check_equiptest_scripts( chr, chr, startup );
}

bool Item::check_equiptest_scripts( Mobile::Character* equip_on, Mobile::Character* equip_by,
                                    bool startup )
{
  return check_test_scripts( equip_on, equip_by, "equiptest.ecl", startup );
}

bool Item::check_unequiptest_scripts( Mobile::Character* unequip_on, Mobile::Character* unequip_by )
{
  return check_test_scripts( unequip_on, unequip_by, "unequiptest.ecl", false );
}

bool Item::check_unequiptest_scripts( Mobile::Character* unequip_by )
{
  if ( Mobile::Character* unequip_on = wearer(); unequip_on != nullptr )
  {
    passert_always( unequip_on->is_equipped( this ) );

    return check_unequiptest_scripts( unequip_on, unequip_by );
  }

  return true;
}

/**
 * Shortcut function to get a pointer to the owner character
 *
 * @author DAVE 11/17
 */
Mobile::Character* Item::GetCharacterOwner() const
{
  // The chain ends at a character exactly when this item is worn by one, or sits inside something
  // that is; anywhere else it ends at an item. The cast away from const is the one this has always
  // made -- asking who holds an item says nothing about whether that owner may be changed.
  const UObject* top = toplevel_owner();
  if ( !top->ismobile() )
    return nullptr;
  return static_cast<Mobile::Character*>( const_cast<UObject*>( top ) );
}

const char* Item::target_tag() const
{
  return "item";
}

double Item::getItemdescQuality() const
{
  return itemdesc().quality;
}

bool Item::start_control_script()
{
  return start_control_script( itemdesc() );
}

bool Item::start_control_script( const ItemDesc& id )
{
  if ( !id.control_script.empty() )
  {
    passert( process() == nullptr || process()->uoexec().error() );

    Module::UOExecutorModule* uoemod = Core::start_script( id.control_script, make_ref() );
    if ( uoemod )
    {
      uoemod->attached_item_.set( this );
      process( uoemod );
      return true;
    }

    POLLOGLN( "Unable to start control script {} for {}", id.control_script.name(),
              id.objtype_description() );
    return false;
  }
  return false;
}

bool Item::stop_control_script()
{
  if ( has_process() )
  {
    auto& ex = process()->uoexec();
    ex.seterror( true );
    // A Sleeping script would otherwise sit and wait until it wakes up to be killed.
    ex.revive();
    if ( ex.in_debugger_holdlist() )
      ex.revive_debugged();
    Module::UOExecutorModule* uoemod =
        static_cast<Module::UOExecutorModule*>( ex.findModule( "UO" ) );
    uoemod->attached_item_.clear();
    process( nullptr );
    return true;
  }
  return false;
}

Core::UOExecutor* Item::uoexec_control()
{
  if ( process() != nullptr )
    return &process()->uoexec();

  return nullptr;
}

bool Item::get_method_hook( const char* methodname, Bscript::Executor* ex,
                            Core::ExportScript** hook, unsigned int* PC ) const
{
  if ( Core::gamestate.system_hooks.get_method_hook(
           Core::gamestate.system_hooks.item_method_script.get(), methodname, ex, hook, PC ) )
    return true;
  return base::get_method_hook( methodname, ex, hook, PC );
}

bool Item::is_attackable() const
{
  return flags_.get( Core::OBJ_FLAGS::ATTACKABLE ) && !orphan() && container() == nullptr &&
         !has_gotten_by();
}

u16 Item::apply_damage( u16 damage, Mobile::Character* attacker, bool send_damage_pkt )
{
  if ( !is_attackable() )
    return 0;
  if ( hp_ > damage )
    hp_ -= damage;
  else
    hp_ = 0;
  set_dirty();
  increv();
  send_object_cache_to_inrange( this );
  if ( send_damage_pkt && attacker && attacker->client )
  {
    Network::SendDamagePkt pkt( serial_ext, damage );
    pkt.Send( attacker->client );
  }
  Core::UOExecutor* ex = uoexec_control();
  if ( ex && attacker && ex->listens_to( Core::EVID_DAMAGED ) )
    ex->signal_event( new Module::DamageEvent( attacker, damage ) );
  send_hit_status_inrange();
  // if no control script exists destroy the item once it has no hp
  if ( !ex && !hp_ )
  {
    if ( has_gotten_by() )
      gotten_by()->clear_gotten_item();
    // The shard's destroy script can refuse, and nothing here can do anything about it: the item
    // simply stays where it is with no hit points left, and the next hit asks again.
    (void)Core::try_destroy_item( this );
  }
  return damage;
}

void Item::send_hit_status( Network::Client* client ) const
{
  if ( !is_attackable() )
    return;
  Network::PktHelper::PacketOut<Network::PktOut_A1> msg;
  msg->Write<u32>( serial_ext );
  msg->WriteFlipped<u16>( 1000_u16 );
  msg->WriteFlipped<u16>( Clib::clamp_convert<u16>( hp_ * 1000 / maxhp() ) );
  msg.Send( client );
}

void Item::send_hit_status_inrange() const
{
  if ( !is_attackable() )
    return;
  Network::PktHelper::PacketOut<Network::PktOut_A1> msg;
  msg->Write<u32>( serial_ext );
  msg->WriteFlipped<u16>( 1000_u16 );
  msg->WriteFlipped<u16>( Clib::clamp_convert<u16>( hp_ * 1000 / maxhp() ) );

  Core::WorldIterator<Core::OnlinePlayerFilter>::InMaxVisualRange(
      this,
      [&]( Mobile::Character* zonechr )
      {
        if ( !zonechr->in_visual_range( this ) )
          return;
        if ( invisible() && !zonechr->can_seeinvisitems() )
          return;
        msg.Send( zonechr->client );
      } );
}

// Event notifications

bool Item::is_visible_to_me( const Mobile::Character* chr ) const
{
  if ( chr == nullptr )
    return false;
  if ( chr->toplevel_realm() != toplevel_realm() )
    return false;  // noone can see across different realms.
  if ( !chr->logged_in() )
    return false;

  // Unless the chr is offline or in a different realm,
  // items can see anyone (I don't want to bother with privs now...)
  return true;
}

void Item::inform_leftarea( Mobile::Character* wholeft )
{
  Core::UOExecutor* ex = uoexec_control();
  if ( ex == nullptr || !ex->listens_to( Core::EVID_LEFTAREA ) )
    return;

  if ( ( ex->area_mask & Core::EVMASK_ONLY_PC ) && wholeft->isa( Core::UOBJ_CLASS::CLASS_NPC ) )
    return;

  if ( ( ex->area_mask & Core::EVMASK_ONLY_NPC ) && !wholeft->isa( Core::UOBJ_CLASS::CLASS_NPC ) )
    return;

  if ( !wholeft->in_range( this, ex->area_size ) )
    return;

  if ( Core::settingsManager.ssopt.event_visibility_core_checks && !is_visible_to_me( wholeft ) )
    return;

  ex->signal_event( new Module::SourcedEvent( Core::EVID_LEFTAREA, wholeft ) );
}

void Item::inform_enteredarea( Mobile::Character* whoenters )
{
  Core::UOExecutor* ex = uoexec_control();
  if ( ex == nullptr || !ex->listens_to( Core::EVID_ENTEREDAREA ) )
    return;

  if ( ( ex->area_mask & Core::EVMASK_ONLY_PC ) && whoenters->isa( Core::UOBJ_CLASS::CLASS_NPC ) )
    return;

  if ( ( ex->area_mask & Core::EVMASK_ONLY_NPC ) && !whoenters->isa( Core::UOBJ_CLASS::CLASS_NPC ) )
    return;

  if ( !whoenters->in_range( this, ex->area_size ) )
    return;

  if ( Core::settingsManager.ssopt.event_visibility_core_checks && !is_visible_to_me( whoenters ) )
    return;

  ex->signal_event( new Module::SourcedEvent( Core::EVID_ENTEREDAREA, whoenters ) );
}
void Item::inform_moved( Mobile::Character* moved, const Multi::UBoat* boat )
{
  Core::UOExecutor* ex = uoexec_control();
  if ( ex == nullptr ||
       !ex->listens_to( Core::EVID_ENTEREDAREA | Core::EVID_LEFTAREA | Core::EVID_OPPONENT_MOVED ) )
    return;

  bool skip_area_events = false;
  if ( ( ex->area_mask & Core::EVMASK_ONLY_PC ) && moved->isa( Core::UOBJ_CLASS::CLASS_NPC ) )
    skip_area_events = true;
  else if ( ( ex->area_mask & Core::EVMASK_ONLY_NPC ) &&
            !moved->isa( Core::UOBJ_CLASS::CLASS_NPC ) )
    skip_area_events = true;
  // both rode along, so the distance is the same and lastpos does not match our position
  else if ( boat && boat->carries( this ) )
    skip_area_events = true;

  if ( Core::settingsManager.ssopt.event_visibility_core_checks && !is_visible_to_me( moved ) )
    return;

  if ( !skip_area_events )
  {
    const bool are_inrange = in_range( moved, ex->area_size );
    const bool were_inrange = in_range( moved->lastpos, ex->area_size );

    if ( are_inrange && !were_inrange && ex->listens_to( Core::EVID_ENTEREDAREA ) )
    {
      ex->signal_event( new Module::SourcedEvent( Core::EVID_ENTEREDAREA, moved ) );
      return;
    }
    if ( !are_inrange && were_inrange && ex->listens_to( Core::EVID_LEFTAREA ) )
    {
      ex->signal_event( new Module::SourcedEvent( Core::EVID_LEFTAREA, moved ) );
      return;
    }
  }

  if ( !is_attackable() || !has_opponent_of() || !ex->listens_to( Core::EVID_OPPONENT_MOVED ) )
    return;
  for ( const auto& opp : *opponent_of() )
  {
    if ( moved != opp.object() )
      continue;
    ex->signal_event( new Module::SourcedEvent( Core::EVID_OPPONENT_MOVED, moved ) );
    return;
  }
}

void Item::inform_engaged( const Mobile::Attackable& engaged )
{
  Core::UOExecutor* ex = uoexec_control();
  if ( !ex || !engaged || !ex->listens_to( Core::EVID_ENGAGED ) )
    return;
  ex->signal_event( new Module::EngageEvent( engaged.object() ) );
}

void Item::inform_disengaged( const Mobile::Attackable& disengaged )
{
  Core::UOExecutor* ex = uoexec_control();
  if ( !ex || !disengaged || !ex->listens_to( Core::EVID_DISENGAGED ) )
    return;
  ex->signal_event( new Module::DisengageEvent( disengaged.object() ) );
}

void Item::remove_opponent_of( const Mobile::Attackable& other )
{
  // no is_attackable() check it has to always work
  if ( !has_opponent_of() )
    return;
  if ( !other )
    return;
  opponent_of()->erase( other );
  if ( opponent_of()->empty() )
    clear_opponent_of();
}
void Item::add_opponent_of( Mobile::Attackable other )
{
  if ( !is_attackable() )
    return;
  if ( !other )
    return;
  opponent_of()->insert( std::move( other ) );
}

void Item::clear_opponents( bool inform_opponents )
{
  if ( !has_opponent_of() )
    return;
  // use a copy since clearing the others would call our remove_opponent_of
  auto opponents = *opponent_of();
  clear_opponent_of();

  for ( const auto& opp : opponents )
  {
    if ( auto* mob = opp.mobile() )
      mob->set_opponent( {}, inform_opponents );
  }
}

void Item::destroy()
{
  // Before the item leaves the world, so that the opponents it is disengaging from can still be
  // found through it.
  clear_opponents( false );
  // Leaving whatever home the item is in and the end of the item are one step. Split apart, they
  // are the shape that leaves a destroyed item filed in a container: the container's entry is a
  // plain pointer, so Reap frees the item and the entry stays behind.
  detach( *this );
  mark_orphan();
}
}  // namespace Pol::Items
