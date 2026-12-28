/** @file
 *
 * @par History
 */


#ifndef BSCRIPT_RUNTIMECLOCK_H
#define BSCRIPT_RUNTIMECLOCK_H

#include <atomic>
#include <chrono>

#include "bscript/escriptv.h"
#include "clib/rawtypes.h"


namespace Pol::Bscript
{
/**
 * How long one executor has been running its own instructions, and how many were run in that time.
 *
 * Only advances while a Turn is open, so the turns of other scripts and the time a script sleeps
 * are left out. A script the core runs to completion inside a turn is part of that turn.
 *
 * Off until start(), because reading the time twice per turn is not free and a turn can be as
 * short as one instruction.
 */
class RunTimeClock
{
public:
  class Turn;

  // Counts from this moment on, also when called in the middle of a turn.
  void start()
  {
    if ( started_ )
      return;
    started_ = true;
    if ( in_turn_ )
      mark();
  }
  bool started() const { return started_; }

  u64 time_ns() const { return counting() ? time_ns_ + ns_since( turn_start_ ) : time_ns_; }
  u64 instructions() const
  {
    return counting() ? instructions_ + total_instructions() - turn_instructions_ : instructions_;
  }

private:
  using Clock = std::chrono::steady_clock;

  static u64 total_instructions() { return escript_instr_cycles.load( std::memory_order_relaxed ); }
  static u64 ns_since( Clock::time_point start )
  {
    return static_cast<u64>(
        std::chrono::duration_cast<std::chrono::nanoseconds>( Clock::now() - start ).count() );
  }
  bool counting() const { return started_ && in_turn_; }
  void mark()
  {
    turn_instructions_ = total_instructions();
    turn_start_ = Clock::now();
  }

  void open_turn()
  {
    in_turn_ = true;
    if ( started_ )
      mark();
  }
  void close_turn()
  {
    if ( started_ )
    {
      time_ns_ += ns_since( turn_start_ );
      instructions_ += total_instructions() - turn_instructions_;
    }
    in_turn_ = false;
  }

  bool started_ = false;
  bool in_turn_ = false;
  u64 time_ns_ = 0;
  u64 instructions_ = 0;
  u64 turn_instructions_ = 0;
  Clock::time_point turn_start_{};
};

/// Put around every loop that runs an executor's instructions.
class RunTimeClock::Turn
{
public:
  // An exported function can be called on an executor that is already running. The outer turn
  // covers that call, and counting it again would double its time.
  explicit Turn( RunTimeClock& clock ) : clock_( clock.in_turn_ ? nullptr : &clock )
  {
    if ( clock_ != nullptr )
      clock_->open_turn();
  }
  ~Turn()
  {
    if ( clock_ != nullptr )
      clock_->close_turn();
  }
  Turn( const Turn& ) = delete;
  Turn& operator=( const Turn& ) = delete;

private:
  RunTimeClock* clock_;
};
}  // namespace Pol::Bscript

#endif
