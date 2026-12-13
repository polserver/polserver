/** @file
 *
 * @par History
 * - 2006/10/06 Shinigami: malloc.h -> stdlib.h
 */


#include "bscript/symcont.h"

#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>

#include "clib/strutil.h"


namespace Pol::Bscript
{
SymbolContainer::SymbolContainer() : s( nullptr ), usedLen( 0 ), allocLen( 0 ) {}

SymbolContainer::~SymbolContainer()
{
  if ( s )
    free( s );
  s = nullptr;
}

void SymbolContainer::read( FILE* fp )
{
  unsigned len;
  if ( fread( &len, sizeof len, 1, fp ) != 1 )
    throw std::runtime_error( "failed to read in SymbolContainer::read()." );
  // Check the length before realloc(): realloc( s, 0 ) frees s and returns null, and a length
  // past the end of the file would allocate memory the read can never fill.
  const long pos = ftell( fp );
  if ( pos < 0 || fseek( fp, 0, SEEK_END ) != 0 )
    throw std::runtime_error( "failed to read in SymbolContainer::read()." );
  const long end = ftell( fp );
  if ( end < 0 || fseek( fp, pos, SEEK_SET ) != 0 )
    throw std::runtime_error( "failed to read in SymbolContainer::read()." );
  if ( len == 0 || len > static_cast<unsigned long>( end - pos ) )
    throw std::runtime_error( "bad section length in SymbolContainer::read()." );
  char* new_s = (char*)realloc( s, len );
  if ( !new_s )
    throw std::runtime_error( "allocation failure in SymbolContainer::read()." );
  s = new_s;
  usedLen = allocLen = len;
  if ( fread( s, len, 1, fp ) != 1 )
    throw std::runtime_error( "failed to read in SymbolContainer::read()." );
}

void StoredTokenContainer::atGet1( unsigned position, StoredToken& sToken ) const
{
  if ( position >= count() )
    throw std::runtime_error( "Retrieving token at invalid position " + Clib::tostring( position ) +
                              ", range is 0.." + Clib::tostring( count() - 1 ) );

  char* src = s + position * sizeof( StoredToken );
  StoredToken* st = (StoredToken*)src;

  sToken = *st;
}

}  // namespace Pol::Bscript
