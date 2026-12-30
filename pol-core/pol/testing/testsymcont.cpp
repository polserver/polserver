/** @file
 *
 * @par History
 */

#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>

#include "bscript/StoredToken.h"
#include "bscript/eprog.h"
#include "bscript/filefmt.h"
#include "bscript/symcont.h"
#include "clib/refptr.h"
#include "pol/testing/testenv.h"

namespace Pol::Testing
{
using namespace Bscript;

namespace
{
const std::string testdir = unittest_path( "symcont" );

// A section in an .ecl is a 32-bit length followed by that many bytes.
void put_section( std::string& out, unsigned len, const std::string& body )
{
  out.append( reinterpret_cast<const char*>( &len ), sizeof len );
  out += body;
}

std::string write_file( const std::string& name, const std::string& bytes )
{
  const std::string path = testdir + "/" + name;
  std::ofstream ofs( path, std::ios::binary );
  ofs << bytes;
  return path;
}

// Reads a valid section, then a bad one into the same container, the way a second section of the
// same type in a corrupt .ecl reaches it. The bad read has to throw and leave the first section's
// bytes in place; the container still owns them and frees them once.
struct SecondRead
{
  bool threw = false;
  unsigned length = 0;
  unsigned allocated = 0;
  bool bytes_kept = false;
};

SecondRead read_twice( const std::string& name, unsigned bad_len, const std::string& bad_body )
{
  std::string bytes;
  put_section( bytes, 4, "abcd" );
  put_section( bytes, bad_len, bad_body );
  const std::string path = write_file( name, bytes );

  SecondRead res;
  FILE* fp = fopen( path.c_str(), "rb" );
  if ( !fp )
    return res;
  SymbolContainer sc;
  sc.read( fp );
  try
  {
    sc.read( fp );
  }
  catch ( const std::runtime_error& )
  {
    res.threw = true;
  }
  fclose( fp );
  res.length = sc.length();
  res.allocated = sc.allocated();
  // only look at the bytes the container still claims to own
  res.bytes_kept = res.length == 4 && std::memcmp( sc.array(), "abcd", 4 ) == 0;
  return res;
}

void test_good_section()
{
  std::string bytes;
  put_section( bytes, 4, "abcd" );
  const std::string path = write_file( "good.bin", bytes );
  UnitTest(
      [&]()
      {
        FILE* fp = fopen( path.c_str(), "rb" );
        if ( !fp )
          return std::string( "could not open" );
        SymbolContainer sc;
        sc.read( fp );
        fclose( fp );
        return std::string( sc.array(), sc.length() );
      },
      std::string( "abcd" ), "a section is read whole" );
}

void test_zero_length()
{
  // realloc( s, 0 ) frees s and returns null, which left s dangling for the destructor
  const SecondRead res = read_twice( "zero.bin", 0, "" );
  UnitTest( [&]() { return res.threw; }, true, "a zero-length section is refused" );
  UnitTest( [&]() { return res.length; }, 4u, "a zero-length section keeps the length" );
  UnitTest( [&]() { return res.allocated; }, 4u, "a zero-length section keeps the buffer" );
  UnitTest( [&]() { return res.bytes_kept; }, true, "a zero-length section keeps the bytes" );
}

void test_length_past_end()
{
  const SecondRead res = read_twice( "pastend.bin", 1000, "wxyz" );
  UnitTest( [&]() { return res.threw; }, true, "a section longer than the file is refused" );
  UnitTest( [&]() { return res.length; }, 4u, "a section longer than the file keeps the length" );
  UnitTest( [&]() { return res.bytes_kept; }, true,
            "a section longer than the file keeps the bytes" );
}

template <typename T>
void put_struct( std::string& out, const T& value )
{
  out.append( reinterpret_cast<const char*>( &value ), sizeof value );
}

// An .ecl cut off after its code section has no symbols, so the first token that refers to one
// throws after the loader has closed the file. A second fclose() there aborts with glibc.
void test_program_without_symbols()
{
  std::string code;
  put_struct( code, StoredToken( 0, TOK_LONG, TYP_OPERAND, 1 ) );

  std::string bytes;
  put_struct( bytes,
              BSCRIPT_FILE_HDR{
                  { BSCRIPT_FILE_MAGIC0, BSCRIPT_FILE_MAGIC1 }, ESCRIPT_FILE_VER_CURRENT, 0 } );
  put_struct( bytes, BSCRIPT_SECTION_HDR{ BSCRIPT_SECTION_CODE, 0 } );
  put_section( bytes, static_cast<unsigned>( code.size() ), code );
  const std::string path = write_file( "nosymbols.ecl", bytes );
  UnitTest(
      [&]()
      {
        ref_ptr<EScriptProgram> prog( new EScriptProgram );
        return prog->read( path.c_str() );
      },
      -1, "a program without its symbol section fails to load" );
}
}  // namespace

void symcont_test()
{
  UnitTestDir dir( testdir );
  test_good_section();
  test_zero_length();
  test_length_past_end();
  test_program_without_symbols();
}
}  // namespace Pol::Testing
