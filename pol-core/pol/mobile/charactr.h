/** @file
 *
 * @par History
 * - 2005/03/09 Shinigami: Added Prop Delay_Mod [ms] for WeaponDelay
 * - 2005/11/23 MuadDib:   Added warmode_wait for changing war mode.
 * - 2005/12/06 MuadDib:   Added uclang member for storing UC language from client.
 * - 2006/05/04 MuadDib:   Removed get_legal_item for no use.
 * - 2006/05/16 Shinigami: added Prop Race (RACE_* Constants) to support Elfs
 * - 2008/07/08 Turley:    get_flag1() changed to show WarMode of other player again
 *                         get_flag1_aos() removed
 * - 2009/02/01 MuadDib:   Resistance storage added.
 * - 2009/09/15 MuadDib:   Cleanup from registered houses on destroy
 *                         u32 registered_house added to store serial of registered multi.
 * - 2009/09/22 MuadDib:   Rewrite for Character/NPC to use ar(), ar_mod(), ar_mod(newvalue)
 * virtuals.
 * - 2009/09/22 Turley:    repsys param to applydamage
 * - 2009/10/14 Turley:    new priv canbeheardasghost
 * - 2009/10/14 Turley:    Added char.deaf() methods & char.deafened member
 * - 2009/10/17 Turley:    PrivUpdater for "seehidden", "seeghosts", "seeinvisitems" and "invul" -
 * Tomi
 *                         fixed "all" priv
 * - 2009/11/16 Turley:    added NpcPropagateEnteredArea()/inform_enteredarea() for event on
 * resurrection
 * - 2009/11/20 Turley:    RecalcVitals can update single Attributes/Vitals - based on Tomi
 * - 2010/01/15 Turley:    (Tomi) priv runwhilestealth
 * - 2010/01/22 Turley:    Speedhack Prevention System
 * - 2010/02/03 Turley:    MethodScript support for mobiles
 * - 2011/11/28 MuadDib:   Removed last of uox referencing code.
 */


#ifndef __CHARACTR_H
#define __CHARACTR_H

#include <cstddef>
#include <ctime>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "bscript/bobject.h"
#include "clib/passert.h"
#include "clib/rawtypes.h"
#include "clib/refptr.h"
#include "clib/strset.h"
#include "clib/weakptr.h"
#include "plib/uconst.h"
#include "pol/action.h"
#include "pol/baseobject.h"
#include "pol/dynproperties.h"
#include "pol/gameclck.h"
#include "pol/getitem.h"
#include "pol/mobile/attack.h"
#include "pol/mobile/attribute.h"
#include "pol/polclock.h"
#include "pol/reftypes.h"
#include "pol/skillid.h"
#include "pol/uobject.h"
#include "pol/utype.h"

namespace Pol
{
namespace Bscript
{
class Executor;
}  // namespace Bscript
namespace Clib
{
class StreamWriter;
}  // namespace Clib
namespace Core
{
class UContainer;
class WornItemsContainer;
}  // namespace Core
namespace Mobile
{
class Character;
}  // namespace Mobile
}  // namespace Pol

namespace Pol
{
namespace Bscript
{
class BObjectImp;
class EScriptProgram;
class ObjArray;
}  // namespace Bscript
namespace Clib
{
class ConfigElem;
}
namespace Accounts
{
class Account;
}
namespace Multi
{
class UBoat;
}
namespace Network
{
class Client;
}
namespace Items
{
class Item;
class UArmor;
class UWeapon;
}  // namespace Items
namespace Core
{
class ExportScript;
class Guild;
class OneShotTask;
class MenuItem;
class Party;
class RepSystem;
class SaveContext;
class Spellbook;
class UOExecutor;
class USpell;
class Vital;
struct PKTIN_00;
struct PKTIN_7D;
struct PKTIN_8D;
struct PKTIN_F8;

void ClientCreateChar( Network::Client* client, PKTIN_00* msg );
void ClientCreateCharKR( Network::Client* client, PKTIN_8D* msg );
void ClientCreateChar70160( Network::Client* client, PKTIN_F8* msg );
void createchar2( Accounts::Account* acct, unsigned index );
}  // namespace Core
namespace Module
{
class UOExecutorModule;
}
namespace Mobile
{
class Attribute;
class Character;
class PrivUpdater;

class AttributeValue
{
public:
  AttributeValue();
  int effective() const;
  int effective_tenths() const;
  int base() const;
  void base( unsigned short base );

  int temp_mod() const;
  void temp_mod( short temp );
  int intrinsic_mod() const;
  void intrinsic_mod( short val );
  unsigned char lock() const;
  void lock( unsigned char lockstate );
  unsigned short cap() const;
  void cap( unsigned short cap );

private:
  unsigned short _base;
  short _temp;
  short _intrinsic;  // humm, a vector here?
  unsigned char _lockstate;
  unsigned short _cap;
};

class VitalValue
{
public:
  VitalValue();
  // accessors:
  int current() const;
  int current_ones() const;
  int current_thousands() const;
  int maximum() const;
  int maximum_ones() const;
  bool is_at_maximum() const;
  int regenrate() const;
  // mutators:
protected:
  friend class Character;
  void current( int cur );
  void current_ones( int ones );
  void maximum( int val );
  void regenrate( int rate );
  bool consume( unsigned int hamt );
  void produce( unsigned int hamt );

private:
  unsigned int _current;  // 0 to 10000000 [0 to 100000.00]
  unsigned int _maximum;
  int _regenrate;  // in hundredths of points per minute
};

/**
 * Represents a buff icon in the buff bar, see packet 0xDF documentation for more details
 */
struct Buff
{
  // Polclock when the buff will end (only for displaying countdown)
  Core::gameclock_t end;
  // Name cliloc ID
  u32 cl_name;
  // Description cliloc ID
  u32 cl_descr;
  // Unicode string, arguments to be replaced in cl_name/cl_descr, separated by tabs
  std::string name_arguments;
  std::string desc_arguments;
};

struct reportable_t
{
  u32 serial;
  Core::polclock_t polclock;
};
inline bool operator<( const reportable_t& lhs, const reportable_t& rhs )
{
  return ( lhs.serial < rhs.serial ) || ( lhs.serial == rhs.serial && lhs.polclock < rhs.polclock );
}

enum class PRIV_FLAGS : u32
{
  MOVE_ANY = 1 << 0,  // should everything be moveable?
  MOVE_ANY_DIST = 1 << 1,
  RENAME_ANY = 1 << 2,  // should everything be renameable?
  CLOTHE_ANY = 1 << 3,
  INVUL = 1 << 4,
  SEE_HIDDEN = 1 << 5,
  SEE_GHOSTS = 1 << 6,
  HEAR_GHOSTS = 1 << 7,
  SEE_INVIS_ITEMS = 1 << 8,
  DBLCLICK_ANY = 1 << 9,
  LOS_ANY = 1 << 10,  // all targetting ignore LOS?
  IGNORE_DOORS = 1 << 11,
  FREEMOVE = 1 << 12,
  FIRE_WHILE_MOVING = 1 << 13,
  ATTACK_HIDDEN = 1 << 14,
  HIDDEN_ATTACK = 1 << 15,
  PLOG_ANY = 1 << 16,
  CAN_BE_HEARD_AS_GHOST = 1 << 17,
  RUN_WHILE_STEALTH = 1 << 18,
  SPEEDHACK = 1 << 19,

  ALL = ~0u,  // all bits set
};


enum class MOB_FLAGS : u16
{
  READY_TO_SWING = 1 << 0,
  MURDERER = 1 << 1,
  PARTY_CAN_LOOT = 1 << 2,
  TRADE_ACCEPTED = 1 << 3,
  DEAD = 1 << 4,
  HIDDEN = 1 << 5,
  FROZEN = 1 << 6,
  PARALYZED = 1 << 7,
  WARMODE = 1 << 8,
  POISONED = 1 << 9,
  LOGGED_IN = 1 << 10,  // for NPCs, this is always true.
  CONNECTED = 1 << 11,
  USE_ADJUSTMENTS = 1 << 12,  // NPCs
};

// NOTES:
//  The location of the wornitems container MUST be updated whenever the character
//  moves.  This is so that range checks for things in his pack will succeed.
//
// Consider: make a class, UCreature, derived from UObject.  Character would derive from
//  this, as might NPC.

class Character : public Core::UObject
{
  // types:
  using base = UObject;
  using AttackableSet = std::set<Attackable>;

public:
  explicit Character( u32 objtype,
                      Core::UOBJ_CLASS uobj_class = Core::UOBJ_CLASS::CLASS_CHARACTER );
  ~Character() override;

private:
  // non-implemented functions:
  Character( const Character& );
  Character& operator=( const Character& );

  // UOBJECT INTERFACE
public:
  size_t estimatedSize() const override;

  void destroy() override;
  unsigned int weight() const override;

  bool setgraphic( u16 newobjtype ) override;
  void on_color_changed() override;
  void setfacing( u8 newfacing ) override;
  void on_facing_changed() override;

  void readProperties( Clib::ConfigElem& elem ) override;

  Bscript::BObjectImp* make_ref() override;

  Bscript::BObjectImp* get_script_member( const char* membername ) const override;
  Bscript::BObjectImp* get_script_member_id( const int id ) const override;  // id test
  Bscript::BObjectImp* set_script_member( const char* membername,
                                          const std::string& value ) override;
  Bscript::BObjectImp* set_script_member( const char* membername, int value ) override;
  Bscript::BObjectImp* set_script_member_id( const int id,
                                             const std::string& value ) override;  // id test
  Bscript::BObjectImp* set_script_member_id( const int id,
                                             int value ) override;  // id test
  Bscript::BObjectImp* set_script_member_id_double( const int id, double value ) override;
  Bscript::BObjectImp* script_method_id( const int id, Core::UOExecutor& ex ) override;
  Bscript::BObjectImp* custom_script_method( const char* methodname,
                                             Core::UOExecutor& ex ) override;
  bool script_isa( unsigned isatype ) const override;
  const char* target_tag() const override;
  bool get_method_hook( const char* methodname, Bscript::Executor* ex, Core::ExportScript** hook,
                        unsigned int* PC ) const override;

  /// Everything a world save writes for this mobile: the mobile itself into one file, its worn
  /// items split between that file and the equipment one. This is one indivisible piece of a
  /// save, which is what lets the two files be written in parallel.
  void printForSave( Clib::StreamWriter& sw_mobile, Clib::StreamWriter& sw_equip ) const;

protected:
  std::string_view classname() const override;
  void printOn( Clib::StreamWriter& sw ) const override;
  void printProperties( Clib::StreamWriter& sw ) const override;
  void printDebugProperties( Clib::StreamWriter& sw ) const override;

public:
  Bscript::BObjectImp* make_offline_ref();

  // NPC INTERFACE
public:
  virtual Items::UWeapon* intrinsic_weapon();

  virtual void inform_disengaged( const Attackable& disengaged );
  virtual void inform_engaged( const Attackable& engaged );
  virtual void inform_criminal( Character* thecriminal );
  virtual void inform_leftarea( Character* wholeft );
  virtual void inform_enteredarea( Character* whoentered );
  // boat: the boat that moved the character, nullptr if it moved by itself
  virtual void inform_moved( Character* moved, const Multi::UBoat* boat );
  virtual void inform_imoved( Character* chr, const Multi::UBoat* boat );
  virtual double armor_absorb_damage( double damage );
  virtual void get_hitscript_params( double damage, Items::UArmor** parmor,
                                     unsigned short* rawdamage );
  virtual unsigned short ar() const;
  virtual void refresh_ar();

  virtual void apply_raw_damage_hundredths( unsigned int damage, Character* source,
                                            bool userepsys = true,
                                            bool send_damage_packet = false );
  void on_swing_failure( Character* attacker );
  virtual void on_death( Items::Item* corpse );

  virtual bool can_be_renamed_by( const Character* chr ) const;
  virtual bool can_be_clothed_by( const Character* chr ) const;

  virtual void repsys_on_attack( Character* defender );
  virtual void repsys_on_damage( Character* defender );
  virtual void repsys_on_help( Character* recipient );
  virtual unsigned char hilite_color_idx( const Character* seen_by ) const;
  virtual unsigned short name_color( const Character* seen_by ) const;

protected:
  virtual u16 get_damaged_sound() const;

  // EQUIPMENT / ITEMS
public:
  unsigned short carrying_capacity() const;
  bool layer_is_equipped( int layer ) const;

  bool strong_enough_to_equip( const Items::Item* item ) const;
  bool equippable( const Items::Item* item ) const;
  bool is_equipped( const Items::Item* item ) const;
  void equip( Items::Item* item );  // You MUST check equippable() before calling this
  void unequip( Items::Item* item );
  /// The container an equipped item names as its own; the same one item->container points at.
  Core::WornItemsContainer* worn_items() const { return wornitems.get(); }

  Core::Spellbook* spellbook( u8 school ) const;
  Core::UContainer* backpack() const;
  Items::Item* wornitem( int layer ) const;
  unsigned int gold_carried() const;
  void spend_gold( unsigned int amount );

  DYN_PROPERTY( gotten_item, Core::GottenItem, Core::PROP_GOTTEN_BY, Core::GottenItem{} );
  void clear_gotten_item();

  void add_remote_container( Items::Item* );

  /// Drop shown containers that have since been destroyed. Housekeeping only -- nothing reads such
  /// an entry, but a strong reference stops ObjectHash::Reap from collecting what it points at.
  void prune_remote_containers();

  Items::Item* search_remote_containers( u32 find_serial, bool* isRemoteContainer ) const;
  bool shown_a_container( const Core::UObject* obj ) const;
  bool can_reach( const Core::UObject* obj, u16 range ) const;

  /**
   * Is this object somewhere this character is being kept updated about, and so has to be told when
   * it changes?
   *
   * Both ways an object reaches a client: membership -- it sits in a container they were shown,
   * which may stand nowhere at all -- and geometry. `shown_a_container()` is the membership arm on
   * its own.
   *
   * Coarse: it says nothing about whether the player can *perceive* the object, so concealment,
   * hiding, invisibility and line of sight remain the caller's business. Mobiles are not its
   * business at all, since that question carries a privilege layer this does not implement -- ask
   * is_visible_to_me() and broadcast with the send_*_to_nearby_cansee() family.
   */
  bool is_shown( const Core::UObject* obj ) const;
  bool is_shown( const Character* ) const = delete;
  bool is_shown( std::nullptr_t ) const = delete;

  Items::Item* find_wornitem( u32 find_serial ) const;
  bool has_shield() const;
  Items::UArmor* get_shield() const;
  bool is_piloting_boat() const;

  // MOVEMENT
public:
  bool on_mount() const;
  static Plib::MOVEMODE decode_movemode( const std::string& str );
  static std::string encode_movemode( Plib::MOVEMODE movemode );
  bool can_face( Core::UFACING i_facing );
  bool face( Core::UFACING i_facing, int flags = 0 );
  bool move( unsigned char dir );
  bool CustomHousingMove( unsigned char i_dir );
  void tellmove( const Multi::UBoat* boat = nullptr );
  void check_region_changes();
  void check_weather_region_change( bool force = false );
  void check_light_region_change();
  void check_justice_region_change();
  void check_music_region_change();
  void realm_changed();

  bool CheckPushthrough();
  // KLUDGE - a more foolproof way is needed to keep this in sync.
  void position_changed();

  void update_objects_on_range_change( u8 newrange );

  // COMBAT
public:
  // Attackable api
  void remove_opponent_of( const Attackable& other );
  void add_opponent_of( Attackable other );

  void select_opponent( Attackable opponent );
  void set_opponent( Attackable opponent, bool inform_old_opponent = true );

  void clear_opponent_of();
  void clear_opponents();

  void send_warmode();
  unsigned short get_weapon_skill() const;
  Core::USKILLID weapon_skillid() const;
  const AttributeValue& weapon_attribute() const;

  Core::UACTION weapon_anim() const;
  unsigned short random_weapon_damage() const;
  unsigned short min_weapon_damage() const;
  unsigned short max_weapon_damage() const;
  void damage_weapon();
  void do_attack_effects( const Attackable& target );
  void do_imhit_effects();
  void do_hit_success_effects();
  void do_hit_failure_effects();

  bool is_attackable( const Attackable& att ) const;
  Attackable get_opponent() const;
  Attackable get_attackable_opponent() const;

  Items::UArmor* choose_armor() const;

  void showarmor() const;

  void reset_swing_timer();
  void check_attack_after_move( bool check_opponents_after_check );
  void attack( const Attackable& opponent );
  void send_highlight() const;
  bool manual_set_swing_timer( Core::polclock_t time );

  const AttackableSet& hostiles() const;
  void run_hit_script( const Attackable& defender, double damage );

private:
  void schedule_attack();
  bool projectile_attack_check();
  double attack_parry_check( Character* opponent_mobile, double damage );
  static void swing_task_func( Character* chr );

  // ATTRIBUTES / VITALS
public:
  void disable_regeneration_for( unsigned int milliseconds );
  virtual void resetEquipableProperties();
  void updateEquipableProperties( Items::Item* item );

  u16 strength() const;
  u16 intelligence() const;
  u16 dexterity() const;

  u16 max_hits() const;
  u32 max_hits_hundredths() const;
  u16 max_mana() const;
  u16 max_stamina() const;

  void set_strength( u16 strength );
  void set_intelligence( u16 intelligence );
  void set_dexterity( u16 dexterity );
  void validate_stat_ranges();

  double apply_damage( double damage, Character* source = nullptr, bool userepsys = true,
                       bool send_damage_packet = false );
  void heal_damage_hundredths( unsigned int damage );

  void resurrect();
  void die();
  bool dead() const;
  bool check_skill( Core::USKILLID skillid, int difficulty, unsigned short pointvalue );

  const AttributeValue& attribute( unsigned attrid ) const;
  AttributeValue& attribute( unsigned attrid );
  void set_caps_to_default();

  const VitalValue& vital( unsigned vitalid ) const;
  VitalValue& vital( unsigned vitalid );
  void regen_vital( const Core::Vital* );  // throw()
  enum class VitalCalcFlags : u8
  {
    NONE = 0,
    ATTRIBUTES = 1,
    VITALS = 2,
    NOTIFY = 4,
  };
  void calc_vital_stuff( VitalCalcFlags flags );
  void calc_single_vital( const Core::Vital* pVital, bool notify_clients = true );
  void calc_single_attribute( const Attribute* pAttr );
  void set_vitals_to_maximum( bool notify_clients = true );  // throw();
  enum class VitalDepletedReason
  {
    // used in depleted hook as reason parameter
    REGENERATE = 0,
    DAMAGE,
    MOVEMENT,
    DEATH,
    RESURRECT,
    SCRIPT,
  };
  void produce( const Core::Vital* pVital, VitalValue& vv, unsigned int amt );
  bool consume( const Core::Vital* pVital, VitalValue& vv, unsigned int amt,
                VitalDepletedReason reason );
  void set_current_ones( const Core::Vital* pVital, VitalValue& vv, unsigned int ones,
                         VitalDepletedReason reason );
  void set_current( const Core::Vital* pVital, VitalValue& vv, unsigned int ones,
                    VitalDepletedReason reason );

  // REPUTATION
public:
  friend class Core::RepSystem;

  Bscript::ObjArray* GetReportables() const;
  Bscript::ObjArray* GetAggressorTo() const;
  Bscript::ObjArray* GetLawFullyDamaged() const;

  bool is_aggressor_to( const Character* chr ) const;
  void restart_aggressor_timer( Character* chr, Core::polclock_t until );
  void remove_as_aggressor_to( Character* chr );

  bool has_lawfully_damaged( const Character* chr ) const;
  void restart_lawfully_damaged_timer( Character* chr, Core::polclock_t until );
  void remove_as_lawful_damager( Character* chr );

  bool is_criminal() const;
  bool is_temporally_criminal() const;
  void restart_criminal_timer( Core::polclock_t until );
  void clear_criminal_timer();

  bool is_murderer() const;
  bool is_innocent_to( const Character* chr ) const;
  void make_criminal( int level = 1 );
  void make_murderer( bool newlval = true );
  void make_aggressor_to( Character* chr );
  void make_lawfullydamaged_to( Character* chr );

  void add_to_be_reportable( u32 serial );
  void clear_to_be_reportables();
  void commit_to_reportables();
  void clear_reportable( u32 serial, Core::polclock_t time );
  void clear_my_aggressors();
  void clear_my_lawful_damagers();
  void check_undamaged();

  void on_criminal_changed();
  void on_murderer_changed();
  void on_aggressor_changed();
  void on_lawfullydamaged_changed();

  // GUILD
public:
  DYN_PROPERTY_POINTER( guild, Core::Guild*, Core::PROP_GUILD );
  unsigned int guildid() const;
  bool is_guild_ally( const Character* chr ) const;
  bool is_guild_enemy( const Character* chr ) const;

  // PARTY
public:
  DYN_PROPERTY_POINTER( party, Core::Party*, Core::PROP_PARTY );
  DYN_PROPERTY_POINTER( candidate_of, Core::Party*, Core::PROP_PARTY_CANDIDATE );
  DYN_PROPERTY_POINTER( offline_mem_of, Core::Party*, Core::PROP_PARTY_OFFLINE );
  bool party_can_loot() const;
  void set_party_can_loot( bool );
  void set_party_invite_timeout();
  bool has_party_invite_timeout() const;
  void cancel_party_invite_timeout();

  // SECURE TRADING
public:
  bool is_trading() const;
  void create_trade_container();
  Core::UContainer* trade_container();
  Character* trading_with() const;
  void trading_with( Character* other );
  bool trade_accepted() const;
  void trade_accepted( bool newvalue );
  // The offered currency. The coins stay in the backpack until the trade completes.
  DYN_PROPERTY( trade_gold, u32, Core::PROP_TRADE_GOLD, 0 );
  DYN_PROPERTY( trade_platinum, u32, Core::PROP_TRADE_PLATINUM, 0 );
  // Accepts before this time are ignored, the partner has just lowered its offer.
  DYN_PROPERTY( trade_accept_after, Core::polclock_t, Core::PROP_TRADE_ACCEPT_AFTER, 0 );
  void clear_trade_currency();

  // SCRIPT
public:
  void schedule_spell( Core::USpell* );
  bool casting_spell() const;
  bool skill_ex_active() const;
  bool start_script( Bscript::EScriptProgram* prog, bool start_attached,
                     Bscript::BObjectImp* param2 = nullptr, Bscript::BObjectImp* param3 = nullptr,
                     Bscript::BObjectImp* param4 = nullptr );
  bool start_skill_script( Bscript::EScriptProgram* prog );
  bool start_itemuse_script( Bscript::EScriptProgram* prog, Items::Item* item,
                             bool start_attached );
  bool start_snoop_script( Bscript::EScriptProgram* prog, Items::Item* item,
                           Mobile::Character* owner );
  bool start_spell_script( Bscript::EScriptProgram* prog, Core::USpell* spell );
  void cancel_menu();

private:
  friend void handle_script_cursor( Character* chr, UObject* obj );
  friend void menu_selection_made( Network::Client* client, Core::MenuItem* mi,
                                   Core::PKTIN_7D* msg );
  friend class Module::UOExecutorModule;
  void stop_skill_script();

  // CLIENT
public:
  bool logged_in() const;
  void logged_in( bool newvalue );
  bool connected() const;
  void connected( bool newvalue );
  bool has_active_client() const;
  bool has_active_prompt() const;
  bool has_active_gump() const;
  bool has_active_textentry() const;
  bool is_house_editing() const;
  bool target_cursor_busy() const;
  u16 last_textcolor() const;
  void last_textcolor( u16 new_color );

  u8 get_flag1( Network::Client* other_client ) const;

  u8 los_size() const;
  bool in_visual_range( const Core::UObject* other ) const;
  bool in_visual_range( const Core::UObject* other, const Core::Pos4d& pos ) const;
  bool in_visual_range( const Core::UObject* other, const Core::Pos2d& pos ) const;

  // PRIVS SETTINGS STATUS
public:
  void on_aos_ext_stat_changed();
  void on_cmdlevel_changed();
  void on_poison_changed();
  void on_hidden_changed();
  void on_concealed_changed();

  bool warmode() const;
  void set_warmode( bool warmode );
  void set_stealthsteps( unsigned short newval );
  bool doors_block() const;
  bool ignores_line_of_sight() const;

  bool is_visible() const;  // meant to combine "hiding", "concealed", "invisible" etc.
  bool is_visible_to_me( const Character* chr, bool check_range = true ) const;
  bool hidden() const;
  void hidden( bool value );
  void unhide();
  unsigned char concealed() const;
  void concealed( unsigned char value );
  bool is_concealed_from_me( const Character* chr ) const;
  bool invul() const;
  bool frozen() const;
  bool paralyzed() const;
  bool squelched() const;
  bool deafened() const;
  bool poisoned() const;
  void poisoned( bool value );
  unsigned char cmdlevel() const;
  void cmdlevel( unsigned char value, bool update_on_change = true );

  // Tests whether item is at a legal location and within reach of the character (range).
  // Range == -1 takes the default accessible distance,
  // any smaller negative number ignores the range check.
  bool can_access( const Items::Item* item, int range = -1 ) const;

  bool can_move( const Items::Item* item ) const;
  bool can_rename( const Character* chr ) const;
  bool can_clothe( const Character* chr ) const;
  bool can_hearghosts() const;
  bool can_be_heard_as_ghost() const;
  bool can_seeinvisitems() const;
  bool can_dblclickany() const;
  bool can_moveanydist() const;
  bool can_plogany() const;
  bool can_speedhack() const;
  bool can_freemove() const;

  bool has_privilege( const char* priv ) const;
  bool setting_enabled( const char* setting ) const;
  void grant_privilege( const char* priv );
  void revoke_privilege( const char* priv );
  void set_setting( const char* setting, bool value );
  std::string all_settings() const;
  std::string all_privs() const;
  void set_privs( const std::string& privlist );

  void check_concealment_level();

private:
  void refresh_cached_settings( bool update = true );

  // SERIALIZATION
public:
  void readCommonProperties( Clib::ConfigElem& elem );
  void readAttributesAndVitals( Clib::ConfigElem& elem );

protected:
  void printWornItems( Clib::StreamWriter& sw_pc, Clib::StreamWriter& sw_equip ) const;

  // CREATION
private:
  friend void Core::ClientCreateChar( Network::Client* client, Core::PKTIN_00* msg );
  friend void Core::ClientCreateCharKR( Network::Client* client, Core::PKTIN_8D* msg );
  friend void Core::ClientCreateChar70160( Network::Client* client, Core::PKTIN_F8* msg );
  friend void Core::createchar2( Accounts::Account* acct, unsigned index );

  // MISC
public:
  void removal_cleanup();
  void disconnect_cleanup();
  int charindex() const;  // find account character index, or -1 if not found.
  void on_delete_from_account();
  bool has_paperdoll() const;

  // BUFF/DEBUFF BAR
public:
  void addBuff( u16 icon, u16 duration, u32 cl_name, const std::string& name_arguments,
                u32 cl_descr, const std::string& desc_arguments );
  bool delBuff( u16 icon );
  void clearBuffs();
  void send_buffs();

  // ==========================================================
  // DATA:
  // ==========================================================
  // UOBJECT INTERFACE

  // NPC INTERFACE
protected:
  // EQUIPMENT / ITEMS
protected:
  DYN_PROPERTY( carrying_capacity_mod, s16, Core::PROP_CARRY_CAPACITY_MOD, 0 );

  Items::UWeapon* weapon;
  Items::UArmor* shield;
  std::vector<Items::UArmor*> armor_;

  ref_ptr<Core::WornItemsContainer> wornitems;

private:
  // Containers a script has shown this character with uo::SendOpenSpecialContainer(), which they
  // may reach regardless of where either of them stands. Cleared whenever they move and when they
  // disconnect. The references are strong, so a listed container cannot be collected.
  std::vector<Core::ItemRef> remote_containers_;

  // MOVEMENT
public:
  u8 dir;  // the entire 'dir' from their last MSG02_WALK
  short gradual_boost;
  Core::Pos4d lastpos;  // position before their last MSG02_WALK

  enum MOVEREASON : u8
  {
    WALKED = 0,
    OTHER = 0,
    MULTIMOVE = 1
  } move_reason;
  Plib::MOVEMODE movemode;
  DYN_PROPERTY( lightoverride, int, Core::PROP_LIGHTOVERRIDE, -1 );
  DYN_PROPERTY( lightoverride_until, Core::gameclock_t, Core::PROP_LIGHTOVERRIDE_UNTIL, 0 );

  DYN_PROPERTY( movement_cost, Core::MovementCostMod, Core::PROP_MOVEMENTCOST_MOD,
                Core::MovementCostMod::DEFAULT );
  // COMBAT
public:
  u32 warmode_wait;

protected:
  u16 ar_;
  DYN_PROPERTY( ar_mod, s16, Core::PROP_AR_MOD, 0 );
  DYN_PROPERTY( delay_mod, s16, Core::PROP_DELAY_MOD, 0 );
  DYN_PROPERTY( hitchance_mod, s16, Core::PROP_HIT_CHANCE_MOD, 0 );
  DYN_PROPERTY( evasionchance_mod, s16, Core::PROP_EVASIONCHANCE_MOD, 0 );
  DYN_PROPERTY( parrychance_mod, s16, Core::PROP_PARRYCHANCE_MOD, 0 );

  Attackable opponent_;
  AttackableSet opponent_of;
  Core::polclock_t swing_timer_start_clock_;
  Core::OneShotTask* swing_task;
  // ATTRIBUTES / VITALS
public:
  Core::polclock_t disable_regeneration_until;
  std::vector<AttributeValue> attributes;
  std::vector<VitalValue> vitals;
  // REPUTATION
private:
  using MobileCont = std::map<Core::CharacterRef, Core::polclock_t>;
  using ReportableList = std::set<reportable_t>;
  using ToBeReportableList = std::set<USERIAL>;

  mutable MobileCont aggressor_to_;
  mutable MobileCont lawfully_damaged_;
  Core::polclock_t criminal_until_;
  Core::OneShotTask* repsys_task_;
  ToBeReportableList to_be_reportable_;
  ReportableList reportable_;
  // GUILD
private:
  // PARTY
private:
  Core::OneShotTask* party_decline_timeout_;
  // SECURE TRADING
private:
  ref_ptr<Core::UContainer> trading_cont_;
  Core::CharacterRef trading_with_;
  // SCRIPT
public:
  DYN_PROPERTY( disable_skills_until, time_t, Core::PROP_DISABLE_SKILLS_UNTIL, 0 );

protected:
  Core::UOExecutor* script_ex;
  Core::OneShotTask* spell_task;
  // CLIENT
public:
  Network::Client* client;
  std::string uclang;

private:
  u16 _last_textcolor;
  // PRIVS SETTINGS STATUS
public:
  u8 cmdlevel_;

  DYN_PROPERTY( skillstatcap, Core::SkillStatCap, Core::PROP_STATCAP_SKILLCAP,
                Core::SkillStatCap::DEFAULT );
  DYN_PROPERTY( followers, Core::ExtStatBarFollowers, Core::PROP_EXT_STATBAR_FOLLOWERS,
                Core::ExtStatBarFollowers::DEFAULT );
  DYN_PROPERTY( tithing, s32, Core::PROP_EXT_STATBAR_TITHING, 0 );

protected:
  u8 concealed_;  // 0 to cmdlevel
  u16 stealthsteps_;
  u32 mountedsteps_;

  Clib::StringSet privs;
  Clib::StringSet settings;
  friend class PrivUpdater;
  Core::AttributeFlags<PRIV_FLAGS> cached_settings;
  Core::AttributeFlags<MOB_FLAGS> mob_flags_;

  DYN_PROPERTY( squelched_until, Core::gameclock_t, Core::PROP_SQUELCHED_UNTIL, 0 );
  DYN_PROPERTY( deafened_until, Core::gameclock_t, Core::PROP_DEAFENED_UNTIL, 0 );

private:
  // SERIALIZATION

  // CREATION
protected:
  Core::gameclock_t created_at;

  // BUFF/DEBUFF BAR
protected:
  std::map<u16, Buff> buffs_;  // indexed by icon ID

  // MISC
public:
  Core::AccountRef acct;
  u32 registered_multi;
  u32 last_corpse;
  u32 trueobjtype;
  u16 truecolor;
  Plib::UGENDER gender;
  Plib::URACE race;

protected:
  Core::polclock_t position_changed_at_;
  Core::polclock_t moved_at_;

public:
  DYN_PROPERTY( dblclick_wait, u32, Core::PROP_DOUBLECLICK_WAIT, 0 );

  DYN_PROPERTY( title_prefix, std::string, Core::PROP_TITLE_PREFIX, "" );
  DYN_PROPERTY( title_suffix, std::string, Core::PROP_TITLE_SUFFIX, "" );
  DYN_PROPERTY( title_guild, std::string, Core::PROP_TITLE_GUILD, "" );
  DYN_PROPERTY( title_race, std::string, Core::PROP_TITLE_RACE, "" );

  // Title around the name for the paperdoll and the AOS tooltip: title_prefix
  // before, suffix/(race)/[guild] after, each with its ServSpecOpt separator
  // and left out when unset. The paperdoll has no guild part.
  struct DisplayedTitle
  {
    std::string before;
    std::string after;
  };
  DisplayedTitle displayed_title( bool with_guild ) const;
};


inline bool Character::dead() const
{
  return mob_flags_.get( MOB_FLAGS::DEAD );
}

inline bool Character::is_visible() const
{
  return !( hidden() || concealed_ );
}

inline bool Character::hidden() const
{
  return mob_flags_.get( MOB_FLAGS::HIDDEN );
}

inline void Character::hidden( bool value )
{
  if ( value != hidden() )
  {
    mob_flags_.change( MOB_FLAGS::HIDDEN, value );
    on_hidden_changed();
  }
}

inline unsigned char Character::concealed() const
{
  return concealed_;
}

inline void Character::concealed( unsigned char value )
{
  if ( concealed_ != value )
  {
    concealed_ = value;
    on_concealed_changed();
  }
}

inline bool Character::frozen() const
{
  return mob_flags_.get( MOB_FLAGS::FROZEN );
}

inline bool Character::paralyzed() const
{
  return mob_flags_.get( MOB_FLAGS::PARALYZED );
}

inline bool Character::poisoned() const
{
  return mob_flags_.get( MOB_FLAGS::POISONED );
}

inline void Character::poisoned( bool value )
{
  if ( value != poisoned() )
  {
    mob_flags_.change( MOB_FLAGS::POISONED, value );
    on_poison_changed();
  }
}

inline unsigned char Character::cmdlevel() const
{
  return cmdlevel_;
}

inline void Character::cmdlevel( unsigned char value, bool update_on_change )
{
  if ( cmdlevel_ != value )
  {
    cmdlevel_ = value;
    if ( update_on_change )
      on_cmdlevel_changed();
  }
}

inline unsigned short Character::ar() const
{
  return ar_;
}

inline bool Character::skill_ex_active() const
{
  return ( script_ex != nullptr );
}

inline bool Character::casting_spell() const
{
  return ( spell_task != nullptr );
}

inline const Character::AttackableSet& Character::hostiles() const
{
  return opponent_of;
}

inline bool Character::ignores_line_of_sight() const
{
  return cached_settings.get( PRIV_FLAGS::LOS_ANY );
}
inline bool Character::can_seeinvisitems() const
{
  return cached_settings.get( PRIV_FLAGS::SEE_INVIS_ITEMS );
}
inline bool Character::can_dblclickany() const
{
  return cached_settings.get( PRIV_FLAGS::DBLCLICK_ANY );
}

inline bool Character::has_shield() const
{
  return ( shield != nullptr );
}

inline Items::UArmor* Character::get_shield() const
{
  return shield;
}

inline const AttributeValue& Character::attribute( unsigned attrid ) const
{
  passert( attrid < attributes.size() );
  return attributes[attrid];
}
inline AttributeValue& Character::attribute( unsigned attrid )
{
  passert( attributes.size() > attrid );
  return attributes[attrid];
}
inline const VitalValue& Character::vital( unsigned vitalid ) const
{
  passert( vitals.size() > vitalid );
  return vitals[vitalid];
}
inline VitalValue& Character::vital( unsigned vitalid )
{
  passert( vitalid < vitals.size() );
  return vitals[vitalid];
}

inline bool Character::in_visual_range( const Core::UObject* other ) const
{
  return in_range( other, los_size() + other->visible_size() );
}
inline bool Character::in_visual_range( const Core::UObject* other, const Core::Pos4d& pos ) const
{
  if ( other )
    return in_range( pos, los_size() + other->visible_size() );
  return in_range( pos, los_size() );
}
inline bool Character::in_visual_range( const Core::UObject* other, const Core::Pos2d& pos ) const
{
  if ( other )
    return in_range( pos, los_size() + other->visible_size() );
  return in_range( pos, los_size() );
}

// dave moved this here from .cpp 2/3/3 so i can use it in uoemod.cpp
inline void NpcPropagateMove( Character* chr, Character* moved, const Multi::UBoat* boat )
{
  if ( chr != moved )
  {
    chr->inform_moved( moved, boat );
    moved->inform_imoved( chr, boat );
  }
}

inline void NpcPropagateCriminal( Character* chr, Character* thecriminal )
{
  if ( chr != thecriminal )
    chr->inform_criminal( thecriminal );
}

inline void NpcPropagateLeftArea( Character* chr, Character* wholeft )
{
  if ( chr != wholeft )
  {
    chr->inform_leftarea( wholeft );
  }
}

// The damage left after armor of the given ar absorbs its part, for Character and NPC alike.
unsigned short calc_thru_damage( double damage, unsigned short ar );

inline void NpcPropagateEnteredArea( Character* chr, Character* whoentered )
{
  if ( chr != whoentered )
  {
    chr->inform_enteredarea( whoentered );
  }
}

// minimal bitflag operators
inline constexpr Character::VitalCalcFlags operator|( Character::VitalCalcFlags a,
                                                      Character::VitalCalcFlags b )
{
  return static_cast<Character::VitalCalcFlags>( static_cast<u8>( a ) | static_cast<u8>( b ) );
}
inline constexpr Character::VitalCalcFlags operator&( Character::VitalCalcFlags a,
                                                      Character::VitalCalcFlags b )
{
  return static_cast<Character::VitalCalcFlags>( static_cast<u8>( a ) & static_cast<u8>( b ) );
}
inline constexpr Character::VitalCalcFlags& operator|=( Character::VitalCalcFlags& a,
                                                        Character::VitalCalcFlags b )
{
  a = a | b;
  return a;
}
}  // namespace Mobile
}  // namespace Pol
#endif
