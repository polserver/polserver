/** @file
 *
 * @par History
 */


#ifndef POL_TESTENV_H
#define POL_TESTENV_H

#include "clib/logfacility.h"

#include <string>

namespace Pol
{
namespace Testing
{
class UnitTest
{
public:
  template <typename F, typename T>
  UnitTest( F f, T res, const std::string& msg )
  {
    auto r = f();
    if ( r == res )
    {
      INFO_PRINTLN( "    {}", msg );
      UnitTest::inc_successes();
    }
    else
    {
      UnitTest::inc_failures();
      UnitTest::report_failure( msg, fmt::format( "{}", r ), fmt::format( "{}", res ) );
    }
  }
  // Printed the way the shard tests print theirs: red, and starting with "failed:", so one
  // grep finds a failure in either suite's log.
  static void report_failure( const std::string& msg, const std::string& got,
                              const std::string& expected );
  static void inc_failures() { ++UnitTest::failures; }
  static void inc_successes() { ++UnitTest::successes; }
  static void display_test_results()
  {
    INFO_PRINTLN(
        "##############\n"
        "Successes: {}\n"
        "Failures:  {}\n"
        "##############",
        UnitTest::successes, UnitTest::failures );
  }

  static bool result() { return UnitTest::failures == 0; }

private:
  static unsigned int failures;
  static unsigned int successes;
};

// A unit test that needs real files works in unittest_temp/<test name>, under the working
// directory the test suite is started in. One base directory for all of them, so that a run
// which dies before its cleanup leaves everything it wrote in one recognisable place.
std::string unittest_path( const std::string& testname );

// Creates that directory empty and removes it again, whatever the test does in between.
class UnitTestDir
{
public:
  explicit UnitTestDir( std::string path );
  ~UnitTestDir();
  UnitTestDir( const UnitTestDir& ) = delete;
  UnitTestDir& operator=( const UnitTestDir& ) = delete;

  const std::string& path() const { return _path; }

private:
  std::string _path;
};

// Makes a failed assertion throw while it is in scope. The test shard runs with the abort and
// shutdown switches on: abort ends the process, and shutdown signals the server to exit, which
// leaves the rest of the run waiting on a shutdown that never completes.
class PassertThrows
{
public:
  PassertThrows();
  ~PassertThrows();
  PassertThrows( const PassertThrows& ) = delete;
  PassertThrows& operator=( const PassertThrows& ) = delete;

private:
  bool _abort;
  bool _shutdown;
};

void test_splitnamevalue();
void test_convertquotedstring();
void test_sanitizeUnicodeWithIso();
void test_encodingconversions();

void skilladv_test();
void dynprops_test();
void dummy();
void packet_test();

void vector2d_test();
void vector3d_test();
void pos2d_test();
void pos3d_test();
void pos4d_test();
void range2d_test();
void range3d_test();

void test_curlfeatures();

void decay_test();
void location_test();
void zone_bookkeeping_test();
void place_at_test();
void boat_load_test();
void container_slot_test();
void storage_print_test();
void save_parallel_test();
void save_parallel_failure_test();
void clamp_test();
void cfg_value_test();
void cprop_dict_key_test();
void clientversion_test();
void weapondesc_test();
void combat_test();
void customhouse_stair_test();
void proplist_test();
void deferred_insertion_test();
void crypt_test();
void network_test();
void webscript_test();
void maptile_geometry_test();
void mapsize_validation_test();
void uoextension_test();
void caseinsensitive_compare_test();
void resolve_test();
void ipmatch_test();
void execution_error_format_test();
void benchmark_stats_test();
void www_test();
void clibmisc_test();
void clibutil_test();
void cfgfile_test();
void equip_colors_test();
void uop_test();
void tokens_test();
void symcont_test();
void dynthreadpool_test();
void polsem_wakeup_test();
void polsem_lock_test();
}  // namespace Testing
}  // namespace Pol
#endif
