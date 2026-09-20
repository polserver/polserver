/** @file
 *
 * @par History
 */

#include <chrono>

#include "pol/polsem.h"
#include "pol/testing/testenv.h"

namespace Pol::Testing
{
namespace
{
template <typename F>
long long elapsed_ms( F f )
{
  const auto start = std::chrono::steady_clock::now();
  f();
  return std::chrono::duration_cast<std::chrono::milliseconds>( std::chrono::steady_clock::now() -
                                                                start )
      .count();
}
}  // namespace

// The scripts and tasks threads release PolLock before they wait. A wakeup sent in between has no
// waiter yet and must end the next wait at once. No other thread uses these signals while the unit
// tests run.
void polsem_wakeup_test()
{
  // leave no wakeup pending from startup
  Core::wait_for_pulse( 1 );
  Core::tasks_thread_sleep( 1 );

  Core::send_pulse();
  UnitTest( [&]() { return elapsed_ms( [] { Core::wait_for_pulse( 2000 ); } ) < 1000; }, true,
            "a pulse sent before the wait ends it" );
  UnitTest( [&]() { return elapsed_ms( [] { Core::wait_for_pulse( 200 ); } ) >= 100; }, true,
            "a pulse ends only one wait" );

  Core::wake_tasks_thread();
  UnitTest( [&]() { return elapsed_ms( [] { Core::tasks_thread_sleep( 2000 ); } ) < 1000; }, true,
            "a tasks wakeup sent before the wait ends it" );
  UnitTest( [&]() { return elapsed_ms( [] { Core::tasks_thread_sleep( 200 ); } ) >= 100; }, true,
            "a tasks wakeup ends only one wait" );
}
}  // namespace Pol::Testing
