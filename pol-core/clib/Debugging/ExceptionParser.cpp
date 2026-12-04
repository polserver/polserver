#include "clib/Debugging/ExceptionParser.h"

#include "clib/Program/ProgramConfig.h"
#include "clib/logfacility.h"
#include "clib/scriptstatus.h"
#include "clib/stlutil.h"
#include "clib/threadhelp.h"
#include <pol_global_config.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string_view>
#include <thread>

#ifndef WINDOWS
#include <cxxabi.h>
#include <sys/mman.h>
#include <unistd.h>
#else
#include "clib/Header_Windows.h"
#include <io.h>
#include <shlwapi.h>
#endif

#include <boost/stacktrace.hpp>


namespace Pol::Clib
{
using namespace std;

///////////////////////////////////////////////////////////////////////////////

std::atomic<const std::atomic<size_t>*> ExceptionParser::m_worldLockOwner{ nullptr };
std::string ExceptionParser::m_programStart = Pol::Clib::Logging::LogSink::getTimeStamp();

///////////////////////////////////////////////////////////////////////////////

namespace
{
///////////////////////////////////////////////////////////////////////////////
// Signal-safe output.
//
// A crash handler may run with the heap corrupted, or with the fault taken inside the
// allocator or inside stdio itself, and those are the crashes where the report matters most.
// printf takes a lock and can allocate, so it hangs or faults again before saying anything.
// Everything here writes bytes straight to the descriptor and allocates nothing.

const int CRASH_REPORT_FD =
#if defined( _WIN32 )
    1;  // stdout, matching where the rest of the report has always gone
#else
    STDOUT_FILENO;
#endif

void raw_write( const char* data, size_t len )
{
  while ( len > 0 )
  {
#if defined( _WIN32 )
    const int written = _write( CRASH_REPORT_FD, data, static_cast<unsigned>( len ) );
#else
    const ssize_t written = write( CRASH_REPORT_FD, data, len );
#endif
    if ( written <= 0 )
    {
      if ( written < 0 && errno == EINTR )
        continue;
      return;  // nothing useful to do about it from here
    }
    data += written;
    len -= static_cast<size_t>( written );
  }
}

void raw_write( const char* text )
{
  if ( text != nullptr )
    raw_write( text, std::strlen( text ) );
}

void raw_write_dec( size_t value )
{
  char buffer[24];
  char* p = buffer + sizeof buffer;
  do
  {
    *--p = static_cast<char>( '0' + value % 10 );
    value /= 10;
  } while ( value != 0 );
  raw_write( p, static_cast<size_t>( buffer + sizeof buffer - p ) );
}

// Only the POSIX handler reports a fault address or a signal code, so these live behind the
// same guard rather than sitting unused in every other build.
#if !defined( _WIN32 ) && !defined( __APPLE__ )
void raw_write_int( long value )
{
  if ( value < 0 )
  {
    raw_write( "-", 1 );
    // Negated as unsigned so the most negative value does not overflow on the way.
    raw_write_dec( 0 - static_cast<unsigned long>( value ) );
    return;
  }
  raw_write_dec( static_cast<size_t>( value ) );
}

void raw_write_hex( uintptr_t value )
{
  char buffer[2 + 2 * sizeof value];
  char* p = buffer + sizeof buffer;
  do
  {
    *--p = "0123456789abcdef"[value & 0xF];
    value >>= 4;
  } while ( value != 0 );
  *--p = 'x';
  *--p = '0';
  raw_write( p, static_cast<size_t>( buffer + sizeof buffer - p ) );
}
#endif

/// A line of the report rendered in ordinary context, so the handler only copies bytes out.
class PreRendered
{
public:
  void set( const std::string& value )
  {
    size_t len = value.size();
    if ( len >= sizeof text_ )
      len = sizeof text_ - 1;
    std::memcpy( text_, value.data(), len );
    text_[len] = '\0';
  }
  const char* text() const { return text_; }

private:
  // A crash between the handlers being armed and the pre-render says so rather than nothing.
  char text_[256] = "(unknown)";
};

PreRendered g_program_name;
PreRendered g_program_start;
PreRendered g_compiler;
PreRendered g_build_datetime;
PreRendered g_build_target;

///////////////////////////////////////////////////////////////////////////////

// The numbers are the ones a Linux shard reports; they are not all the same on every
// platform, but this table is only ever fed a signal this process handled.
struct SignalNames
{
  int number;
  const char* name;
  const char* description;
};

const SignalNames SIGNAL_NAMES[] = {
    { 1, "SIGHUP", "hangup detected on controlling terminal or death of controlling process" },
    { 2, "SIGINT", "interrupt from keyboard" },
    { 3, "SIGQUIT", "quit from keyboard" },
    { 4, "SIGILL", "illegal Instruction" },
    { 6, "SIGABRT", "abort signal from abort()" },
    { 8, "SIGFPE", "floating point exception" },
    { 9, "SIGKILL", "kill signal" },
    { 10, "SIGBUS", "bus error" },
    { 11, "SIGSEGV", "invalid memory reference" },
    { 12, "SIGSYS", "bad argument to system call" },
    { 13, "SIGPIPE", "broken pipe: write to pipe with no readers" },
    { 14, "SIGALRM", "timer signal from alarm()" },
    { 15, "SIGTERM", "termination signal" },
    { 16, "SIGUSR1", "user-defined signal 1" },
    { 17, "SIGUSR2", "user-defined signal 2" },
    { 18, "SIGCONT", "continue signal from tty" },
    { 19, "SIGSTOP", "stop signal from tty" },
    { 20, "SIGTSTP", "stop signal from user (keyboard)" },
    { 30, "SIGUSR1", "user-defined signal 1" },
    { 31, "SIGUSR2", "user-defined signal 2" },
};

/// Both halves come from static storage, so a signal handler can print them as they are.
const SignalNames& describeSignal( int signal )
{
  static const SignalNames unknown{ 0, "unsupported signal", "unsupported signal occurred" };
  for ( const auto& entry : SIGNAL_NAMES )
  {
    if ( entry.number == signal )
      return entry;
  }
  return unknown;
}

void getSignalDescription( int signal, string& signalName, string& signalDescription )
{
  const SignalNames& entry = describeSignal( signal );
  signalName = entry.name;
  signalDescription = entry.description;
}

#if !defined( _WIN32 ) && !defined( __APPLE__ )
void logExceptionSignal( int signal )
{
  const SignalNames& entry = describeSignal( signal );
  raw_write( "Signal \"" );
  raw_write( entry.name );
  raw_write( "\"(" );
  raw_write_dec( static_cast<size_t>( signal ) );
  raw_write( ": " );
  raw_write( entry.description );
  raw_write( ") detected.\n" );
}
#endif

string getCompilerVersion()
{
#ifdef LINUX
  char result[256];
#ifdef __clang__
  snprintf( result, arsize( result ), "clang %d.%d.%d", __clang_major__, __clang_minor__,
            __clang_patchlevel__ );
#else
  snprintf( result, arsize( result ), "gcc %d.%d.%d", __GNUC__, __GNUC_MINOR__,
            __GNUC_PATCHLEVEL__ );
#endif
#endif
#ifdef WINDOWS
  string result;
  switch ( _MSC_VER )
  {
  case 1900:
    result = "MSVC++ 14.0 (Visual Studio 2015)";
    break;
  case 1800:
    result = "MSVC++ 12.0 (Visual Studio 2013)";
    break;
  case 1700:
    result = "MSVC++ 11.0 (Visual Studio 2012)";
    break;
  case 1600:
    result = "MSVC++ 10.0 (Visual Studio 2010)";
    break;
  case 1500:
    result = "MSVC++ 9.0 (Visual Studio 2008)";
    break;
  case 1400:
    result = "MSVC++ 8.0 (Visual Studio 2005)";
    break;
  case 1310:
    result = "MSVC++ 7.1 (Visual Studio 2003)";
    break;
  case 1300:
    result = "MSVC++ 7.0";
    break;
  case 1200:
    result = "MSVC++ 6.0";
    break;
  case 1100:
    result = "MSVC++ 5.0";
    break;
  default:
#if ( _MSC_VER > 1800 )
    result = "MSVC++ newer than version 12.0";
#elif ( _MSC_VER < 1100 )
    result = "MSVC++ older than version 5.0";
#else
    result = "MSVC++ (some unsupported version)";
#endif
    break;
  }
#endif

  return result;
}
}  // namespace

namespace
{
// The script this thread was last known to be running, for a report to print beside its
// native trace. Taken with the non-blocking snapshot: a report that waits on a lock held by
// the very thread it describes has traded the report for a hang.
//
// "Last" is meant literally -- nothing clears the value when a script finishes, so this can
// name a script the thread has already moved on from. Labelled accordingly, matching the
// minidump and the watchdog dump.
std::string last_script_line()
{
  std::string name;
  unsigned pc;
  Clib::script_status.snapshot( name, pc );
  return fmt::format( "Last Script: {} PC: {}", name, pc );
}
}  // namespace

void ExceptionParser::registerWorldLockOwner( const std::atomic<size_t>* owner )
{
  m_worldLockOwner.store( owner, std::memory_order_relaxed );
}

void ExceptionParser::handleExceptionSignal( int signal )
{
  switch ( signal )
  {
  case SIGILL:
  case SIGFPE:
  case SIGSEGV:
#if defined( SIGBUS )
  case SIGBUS:
#endif
  case SIGTERM:
  case SIGABRT:
  {
    /**
     * inform the user about the program abort
     */
    // Everything down to the stack trace is emitted with write(2) from static or stack storage.
    // That walk symbolizes and allocates, and the crashes where the report matters most -- a
    // corrupted heap, a fault taken inside the allocator -- are exactly the ones where stdio
    // and the allocator hang or fault again. Printing the header first, as this already did,
    // is only worth anything if the printing itself cannot be what dies.
    //
    // Which thread died is the first thing anyone reading this needs, and the trace alone
    // rarely says: the top frames are usually library code shared by every thread. Name comes
    // from the per-thread buffer, so no lock is taken here. SIGSEGV and SIGABRT are both
    // delivered to the thread that caused them, so this is the faulting thread and not a
    // bystander.
    raw_write(
        "########################################################################################"
        "\n" );
    raw_write(
        "POL will exit now. Please, post the following to the forum: "
        "http://forums.polserver.com/.\n" );

    raw_write( "Thread: " );
    raw_write( threadhelp::current_thread_name() );
    raw_write( " (" );
    raw_write_dec( threadhelp::thread_pid() );
    raw_write( ")\n" );

    char script_name[128];
    unsigned script_pc = 0;
    script_status.snapshot_raw( script_name, sizeof script_name, script_pc );
    raw_write( "Last Script: " );
    raw_write( script_name );
    raw_write( " PC: " );
    raw_write_dec( script_pc );
    raw_write( "\n" );

    const std::atomic<size_t>* owner_slot = m_worldLockOwner.load( std::memory_order_relaxed );
    if ( owner_slot != nullptr )
    {
      const size_t owner = owner_slot->load( std::memory_order_relaxed );
      if ( owner != 0 )
      {
        raw_write( "World lock held by tid: " );
        raw_write_dec( owner );
        raw_write( "\n" );
      }
      else
        raw_write( "World lock: free\n" );
    }

    raw_write( "Executable: " );
    raw_write( g_program_name.text() );
    raw_write( "\nStart time: " );
    raw_write( g_program_start.text() );
    // time() is one of the few clock calls a handler may make; rendering it as a date is not.
    raw_write( "\nCurrent time (seconds since the epoch): " );
    raw_write_dec( static_cast<size_t>( std::time( nullptr ) ) );
    raw_write( "\nCompiler: " );
    raw_write( g_compiler.text() );
    raw_write( "\nCompile time: " );
    raw_write( g_build_datetime.text() );
    raw_write( "\nBuild target: " );
    raw_write( g_build_target.text() );
    raw_write( "\nBuild revision: " POL_VERSION_ID "\n" );
#if defined( __GLIBC__ )
    raw_write( "GNU C library (compile time): " );
    raw_write_dec( __GLIBC__ );
    raw_write( "." );
    raw_write_dec( __GLIBC_MINOR__ );
    raw_write( "\n" );
#endif
    raw_write( "\n" );

    // Past this point nothing is signal-safe any more. Everything above has already left the
    // process, so a walk that hangs or faults costs the trace and nothing else.
    raw_write( "Stack trace (best effort, may be truncated or missing):\n" );
    string tStackTrace = ExceptionParser::getTrace();
    raw_write( tStackTrace.data(), tStackTrace.size() );
    raw_write(
        "\n"
        "########################################################################################"
        "\n" );

    // finally, go to hell
    std::_Exit( 1 );
  }
  break;
  default:
    break;
  }
}

///////////////////////////////////////////////////////////////////////////////

ExceptionParser::ExceptionParser() = default;

ExceptionParser::~ExceptionParser() {}

///////////////////////////////////////////////////////////////////////////////

#if !defined( _WIN32 ) && !defined( __APPLE__ )
namespace
{
// Handlers still owing a stack trace, so logAllStackTraces() knows when it may drain the log.
std::atomic<int> g_pending_stack_traces{ 0 };

// How long that wait may take. The shard is stuck or dying by the time this runs.
constexpr int STACK_TRACE_WAIT_MS = 2000;

// The handler walks and symbolizes a stack, which wants far more room than SIGSTKSZ gives.
// Too small a stack here would turn every crash into a second fault, not just the overflows.
constexpr size_t ALT_STACK_SIZE = 512 * 1024;

/**
 * A stack for one thread's signal handlers to run on.
 *
 * A stack-overflow SIGSEGV has no room left on the thread's own stack, so without one the
 * handler faults again and the shard dies with nothing printed. sigaltstack is per-thread, so
 * every thread installs its own, and the thread_local below frees it when the thread exits.
 */
class AlternateSignalStack
{
public:
  AlternateSignalStack() = default;
  AlternateSignalStack( const AlternateSignalStack& ) = delete;
  AlternateSignalStack& operator=( const AlternateSignalStack& ) = delete;

  ~AlternateSignalStack()
  {
    if ( mem_ == nullptr )
      return;
    // Unregistered before the unmap, or a late signal would run on freed memory.
    stack_t disable{};
    disable.ss_flags = SS_DISABLE;
    sigaltstack( &disable, nullptr );
    munmap( mem_, mapped_ );
  }

  void install()
  {
    if ( mem_ != nullptr )
      return;

    const size_t page = static_cast<size_t>( getpagesize() );
    size_t size = ALT_STACK_SIZE;
    if ( size < static_cast<size_t>( SIGSTKSZ ) )
      size = static_cast<size_t>( SIGSTKSZ );
    size = ( size + page - 1 ) / page * page;

    // mmap: no false positives for leak, plus guardpages to get SIGSEGV on memory overwrites.
    // The pages are only reserved until a handler touches them.
    const size_t mapped = size + 2 * page;
    void* mem = mmap( nullptr, mapped, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0 );
    if ( mem == MAP_FAILED )
    {
      raw_write(
          "Could not allocate the signal handler stack; a stack overflow will not report\n" );
      return;
    }

    char* base = static_cast<char*>( mem );
    mprotect( base, page, PROT_NONE );
    mprotect( base + page + size, page, PROT_NONE );

    stack_t tStack;
    tStack.ss_sp = base + page;
    tStack.ss_size = size;
    tStack.ss_flags = 0;
    if ( sigaltstack( &tStack, nullptr ) == -1 )
    {
      raw_write( "Could not set the signal handler stack; a stack overflow will not report\n" );
      munmap( mem, mapped );
      return;
    }
    mem_ = mem;
    mapped_ = mapped;
  }

private:
  void* mem_ = nullptr;
  size_t mapped_ = 0;
};

thread_local AlternateSignalStack t_signal_stack;
}  // namespace

static void handleSignalLinux( int signal, siginfo_t* signalInfo, void* arg )
{
  (void)arg;
  logExceptionSignal( signal );
  if ( signalInfo != nullptr )
  {
    if ( signal == SIGSEGV || signal == SIGBUS )
    {
      raw_write( signal == SIGSEGV ? "Segmentation fault detected" : "Bus error detected" );
      if ( signalInfo->si_addr != nullptr )
      {
        raw_write( " - faulty memory reference at location: " );
        raw_write_hex( reinterpret_cast<uintptr_t>( signalInfo->si_addr ) );
        raw_write( "\n" );
      }
      else
        raw_write( " - null pointer reference\n" );
    }
    // strerror is not usable from a handler and the number is what gets looked up anyway.
    if ( signalInfo->si_errno != 0 )
    {
      raw_write( "This signal carries errno " );
      raw_write_int( signalInfo->si_errno );
      raw_write( "\n" );
    }
    // si_code is negative for the kernel's own senders, so it has to print signed.
    if ( signalInfo->si_code != 0 )
    {
      raw_write( "Signal code is " );
      raw_write_int( signalInfo->si_code );
      raw_write( "\n" );
    }
  }
  ExceptionParser::handleExceptionSignal( signal );
}

// Unlike the crash handler this one formats and logs the ordinary way. It answers a request for
// a trace from a shard that is stuck rather than broken, so the heap it allocates from is the
// one the caller was just using; a report that cannot name its frames would be no report at all.
static void handleStackTraceRequestLinux( int signal, siginfo_t* signalInfo, void* arg )
{
  (void)signal;
  (void)signalInfo;
  (void)arg;
  // Name from the per-thread buffer rather than the ThreadMap: this runs in a
  // signal handler, and logAllStackTraces() below raises SIGUSR1 on every thread
  // at once, so each of them would be contending for the map's spinlock -- and
  // deadlocking outright against a thread stopped while holding it.
  std::string output =
      fmt::format( "STACK TRACE for thread \"{}\"({}):\n{}\n", threadhelp::current_thread_name(),
                   threadhelp::thread_pid(), last_script_line() );
  output += ExceptionParser::getTrace() + '\n';

  // print to stdout
  printf( "%s", output.c_str() );

  // print to error output
  POLLOG_ERROR( output );

  // Draining the log queue is the caller's job, not this handler's: logAllStackTraces() raises
  // SIGUSR1 on every thread at once, so waiting here would have every one of them blocking on
  // the logger -- including, if it is one of them, the thread that has to drain it.
  --g_pending_stack_traces;
}

void ExceptionParser::logAllStackTraces()
{
  threadhelp::ThreadMap::Contents threadsDesc;
  threadhelp::threadmap_instance().CopyContents( threadsDesc );
  for ( const auto& threadDesc : threadsDesc )
  {
    pthread_t threadID = (pthread_t)threadDesc.first;

    ++g_pending_stack_traces;
    if ( pthread_kill( threadID, SIGUSR1 ) != 0 )
    {
      --g_pending_stack_traces;
      fprintf( stderr, "%s",
               fmt::format( "pthread_kill() failed to send SIGUSR1 to thread {}({})\n",
                            threadsDesc[threadID], threadID )
                   .c_str() );
    }
  }

  // Give the handlers a bounded window to report before draining. Bounded because this runs
  // when the shard is already stuck or dying: a thread that never gets to its handler must not
  // keep the report from being written.
  for ( int waited_ms = 0; g_pending_stack_traces > 0 && waited_ms < STACK_TRACE_WAIT_MS;
        ++waited_ms )
    std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );

  if ( Clib::Logging::global_logger )
    Clib::Logging::global_logger->wait_for_empty_queue();
}

void ExceptionParser::initGlobalExceptionCatching()
{
  // Best effort this early -- the executable name is not set yet, so ProgramMain calls this
  // again once it is.
  preRenderCrashReport();

  // Before sigaction: a handler asking for the alternate stack has to find one already there.
  // Other threads install theirs when they register with ThreadMap.
  installThreadSignalStack();

  struct sigaction sigAction;

  memset( &sigAction, 0, sizeof( sigAction ) );
  sigemptyset( &sigAction.sa_mask );
  sigAction.sa_sigaction = handleSignalLinux;
  // SA_ONSTACK, or the alternate stack is never used and a stack overflow prints nothing. A
  // thread that has none, such as one started before this ran, uses its own stack.
  sigAction.sa_flags = SA_SIGINFO | SA_ONSTACK;
  sigaction( SIGINT, &sigAction, nullptr );
  sigaction( SIGTERM, &sigAction, nullptr );
  sigaction( SIGSEGV, &sigAction, nullptr );
  sigaction( SIGABRT, &sigAction, nullptr );
  // Fatal by default and previously unhandled, so they killed the shard without a report even
  // though handleExceptionSignal already knew what to say about them.
  sigaction( SIGBUS, &sigAction, nullptr );
  sigaction( SIGILL, &sigAction, nullptr );
  sigaction( SIGFPE, &sigAction, nullptr );
  sigAction.sa_sigaction = handleStackTraceRequestLinux;
  sigaction( SIGUSR1, &sigAction, nullptr );
}

void ExceptionParser::installThreadSignalStack()
{
  t_signal_stack.install();
}
#else  // _WIN32 || Apple

void ExceptionParser::logAllStackTraces() {}

void ExceptionParser::installThreadSignalStack() {}

void ExceptionParser::initGlobalExceptionCatching()
{
#if defined( _WIN32 )
  // see compile_defs.cmake
  // in addition add the executable path as searchpath
  wchar_t path[MAX_PATH];
  GetModuleFileNameW( nullptr, path, MAX_PATH );
  PathRemoveFileSpecW( path );
  SetEnvironmentVariableW( L"_NT_ALT_SYMBOL_PATH", path );
#endif
}
#endif  // _WIN32 || Apple

string ExceptionParser::getTrace()
{
  auto stack = boost::stacktrace::stacktrace::from_current_exception();
  // current_exception does not always work, eg no active exception
  // and needs linking with libboost_stacktrace_backtrace, which as of now is not possible with
  // Apple. Current stacktrace as fallback, which should give enough infos
  if ( stack.empty() )
    stack = boost::stacktrace::stacktrace();
  return boost::stacktrace::to_string( stack );
}

std::string indent_stack_block( const std::string& block, size_t max_lines )
{
  std::string_view remaining( block );
  while ( !remaining.empty() && ( remaining.back() == '\n' || remaining.back() == '\r' ) )
    remaining.remove_suffix( 1 );

  std::string result;
  size_t kept = 0, dropped = 0;

  while ( !remaining.empty() )
  {
    auto eol = remaining.find( '\n' );
    auto line = remaining.substr( 0, eol );
    remaining = eol == std::string_view::npos ? std::string_view() : remaining.substr( eol + 1 );

    if ( kept < max_lines )
    {
      fmt::format_to( std::back_inserter( result ), "  {}\n", line );
      ++kept;
    }
    else
      ++dropped;
  }

  if ( dropped )
    fmt::format_to( std::back_inserter( result ), "  ... ({} more)\n", dropped );

  return result;
}

void ExceptionParser::preRenderCrashReport()
{
  g_program_name.set( PROG_CONFIG::programName() );
  g_program_start.set( m_programStart );
  g_compiler.set( getCompilerVersion() );
  g_build_datetime.set( ProgramConfig::build_datetime() );
  g_build_target.set( ProgramConfig::build_target() );
}

///////////////////////////////////////////////////////////////////////////////
}  // namespace Pol::Clib
