
#include "pol/testing/testenv.h"

#include "clib/threadhelp.h"
#include <chrono>
#include <future>
#include <latch>
#include <thread>
#include <vector>

namespace Pol::Testing
{
void dynthreadpool_test()
{
  threadhelp::DynTaskThreadPool pool{ "test" };

  UnitTest( [&]() { return pool.threadpoolsize(); }, 0u, "init" );
  UnitTest( [&]() { return pool.checked_push( [] { return true; } ).get(); }, true, "first work" );
  UnitTest( [&]() { return pool.threadpoolsize(); }, 1u, "pool size after first run" );
  UnitTest(
      [&]()
      {
        try
        {
          pool.checked_push( [] { throw std::exception(); } ).get();
        }
        catch ( std::exception& )
        {
          return true;
        }
        return false;
      },
      true, "exception in checked push" );
  UnitTest(
      [&]()
      {
        pool.push(
            []
            {
              INFO_PRINTLN( "throw" );
              throw std::exception();
            } );
        return true;
      },
      true, "exception in push" );
  UnitTest( [&]() { return pool.checked_push( [] { return true; } ).get(); }, true,
            "would block endless if worker died before" );

  // More jobs at once than there are different idle timeouts, so that every timeout is in use.
  UnitTest(
      []()
      {
        const size_t jobs = 12;
        threadhelp::DynTaskThreadPool busy_pool{ "test" };
        std::latch all_running( jobs );
        std::vector<std::future<bool>> results;
        for ( size_t i = 0; i < jobs; ++i )
          results.push_back(
              busy_pool.checked_push( [&all_running] { all_running.arrive_and_wait(); } ) );
        for ( auto& result : results )
          result.get();
        std::this_thread::sleep_for( std::chrono::milliseconds( 500 ) );
        return busy_pool.threadpoolsize();
      },
      12u, "workers stay for a while after their job" );
}

}  // namespace Pol::Testing
