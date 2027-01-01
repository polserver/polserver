/** @file
 *
 * @par History
 */


#include "pol/polsem.h"

#include <chrono>
#include <condition_variable>
#include <mutex>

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

  void wait_for( unsigned int millis )
  {
    std::unique_lock<std::mutex> lock( mutex_ );
    notifier_.wait_for( lock, std::chrono::milliseconds( millis ), [this] { return pending_; } );
    pending_ = false;
  }

private:
  std::mutex mutex_;
  std::condition_variable notifier_;
  bool pending_ = false;
};

// These are never destroyed: exit() can run while other threads still use them, and destroying a
// condition variable that has a waiter can block.
std::mutex& world_mutex()
{
  static auto& mutex = *new std::mutex;
  return mutex;
}
Wakeup& scripts_wakeup()
{
  static auto& wakeup = *new Wakeup;
  return wakeup;
}
Wakeup& tasks_wakeup()
{
  static auto& wakeup = *new Wakeup;
  return wakeup;
}
}  // namespace

void polsem_lock()
{
  size_t tid = threadhelp::thread_pid();
  // Checked before locking: a second lock() by the owner is undefined behaviour.
  passert_always( read_locker() != tid );
  world_mutex().lock();
  passert_always( read_locker() == 0 );
  set_locker( tid );
}

bool polsem_trylock()
{
  size_t tid = threadhelp::thread_pid();
  // try_lock() by the owner is undefined behaviour too.
  if ( read_locker() == tid || !world_mutex().try_lock() )
    return false;
  passert_always( read_locker() == 0 );
  set_locker( tid );
  return true;
}

void polsem_unlock()
{
  size_t tid = threadhelp::thread_pid();
  passert_always( read_locker() == tid );
  set_locker( 0 );
  world_mutex().unlock();
}

PolLockTry::PolLockTry( unsigned max_wait_ms ) : locked_( polsem_trylock() )
{
  // Poll rather than wait on the lock itself: the point of this class is that it has an
  // upper bound even when the holder never lets go.
  const unsigned interval_ms = 10;
  for ( unsigned waited = 0; !locked_ && waited < max_wait_ms; waited += interval_ms )
  {
    threadhelp::thread_sleep_ms( interval_ms );
    locked_ = polsem_trylock();
  }
}

void send_pulse()
{
  TRACEBUF_ADDELEM( "Pulse", 1 );
  scripts_wakeup().notify();
}

void wait_for_pulse( unsigned int millis )
{
  scripts_wakeup().wait_for( millis );
}

void wake_tasks_thread()
{
  tasks_wakeup().notify();
}

void tasks_thread_sleep( unsigned int millis )
{
  tasks_wakeup().wait_for( millis );
}
}  // namespace Pol::Core
