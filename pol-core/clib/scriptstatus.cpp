/** @file
 *
 * @par History
 * - 2026/08/16 Nando: extracted from the scripts_thread_script* globals added 2005/09/16
 */

#include "clib/scriptstatus.h"

#include <cstring>

namespace Pol::Clib
{
ScriptStatus script_status;

void ScriptStatus::set_script( const std::string& name )
{
  std::lock_guard<std::mutex> guard( write_mutex_ );
  std::size_t len = name.size();
  if ( len >= NAME_SIZE )
    len = NAME_SIZE - 1;

  const unsigned seq = seq_.load( std::memory_order_relaxed );
  seq_.store( seq + 1, std::memory_order_relaxed );
  // Orders the odd count before the name's stores, so a reader that sees a new character also
  // sees the write in progress.
  std::atomic_thread_fence( std::memory_order_release );
  for ( std::size_t i = 0; i < len; ++i )
    name_[i].store( name[i], std::memory_order_relaxed );
  name_[len].store( '\0', std::memory_order_relaxed );
  seq_.store( seq + 2, std::memory_order_release );
}

bool ScriptStatus::read_name( char* out, std::size_t out_size ) const
{
  const unsigned before = seq_.load( std::memory_order_acquire );
  if ( before & 1 )
  {
    out[0] = '\0';
    return false;
  }

  std::size_t len = 0;
  while ( len + 1 < out_size && len < NAME_SIZE )
  {
    const char c = name_[len].load( std::memory_order_relaxed );
    if ( c == '\0' )
      break;
    out[len++] = c;
  }
  out[len] = '\0';

  // Orders the name's loads before the second read of the count.
  std::atomic_thread_fence( std::memory_order_acquire );
  if ( seq_.load( std::memory_order_relaxed ) != before )
  {
    out[0] = '\0';
    return false;
  }
  return true;
}

bool ScriptStatus::snapshot( std::string& name, unsigned& pc ) const
{
  pc = pc_.load( std::memory_order_relaxed );

  char buffer[NAME_SIZE];
  if ( !read_name( buffer, sizeof buffer ) )
  {
    // Distinct from an empty name, which means no script has run yet: a reader that cannot
    // tell those apart will read "no script" off a report and stop looking.
    name = "(unavailable)";
    return false;
  }
  name.assign( buffer );
  if ( name.empty() )
    name = "(none)";
  return true;
}

void ScriptStatus::snapshot_raw( char* name, std::size_t name_size, unsigned& pc ) const
{
  pc = pc_.load( std::memory_order_relaxed );

  if ( name_size == 0 )
    return;

  const char* fallback = nullptr;
  if ( !read_name( name, name_size ) )
    fallback = "(unavailable)";
  else if ( name[0] == '\0' )
    fallback = "(none)";
  if ( fallback == nullptr )
    return;

  std::size_t len = std::strlen( fallback );
  if ( len >= name_size )
    len = name_size - 1;
  std::memcpy( name, fallback, len );
  name[len] = '\0';
}

std::string ScriptStatus::script_name() const
{
  std::string name;
  unsigned pc;
  snapshot( name, pc );
  return name;
}
}  // namespace Pol::Clib
