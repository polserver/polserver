#include <string>

#include "pol/network/client.h"
#include "pol/network/packethooks.h"
#include "pol/testing/testenv.h"

namespace Pol::Testing
{
void clientversion_test()
{
  // A packet hook with a Client version applies to that version and later ones.
  using Network::VersionDetailStruct;
  const VersionDetailStruct v7090{ 7, 0, 9, 0 };
  UnitTest( [&] { return Network::CompareVersionDetail( v7090, v7090 ); }, true,
            "CompareVersionDetail counts the same version as newer or equal" );
  UnitTest( [&] { return Network::CompareVersionDetail( { 7, 0, 10, 0 }, v7090 ); }, true,
            "CompareVersionDetail compares the revision as a number, not text" );
  UnitTest( [&] { return Network::CompareVersionDetail( { 7, 0, 9, 1 }, v7090 ); }, true,
            "CompareVersionDetail counts a later patch as newer" );
  UnitTest( [&] { return Network::CompareVersionDetail( { 6, 9, 99, 99 }, v7090 ); }, false,
            "CompareVersionDetail lets the major version decide first" );
  UnitTest( [&] { return Network::CompareVersionDetail( { 7, 0, 8, 99 }, v7090 ); }, false,
            "CompareVersionDetail counts an earlier revision as older" );

  // The Client version of packethooks.cfg: four numbers, or before 5.0.7 three and a letter.
  const auto parsed = []( const std::string& ver )
  {
    VersionDetailStruct detail{};
    Network::SetVersionDetailStruct( ver, detail );
    return fmt::format( "{}.{}.{}.{}", detail.major, detail.minor, detail.rev, detail.patch );
  };
  UnitTest( [&] { return parsed( "7.0.16.3" ); }, std::string( "7.0.16.3" ),
            "SetVersionDetailStruct reads four numbers" );
  UnitTest( [&] { return parsed( "7.0.9" ); }, std::string( "7.0.9.0" ),
            "SetVersionDetailStruct reads a missing patch as 0" );
  UnitTest( [&] { return parsed( "4.0.7a" ); }, std::string( "4.0.7.1" ),
            "SetVersionDetailStruct reads an old letter patch, a as 1" );
  UnitTest( [&] { return parsed( "5.0.6e" ); }, std::string( "5.0.6.5" ),
            "SetVersionDetailStruct reads an old letter patch, e as 5" );
  UnitTest( [&] { return parsed( "4.0.11c" ); }, std::string( "4.0.11.3" ),
            "SetVersionDetailStruct reads the letter patch of any version before 5.0.7" );
  UnitTest( [&] { return parsed( "5.0.7.2" ); }, std::string( "5.0.7.2" ),
            "SetVersionDetailStruct reads 5.0.7 on as four numbers" );
}
}  // namespace Pol::Testing
