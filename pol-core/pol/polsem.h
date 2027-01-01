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
void wait_for_pulse( unsigned int millis );

void wake_tasks_thread();
void tasks_thread_sleep( unsigned int millis );

/// tid of the thread holding the world lock, 0 if free. Read unlocked by the stuck-thread
/// watchdog and the crash reports, hence atomic; relaxed, it orders nothing.
extern std::atomic<size_t> locker;

/// Holds the world lock while in scope. Not recursive. Checks what std::mutex leaves undefined:
/// locking it again in the thread that holds it, and unlocking it in another.
class PolLock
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

  ~PolLock();

  void lock();
  void unlock();
  bool owns_lock() const { return lock_.owns_lock(); }

private:
  bool try_lock();

  std::unique_lock<std::mutex> lock_;
};
}  // namespace Pol::Core

#endif  // POLSEM_H
