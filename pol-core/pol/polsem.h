/** @file
 *
 * @par History
 */


#ifndef POLSEM_H
#define POLSEM_H

// define to debug PolLocks, log each lock entry
// #define POLLOCK_TRACE

#include <atomic>
#include <chrono>
#include <mutex>
#ifdef POLLOCK_TRACE
#include <source_location>
#endif


namespace Pol::Core
{
// Each of the two wakeups supports a single waiting thread: a wakeup ends one wait, so a second
// waiter would take wakeups meant for the first. scripts_thread() waits for the pulse,
// tasks_thread() sleeps in tasks_thread_sleep().
void send_pulse();
void wait_for_pulse( std::chrono::milliseconds max_wait );

void wake_tasks_thread();
void tasks_thread_sleep( std::chrono::milliseconds max_wait );

/// tid of the thread holding the world lock, 0 if free. Read unlocked by the stuck-thread
/// watchdog and the crash reports, hence atomic; relaxed, it orders nothing.
extern std::atomic<size_t> locker;

/// The mutex behind PolLock. Not recursive. Checks what std::mutex leaves undefined: locking it
/// again in the thread that holds it, and unlocking it in another.
class WorldMutex
{
public:
  void lock();
  bool try_lock_for( std::chrono::milliseconds max_wait );
  void unlock();

private:
  // Not a std::timed_mutex: MSVC builds that from a mutex and a condition variable, which makes
  // every lock slower, and only one caller needs a time limit.
  std::mutex mutex_;
};

/// Holds the world lock while in scope.
class PolLock : public std::unique_lock<WorldMutex>
{
public:
#ifdef POLLOCK_TRACE
  PolLock( std::source_location location = std::source_location::current() );
#else
  PolLock();
#endif

  /// Gives up after max_wait, so a diagnostic can read world state without hanging on the very
  /// deadlock it is reporting. Check owns_lock() before trusting what you read.
  ///
  /// A single attempt fails most of the time on a *healthy* shard, because the scripts thread
  /// holds the lock for a whole pass and releases it only between passes. A wait distinguishes
  /// "busy" from "wedged" instead of treating them alike.
  explicit PolLock( std::chrono::milliseconds max_wait );
};
}  // namespace Pol::Core

#endif  // POLSEM_H
