/** @file
 *
 * @par History
 */


#include "pol/polsem.h"

#include <chrono>
#include <condition_variable>
#include <mutex>

#ifdef POLLOCK_TRACE
#include "clib/logfacility.h"
#endif
#include "clib/passert.h"
#include "clib/threadhelp.h"
#include "clib/tracebuf.h"


namespace Pol::Core
{
std::atomic<size_t> locker;

namespace
{
size_t read_locker()
{
  return locker.load( std::memory_order_relaxed );
}
void set_locker( size_t tid )
{
  locker.store( tid, std::memory_order_relaxed );
}

// Wakes one waiting thread. A wakeup sent while the thread is not waiting is kept and ends its
// next wait: the thread releases PolLock before it waits, and a condition variable alone does not
// remember a notify sent in between.
class Wakeup
{
public:
  void notify()
  {
    {
      std::lock_guard<std::mutex> lock( mutex_ );
      pending_ = true;
    }
    notifier_.notify_one();
  }

  void wait_for( std::chrono::milliseconds max_wait )
  {
    std::unique_lock<std::mutex> lock( mutex_ );
    notifier_.wait_for( lock, max_wait, [this] { return pending_; } );
    pending_ = false;
  }

private:
  std::mutex mutex_;
  std::condition_variable notifier_;
  bool pending_ = false;
};

WorldMutex& world_mutex()
{
  static constinit WorldMutex mutex;
  return mutex;
}
#ifdef POLLOCK_TRACE
// Logs before the lock is taken, so that a thread stuck in it can be found.
WorldMutex& traced_world_mutex( const std::source_location& location )
{
  INFO_PRINTLN( "lock {} {}", location.file_name(), location.line() );
  return world_mutex();
}
#endif
Wakeup& scripts_wakeup()
{
  static Wakeup wakeup;
  return wakeup;
}
Wakeup& tasks_wakeup()
{
  static Wakeup wakeup;
  return wakeup;
}
}  // namespace

void WorldMutex::lock()
{
  size_t tid = threadhelp::thread_pid();
  // Checked before locking: a second lock() by the owner is undefined behaviour.
  passert_always( read_locker() != tid );
  mutex_.lock();
  passert_always( read_locker() == 0 );
  set_locker( tid );
}

bool WorldMutex::try_lock_for( std::chrono::milliseconds max_wait )
{
  size_t tid = threadhelp::thread_pid();
  // try_lock() by the owner is undefined behaviour too.
  if ( read_locker() == tid )
    return false;
  const auto deadline = std::chrono::steady_clock::now() + max_wait;
  while ( !mutex_.try_lock() )
  {
    if ( std::chrono::steady_clock::now() >= deadline )
      return false;
    threadhelp::thread_sleep_ms( 10 );
  }
  passert_always( read_locker() == 0 );
  set_locker( tid );
  return true;
}

void WorldMutex::unlock()
{
  size_t tid = threadhelp::thread_pid();
  passert_always( read_locker() == tid );
  set_locker( 0 );
  mutex_.unlock();
}

#ifdef POLLOCK_TRACE
PolLock::PolLock( std::source_location location ) : unique_lock( traced_world_mutex( location ) )
{
}
#else
PolLock::PolLock() : unique_lock( world_mutex() ) {}
#endif

PolLock::PolLock( std::chrono::milliseconds max_wait ) : unique_lock( world_mutex(), max_wait ) {}

void send_pulse()
{
  TRACEBUF_ADDELEM( "Pulse", 1 );
  scripts_wakeup().notify();
}

void wait_for_pulse( std::chrono::milliseconds max_wait )
{
  scripts_wakeup().wait_for( max_wait );
}

void wake_tasks_thread()
{
  tasks_wakeup().notify();
}

void tasks_thread_sleep( std::chrono::milliseconds max_wait )
{
  tasks_wakeup().wait_for( max_wait );
}
}  // namespace Pol::Core
