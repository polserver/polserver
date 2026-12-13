#include <exception>
#include <fstream>
#include <string>

#include "clib/cfgelem.h"
#include "clib/cfgfile.h"
#include "pol/item/wepntmpl.h"
#include "pol/testing/testenv.h"

namespace Pol::Testing
{
namespace
{
const std::string testdir = unittest_path( "weapondesc" );

// The projectile_type a bow with the given ProjectileType line loads with, or "refused" when the
// load throws. The rest is a complete bow, so a refusal comes from ProjectileType alone. The
// element has no Name, so building it registers nothing in the game state.
std::string projectile_type_of( const std::string& value )
{
  const std::string path = testdir + "/itemdesc.cfg";
  {
    std::ofstream ofs( path );
    ofs << "Weapon 0x40B000\n{\n  Graphic 0xEFA\n  Attribute Wrestling\n  Damage 1d4\n"
           "  Speed 50\n  MaxHP 50\n  Projectile 1\n  ProjectileType "
        << value << "\n  ProjectileAnim 0xF42\n  ProjectileSound 0x234\n}\n";
  }
  Clib::ConfigFile cf( path.c_str(), "Weapon" );
  Clib::ConfigElem elem;
  cf.read( elem );
  // no source, so a refusal throws without printing a config error to the log
  elem.set_source( static_cast<const Clib::ConfigSource*>( nullptr ) );
  try
  {
    Items::WeaponDesc desc( 0x40B000, elem, nullptr );
    return fmt::format( "{:#x}", desc.projectile_type );
  }
  catch ( const std::exception& )
  {
    return "refused";
  }
}
}  // namespace

void weapondesc_test()
{
  UnitTestDir dir( testdir );
  // An ammunition objtype is wider than 16 bits.
  UnitTest( [] { return projectile_type_of( "0x40A000" ); }, std::string( "0x40a000" ),
            "ProjectileType keeps an objtype above 0xFFFF" );
  UnitTest( [] { return projectile_type_of( "0xF3F" ); }, std::string( "0xf3f" ),
            "ProjectileType reads a 16-bit objtype" );
  // Objtype 0 stops the load: no ammunition has it, so the weapon would never fire. A value that
  // is not a number reads as 0 and is refused with it.
  UnitTest( [] { return projectile_type_of( "0" ); }, std::string( "refused" ),
            "ProjectileType refuses objtype 0" );
  UnitTest( [] { return projectile_type_of( "arrow" ); }, std::string( "refused" ),
            "ProjectileType refuses a name" );
}
}  // namespace Pol::Testing
