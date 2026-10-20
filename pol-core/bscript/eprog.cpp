/** @file
 *
 * @par History
 */

#include "bscript/eprog.h"

#include <cstdio>
#include <fmt/format.h>
#include <fmt/ostream.h>
#include <iomanip>

#include "bscript/escriptv.h"
#include "bscript/fmodule.h"
#include "clib/refptr.h"
#include "clib/stlutil.h"
#include "clib/strutil.h"


namespace Pol::Bscript
{
EScriptProgram::EScriptProgram()
    : ref_counted(),
      nglobals( 0 ),
      expectedArgs( 0 ),
      haveProgram( false ),
      name( "" ),
      modules(),
      tokens(),
      symbols(),
      exported_functions(),
      version( 0 ),
      invocations( 0 ),
      instr_cycles( 0 ),
      pkg( nullptr ),
      instr(),
      debug_loaded( false ),
      globalvarnames(),
      blocks(),
      dbg_functions(),
      dbg_filenames(),
      dbg_filenum(),
      dbg_linenum(),
      dbg_ins_blocks(),
      dbg_ins_statementbegin()
{
  ++escript_program_count;

  // compiler only:
  EPDbgBlock block;
  block.parentblockidx = 0;
  block.parentvariables = 0;
  blocks.push_back( block );
}

EScriptProgram::~EScriptProgram()
{
  Clib::delete_all( modules );
  --escript_program_count;
}

std::string EScriptProgram::dbg_get_instruction( size_t atPC ) const
{
  return fmt::to_string( instr[atPC].token );
}

bool EScriptProgram::has_debug_info( unsigned PC )
{
  // read_dbg_file() tries the file once and remembers the outcome, so this is a lookup after
  // the first call.
  if ( read_dbg_file( true ) != 0 )
    return false;

  return PC < dbg_filenum.size() && PC < dbg_linenum.size() && PC < dbg_ins_blocks.size() &&
         dbg_filenum[PC] < dbg_filenames.size();
}

std::vector<const std::string*> EScriptProgram::local_var_names( unsigned PC, size_t count ) const
{
  if ( PC >= dbg_ins_blocks.size() )
    return {};

  std::vector<const std::string*> names( count, nullptr );
  unsigned block = dbg_ins_blocks[PC];
  // Locals are numbered across the whole frame, outermost block first. A block's own names start
  // after the `parentvariables` slots its enclosing blocks hold.
  for ( size_t left = count; left > 0; --left )
  {
    while ( block < blocks.size() && left <= blocks[block].parentvariables )
      block = blocks[block].parentblockidx;
    if ( block >= blocks.size() )
      break;
    const EPDbgBlock& progblock = blocks[block];
    size_t varidx = left - 1 - progblock.parentvariables;
    if ( varidx < progblock.localvarnames.size() )
      names[left - 1] = &progblock.localvarnames[varidx];
  }
  return names;
}

size_t EScriptProgram::sizeEstimate() const
{
  using namespace Clib;
  size_t size = sizeof( EScriptProgram );
  // memsize() of a container of strings already counts each string's capacity.
  size += memsize( globalvarnames ) + memsize( dbg_filenames ) + memsize( dbg_filenum ) +
          memsize( dbg_linenum ) + memsize( dbg_ins_blocks ) + memsize( dbg_ins_statementbegin ) +
          memsize( modules ) + memsize( instr );

  // The bulk of a compiled script, and memsize() cannot see it: both hold a raw buffer.
  size += tokens.allocated() + symbols.allocated();

  // A string or a vector nested inside an element is invisible to memsize() as well, so these
  // three say what one element costs.
  size += memsize( exported_functions,
                   []( const auto& f ) { return sizeof( f ) + f.name.capacity(); } );
  size += memsize( dbg_functions, []( const auto& f ) { return sizeof( f ) + f.name.capacity(); } );
  size +=
      memsize( blocks, []( const auto& b ) { return sizeof( b ) + memsize( b.localvarnames ); } );

  return size;
}

void EScriptProgram::dump( std::ostream& os )
{
  Token token;
  unsigned PC;
  if ( !exported_functions.empty() )
  {
    os << "Exported Functions:" << std::endl;
    os << "   PC  Args  Name" << std::endl;
    for ( auto& elem : exported_functions )
    {
      os << std::setw( 5 ) << elem.PC << std::setw( 6 ) << elem.nargs << "  " << elem.name
         << std::endl;
    }
  }
  unsigned nLines = tokens.length() / sizeof( StoredToken );
  for ( PC = 0; PC < nLines; PC++ )
  {
    if ( _readToken( token, PC ) )
    {
      return;
    }

    fmt::println( os, "{}: {}", PC, token );
    if ( token.id == INS_CASEJMP )
    {
      dump_casejmp( os, token );
    }
  }
}

void EScriptProgram::dump_casejmp( std::ostream& os, const Token& token )
{
  const unsigned char* dataptr = token.dataptr;
  for ( ;; )
  {
    unsigned short offset;
    std::memcpy( &offset, dataptr, sizeof( unsigned short ) );
    dataptr += 2;
    unsigned char type = *dataptr;
    dataptr += 1;
    if ( type == CASE_TYPE_LONG )
    {
      int lval;
      std::memcpy( &lval, dataptr, sizeof( int ) );
      dataptr += 4;
      os << "\t" << lval << ": @" << offset << std::endl;
    }
    else if ( type == CASE_TYPE_DEFAULT )
    {
      os << "\tdefault: @" << offset << std::endl;
      break;
    }
    else if ( type == CASE_TYPE_UNINIT )
    {
      os << "\t<uninit>: @" << offset << std::endl;
    }
    else if ( type == CASE_TYPE_BOOL )
    {
      os << "\t" << ( *dataptr ? "true" : "false" ) << ": @" << offset << std::endl;
      dataptr += 1;
    }
    else if ( type == CASE_TYPE_STRING )
    {
      const unsigned char len = *dataptr;
      dataptr += 1;
      const std::string label( reinterpret_cast<const char*>( dataptr ), len );
      os << "\t" << Clib::getencodedquotedstring( label ) << ": @" << offset << std::endl;
      dataptr += len;
    }
    else
    {
      // Its size is unknown, so the entries after it can not be found.
      os << "\tunknown label type " << static_cast<int>( type ) << ": @" << offset << std::endl;
      break;
    }
  }
}
}  // namespace Pol::Bscript
