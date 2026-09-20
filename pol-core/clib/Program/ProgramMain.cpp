#include "clib/Program/ProgramMain.h"

#include <stdlib.h>

#include <boost/core/demangle.hpp>

#include "clib/Debugging/ExceptionParser.h"
#include "clib/Program/ProgramConfig.h"
#include "clib/logfacility.h"
#include "clib/threadhelp.h"
#include <pol_global_config.h>

#ifdef ENABLE_BENCHMARK
#include <benchmark/benchmark.h>
#endif

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include "clib/Header_Windows.h"
#include <crtdbg.h>
#include <psapi.h>
#include <windows.h>  // for GetModuleFileName

#pragma comment( lib, "psapi.lib" )  // 32bit is a bit dumb..
#else
#endif
#include <clocale>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <typeinfo>


namespace Pol::Clib
{
using namespace std;


// last resort: print what went wrong and a backtrace on terminate.
//
// The exception is reported separately from the trace because the two can fail
// independently: the backtrace's quality depends on the boost::stacktrace backend
// the platform got (macOS builds against the basic one, which resolves each frame
// to the nearest exported symbol and has no source lines), while the exception's
// type and message come straight from the runtime and read the same everywhere.
void terminate_handler()
{
  try
  {
    // Take the trace before touching the exception: getTrace() prefers the
    // stack recorded at the throw, and the rethrow below must not be given the
    // chance to look like a newer one. Symbolizing allocates and is the most
    // likely step to fail on the way out of a memory fault, so a trace we
    // cannot build must not cost us the exception message as well.
    std::string trace;
    try
    {
      trace = ExceptionParser::getTrace();
    }
    catch ( ... )
    {
      trace = "<no stack trace available>";
    }

    std::string reason = "no active exception";
    if ( auto eptr = std::current_exception() )
    {
      try
      {
        std::rethrow_exception( eptr );
      }
      catch ( const std::exception& ex )
      {
        reason = "uncaught " + boost::core::demangle( typeid( ex ).name() ) + ": " + ex.what();
      }
      catch ( ... )
      {
        reason = "uncaught exception not derived from std::exception";
      }
    }
    std::cerr << "Terminate failure in " << threadhelp::current_thread_name() << ": " << reason
              << "\n"
              << trace << std::endl;
  }
  catch ( ... )
  {
  }
  std::abort();
}

///////////////////////////////////////////////////////////////////////////////

ProgramMain::ProgramMain() = default;
ProgramMain::~ProgramMain() = default;
///////////////////////////////////////////////////////////////////////////////

void ProgramMain::start( int argc, char* argv[] )
{
  using namespace Pol;
  Clib::Logging::LogFacility logger;
  Clib::Logging::initLogging( &logger );
  Clib::ExceptionParser::initGlobalExceptionCatching();
  std::set_terminate( &terminate_handler );

  std::setlocale( LC_TIME, "" );
  std::setlocale( LC_CTYPE, "en_US.UTF-8" );  // unicode aware strings, unsure if english is enough,
                                              // or if it needs to be a user defined value

  int exitcode = 0;

  try
  {
// FIXME: 2008 Upgrades needed here? Make sure this still valid on 2008
#if defined( _WIN32 ) && defined( _DEBUG ) && _MSC_VER >= 1300
    // on VS.NET, disable obnoxious heap checking
    int flags = _CrtSetDbgFlag( _CRTDBG_REPORT_FLAG );
    flags &= 0x0000FFFF;  // set heap check frequency to 0
    _CrtSetDbgFlag( flags );
#endif

    /**********************************************
     * store program arguments
     **********************************************/
    m_programArguments.clear();
    for ( int i = 0; i < argc; i++ )
    {
      m_programArguments.emplace_back( argv[i] );
    }

    /**********************************************
     * determine and store the executable name
     **********************************************/
    std::string binaryPath = argv[0];
#ifdef WINDOWS
    char modulePath[_MAX_PATH];
    if ( GetModuleFileName( nullptr, modulePath, sizeof modulePath ) )
      binaryPath = modulePath;
#endif
    PROG_CONFIG::configureProgramEnvironment( binaryPath );

    // Only now is the executable name known, and the crash handler cannot go and ask for it.
    Clib::ExceptionParser::preRenderCrashReport();

#ifdef ENABLE_BENCHMARK
    benchmark::Initialize( &argc, argv );
#endif

    /**********************************************
     * MAIN
     **********************************************/
    exitcode = main();
  }
  catch ( const char* msg )
  {
    ERROR_PRINTLN( "Execution aborted due to: {}", msg );
    exitcode = 1;
  }
  catch ( std::string& str )
  {
    ERROR_PRINTLN( "Execution aborted due to: {}", str );
    exitcode = 1;
  }  // egcs has some trouble realizing 'exception' should catch
  catch ( std::runtime_error& re )  // runtime_errors, so...
  {
    ERROR_PRINTLN( "Execution aborted due to: {}", re.what() );
    exitcode = 1;
  }
  catch ( std::exception& ex )
  {
    ERROR_PRINTLN( "Execution aborted due to: {}", ex.what() );
    exitcode = 1;
  }
  catch ( int xn )
  {
    // Something that throws an integer is responsible for printing
    // its own error message.
    // "throw 3" is meant as an alternative to exit(3).
    exitcode = xn;
  }
#ifndef _WIN32
  catch ( ... )
  {
    ERROR_PRINTLN( "Execution aborted due to generic exception." );
    exitcode = 2;
  }
#endif
  Clib::Logging::global_logger->wait_for_empty_queue();

  exit( exitcode );
}

const std::vector<std::string>& ProgramMain::programArgs() const
{
  return m_programArguments;
}

bool ProgramMain::programArgsFind( const std::string& filter, std::string* rest ) const
{
  const std::vector<std::string>& binArgs = programArgs();
  for ( size_t i = 1; i < binArgs.size(); i++ )
  {
    const std::string& param = binArgs[i];
    switch ( param[0] )
    {
    case '/':
    case '-':
      if ( param.substr( 1, filter.size() ) == filter )
      {
        if ( rest != nullptr )
          *rest = param.substr( 1 + filter.size(), param.size() - ( 1 + filter.size() ) );
        return true;
      }
      break;
    default:
      break;
    }
  }
  return false;
}

std::string ProgramMain::programArgsFindEquals( const std::string& filter,
                                                std::string defaultVal ) const
{
  const std::vector<std::string>& binArgs = programArgs();
  for ( size_t i = 1; i < binArgs.size(); i++ )
  {
    const std::string& param = binArgs[i];
    if ( param.substr( 0, filter.size() ) == filter )
      return param.substr( filter.size(), param.size() - ( filter.size() ) );
  }
  return defaultVal;
}

int ProgramMain::programArgsFindEquals( const std::string& filter, int defaultVal,
                                        bool hexVal ) const
{
  std::string val = programArgsFindEquals( filter, "" );
  if ( val.empty() )
    return defaultVal;
  return strtoul( val.c_str(), nullptr, hexVal ? 16 : 10 );
}
}  // namespace Pol::Clib
