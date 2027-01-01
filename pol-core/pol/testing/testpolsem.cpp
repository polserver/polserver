/** @file
 *
 * @par History
 */

#include <chrono>
#include <exception>
#include <string>
#include <thread>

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

  UnitTest(
      []()
      {
        std::thread sender(
            []
            {
              std::this_thread::sleep_for( std::chrono::milliseconds( 50 ) );
              Core::send_pulse();
            } );
        const auto elapsed = elapsed_ms( [] { Core::wait_for_pulse( 5000 ); } );
        sender.join();
        return elapsed < 2500;
      },
      true, "a pulse from another thread ends a running wait" );
}

// PolLock is not recursive. A nested one has to fail before it touches the mutex, so that the
// outer lock stays valid.
void polsem_lock_test()
{
  auto free_for_other_thread = []()
  {
    bool locked = false;
    std::thread( [&locked] { locked = Core::PolLockTry().locked(); } ).join();
    return locked;
  };

  UnitTest(
      []()
      {
        PassertThrows guard;
        Core::PolLock outer;
        try
        {
          Core::PolLock nested;
        }
        catch ( const std::exception& ex )
        {
          return std::string( ex.what() ).starts_with( "Assertion Failed: " );
        }
        return false;
      },
      true, "a nested PolLock fails an assertion" );
  UnitTest( free_for_other_thread, true, "the lock is free after a nested PolLock failed" );

  UnitTest(
      []()
      {
        Core::PolLock lock;
        return Core::PolLockTry().locked();
      },
      false, "PolLockTry fails for the thread that holds the lock" );
  UnitTest(
      [&]()
      {
        Core::PolLock lock;
        return free_for_other_thread();
      },
      false, "PolLockTry fails while another thread holds the lock" );
  UnitTest( free_for_other_thread, true, "PolLockTry gets a free lock" );
}
}  // namespace Pol::Testing
