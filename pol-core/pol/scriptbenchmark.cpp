/** @file
 *
 * @par History
 */


#include "pol/scriptbenchmark.h"

#include <algorithm>
#include <chrono>
#include <fmt/format.h>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "bscript/barray.h"
#include "bscript/bcontinuation.h"
#include "bscript/bdict.h"
#include "bscript/bdouble.h"
#include "bscript/berror.h"
#include "bscript/bfuncref.h"
#include "bscript/blong.h"
#include "bscript/bobject.h"
#include "bscript/bstring.h"
#include "bscript/bstruct.h"
#include "bscript/buninit.h"
#include "bscript/executor.h"
#include "bscript/executor.inl.h"
#include "clib/clib.h"
#include "clib/rawtypes.h"
#include "pol/benchmarkstats.h"
#include "pol/uoexec.h"


namespace Pol::Core
{
using namespace Bscript;

namespace
{
constexpr int MAX_RUNS = 100000;

/**
 * Calls the versions in turn, each with setup before and cleanup after it. The calls are made by
 * the executor: every step returns a continuation for the next function, and the function's return
 * leads to the step after that. The callbacks share ownership, so a script that is destroyed in the
 * middle takes this along.
 */
class ScriptBenchmark : public std::enable_shared_from_this<ScriptBenchmark>
{
public:
  // Both return an error message, empty if there is nothing wrong.
  std::string read_options( BObjectImp* options );
  std::string read_functions( BObjectImp* functions );

  BObjectImp* start( UOExecutor& ex );

private:
  using Clock = std::chrono::steady_clock;
  using Step = BObjectImp* (ScriptBenchmark::*)( UOExecutor&, const BObjectRef& );

  struct Version
  {
    BObjectRef function;
    BenchmarkSamples samples;
    bool same_result = true;
  };

  std::string add_version( const std::string& name, BObjectImp* function );
  static std::string check_function( const std::string& name, BObjectImp* imp, int max_params );
  static std::string read_count( const std::string& name, BObjectImp* imp, int min, int& count );

  BObjectImp* call( UOExecutor& ex, const BObjectRef& function, Step next );
  BObjectImp* next_run( UOExecutor& ex );
  BObjectImp* run_version( UOExecutor& ex );
  BObjectImp* after_setup( UOExecutor& ex, const BObjectRef& result );
  BObjectImp* after_version( UOExecutor& ex, const BObjectRef& result );
  BObjectImp* after_cleanup( UOExecutor& ex, const BObjectRef& result );
  void compare_result( const BObjectRef& result );
  static BObjectImp* stop( UOExecutor& ex, const char* function, const BObjectRef& result );
  BObjectImp* finish( UOExecutor& ex );

  bool has_setup() const { return setup_ != nullptr; }
  bool has_cleanup() const { return cleanup_ != nullptr; }

  int runs_ = 100;
  int warmup_ = 10;
  BObjectRef setup_;
  BObjectRef cleanup_;
  std::vector<Version> versions_;

  int round_ = 0;
  size_t current_ = 0;
  BObjectRef setup_value_;
  BObjectRef first_result_;

  Clock::time_point start_;
  u64 start_ns_ = 0;
  u64 start_instructions_ = 0;
};

// A reference of its own: the script can assign to the struct member it came from.
BObjectRef own_reference( BObjectImp* imp )
{
  return BObjectRef( new BObject( imp ) );
}

bool same_value( const BObjectImp& first, const BObjectImp& other );

bool same_value( const BObjectRef& first, const BObjectRef& other )
{
  // An array element that was never assigned has no object.
  const BObject unset( new UninitObject );
  return same_value( *( first != nullptr ? *first : unset ).impptr(),
                     *( other != nullptr ? *other : unset ).impptr() );
}

// Stricter than operator==, which has no comparison for structs and dictionaries, and takes any
// error for equal to any other and to uninit.
bool same_value( const BObjectImp& first, const BObjectImp& other )
{
  const auto same_member = []( const auto& a, const auto& b )
  { return stricmp( a.first.c_str(), b.first.c_str() ) == 0 && same_value( a.second, b.second ); };
  const auto same_entry = []( const auto& a, const auto& b )
  {
    return same_value( *a.first.impptr(), *b.first.impptr() ) && same_value( a.second, b.second );
  };

  for ( auto type : { BObjectImp::OTError, BObjectImp::OTStruct, BObjectImp::OTDictionary,
                      BObjectImp::OTArray } )
  {
    if ( first.isa( type ) != other.isa( type ) )
      return false;
  }
  if ( first.isa( BObjectImp::OTError ) || first.isa( BObjectImp::OTStruct ) )
    return std::ranges::equal( static_cast<const BStruct&>( first ).contents(),
                               static_cast<const BStruct&>( other ).contents(), same_member );
  if ( first.isa( BObjectImp::OTDictionary ) )
    return std::ranges::equal( static_cast<const BDictionary&>( first ).contents(),
                               static_cast<const BDictionary&>( other ).contents(), same_entry );
  if ( first.isa( BObjectImp::OTArray ) )
    return std::ranges::equal( static_cast<const ObjArray&>( first ).ref_arr,
                               static_cast<const ObjArray&>( other ).ref_arr,
                               []( const BObjectRef& a, const BObjectRef& b )
                               { return same_value( a, b ); } );

  if ( first == other )
    return true;
  // A type that does not even equal its own copy has no comparison, a class instance for example.
  // Only what it prints is left to compare.
  const BObject copy( first.copy() );
  return !( first == *copy.impptr() ) && first.getStringRep() == other.getStringRep();
}

std::string ScriptBenchmark::check_function( const std::string& name, BObjectImp* imp,
                                             int max_params )
{
  auto* function = impptrIf<BFunctionRef>( imp );
  if ( function == nullptr )
    return fmt::format( "'{}' is not a function reference", name );
  if ( function->constructor() )
    return fmt::format( "'{}' is a class constructor", name );
  if ( function->numParams() > max_params )
  {
    // The call would pass uninit for a parameter nobody supplies, also in place of a default.
    return fmt::format( "'{}' takes {} parameters, at most {} can be passed", name,
                        function->numParams(), max_params );
  }
  return {};
}

std::string ScriptBenchmark::read_count( const std::string& name, BObjectImp* imp, int min,
                                         int& count )
{
  auto* number = impptrIf<BLong>( imp );
  if ( number == nullptr || number->value() < min || number->value() > MAX_RUNS )
    return fmt::format( "'{}' must be an integer from {} to {}", name, min, MAX_RUNS );
  count = number->value();
  return {};
}

std::string ScriptBenchmark::read_options( BObjectImp* options )
{
  if ( options->isa( BObjectImp::OTUninit ) )
    return {};
  auto* members = impptrIf<BStruct>( options );
  if ( members == nullptr )
    return "options must be a struct";

  for ( const auto& [name, value] : members->contents() )
  {
    BObjectImp* imp = value->impptr();
    if ( imp->isa( BObjectImp::OTUninit ) )
      continue;

    std::string problem;
    if ( stricmp( name.c_str(), "runs" ) == 0 )
      problem = read_count( name, imp, 1, runs_ );
    else if ( stricmp( name.c_str(), "warmup" ) == 0 )
      problem = read_count( name, imp, 0, warmup_ );
    else if ( stricmp( name.c_str(), "setup" ) == 0 )
    {
      problem = check_function( name, imp, 0 );
      setup_ = own_reference( imp );
    }
    else if ( stricmp( name.c_str(), "cleanup" ) == 0 )
      cleanup_ = own_reference( imp );
    else
      problem = fmt::format( "Unknown option '{}'", name );
    if ( !problem.empty() )
      return problem;
  }
  // Only after the loop is it known whether there is a setup to pass a value.
  return has_cleanup() ? check_function( "cleanup", cleanup_->impptr(), has_setup() ? 1 : 0 )
                       : std::string{};
}

std::string ScriptBenchmark::add_version( const std::string& name, BObjectImp* function )
{
  auto problem = check_function( name, function, has_setup() ? 1 : 0 );
  if ( !problem.empty() )
    return problem;

  Version version{ .function = own_reference( function ), .samples = {} };
  version.samples.name = name;
  versions_.push_back( std::move( version ) );
  return {};
}

std::string ScriptBenchmark::read_functions( BObjectImp* functions )
{
  if ( functions->isa( BObjectImp::OTFuncRef ) )
    return add_version( "function", functions );

  auto* members = impptrIf<BStruct>( functions );
  if ( members == nullptr || members->contents().empty() )
    return "functions must be a function reference or a struct of them";
  for ( const auto& [name, value] : members->contents() )
  {
    auto problem = add_version( name, value->impptr() );
    if ( !problem.empty() )
      return problem;
  }
  return {};
}

BObjectImp* ScriptBenchmark::start( UOExecutor& ex )
{
  for ( auto& version : versions_ )
  {
    version.samples.times_us.reserve( static_cast<size_t>( runs_ ) );
    version.samples.instructions.reserve( static_cast<size_t>( runs_ ) );
  }
  ex.run_time.start();
  ex.begin_benchmark();
  return next_run( ex );
}

BObjectImp* ScriptBenchmark::call( UOExecutor& ex, const BObjectRef& function, Step next )
{
  BObjectRefVec args;
  if ( setup_value_ != nullptr )
    args.push_back( setup_value_ );
  return ex.makeContinuation(
      function,
      [self = shared_from_this(), next]( Executor& exec, BContinuation* /*continuation*/,
                                         BObjectRef result ) -> BObjectImp*
      { return ( self.get()->*next )( static_cast<UOExecutor&>( exec ), result ); },
      std::move( args ) );
}

BObjectImp* ScriptBenchmark::next_run( UOExecutor& ex )
{
  if ( current_ == versions_.size() )
  {
    current_ = 0;
    ++round_;
  }
  if ( round_ == warmup_ + runs_ )
    return finish( ex );

  setup_value_ = BObjectRef();
  if ( has_setup() )
    return call( ex, setup_, &ScriptBenchmark::after_setup );
  return run_version( ex );
}

BObjectImp* ScriptBenchmark::after_setup( UOExecutor& ex, const BObjectRef& result )
{
  if ( result->isa( BObjectImp::OTError ) )
    return stop( ex, "setup", result );
  setup_value_ = result;
  return run_version( ex );
}

BObjectImp* ScriptBenchmark::run_version( UOExecutor& ex )
{
  auto* continuation = call( ex, versions_[current_].function, &ScriptBenchmark::after_version );
  // The own time is read last here and first in after_version, so that as little as possible of
  // the bookkeeping counts for the version.
  start_ = Clock::now();
  start_instructions_ = ex.run_time.instructions();
  start_ns_ = ex.run_time.time_ns();
  return continuation;
}

BObjectImp* ScriptBenchmark::after_version( UOExecutor& ex, const BObjectRef& result )
{
  const u64 end_ns = ex.run_time.time_ns();
  const u64 end_instructions = ex.run_time.instructions();
  const std::chrono::duration<double, std::micro> elapsed = Clock::now() - start_;

  if ( round_ >= warmup_ )
  {
    auto& samples = versions_[current_].samples;
    samples.times_us.push_back( static_cast<double>( end_ns - start_ns_ ) / 1000.0 );
    samples.instructions.push_back( end_instructions - start_instructions_ );
    samples.elapsed_us += elapsed.count();
    if ( result->isa( BObjectImp::OTError ) )
      ++samples.errors;
  }

  if ( round_ == 0 )
    compare_result( result );

  if ( has_cleanup() )
    return call( ex, cleanup_, &ScriptBenchmark::after_cleanup );
  ++current_;
  return next_run( ex );
}

BObjectImp* ScriptBenchmark::after_cleanup( UOExecutor& ex, const BObjectRef& result )
{
  if ( result->isa( BObjectImp::OTError ) )
    return stop( ex, "cleanup", result );
  ++current_;
  return next_run( ex );
}

void ScriptBenchmark::compare_result( const BObjectRef& result )
{
  if ( current_ == 0 )
  {
    // A copy, because a later version can change the object.
    first_result_ = BObjectRef( new BObject( result->impptr()->copy() ) );
    return;
  }
  versions_[current_].same_result = same_value( first_result_, result );
}

// The remaining runs would work on data that was not prepared, or leave more of it behind.
BObjectImp* ScriptBenchmark::stop( UOExecutor& ex, const char* function, const BObjectRef& result )
{
  ex.end_benchmark();
  return new BError(
      fmt::format( "The {} function failed: {}", function, result->impptr()->getStringRep() ) );
}

BObjectImp* ScriptBenchmark::finish( UOExecutor& ex )
{
  ex.end_benchmark();

  std::vector<BenchmarkSamples> samples;
  samples.reserve( versions_.size() );
  std::string notes;
  for ( auto& version : versions_ )
  {
    if ( !version.same_result )
      fmt::format_to( std::back_inserter( notes ), "\nNote: {} returned a different result than {}",
                      version.samples.name, samples.front().name );
    samples.push_back( std::move( version.samples ) );
  }
  const auto stats = benchmark_stats( samples );

  auto versions = std::make_unique<BStruct>();
  for ( const auto& version : stats )
  {
    auto entry = std::make_unique<BStruct>();
    entry->addMember( "median_us", new Double( version.median_us ) );
    entry->addMember( "min_us", new Double( version.min_us ) );
    entry->addMember( "avg_us", new Double( version.avg_us ) );
    entry->addMember( "max_us", new Double( version.max_us ) );
    entry->addMember( "instructions", new Double( version.instructions ) );
    entry->addMember( "relative", new Double( version.relative ) );
    entry->addMember( "elapsed_us", new Double( version.elapsed_us ) );
    entry->addMember( "errors", new BLong( static_cast<int>( version.errors ) ) );
    versions->addMember( version.name.c_str(), entry.release() );
  }

  auto result = std::make_unique<BStruct>();
  result->addMember( "runs", new BLong( runs_ ) );
  result->addMember( "warmup", new BLong( warmup_ ) );
  result->addMember( "fastest", new String( stats.front().name ) );
  result->addMember( "same_results", new BLong( notes.empty() ? 1 : 0 ) );
  result->addMember( "versions", versions.release() );
  result->addMember( "report", new String( benchmark_report( stats ) + notes ) );
  return result.release();
}
}  // namespace

BObjectImp* start_benchmark( UOExecutor& ex, BObjectImp* functions, BObjectImp* options )
{
  // Such a script never gives up its turn, so the whole shard would wait for the benchmark.
  if ( ex.running_to_completion() )
    return new BError( "Run_Benchmark can not be used in a script that runs to completion" );

  auto benchmark = std::make_shared<ScriptBenchmark>();
  auto problem = benchmark->read_options( options );
  if ( problem.empty() )
    problem = benchmark->read_functions( functions );
  if ( !problem.empty() )
    return new BError( problem );
  return benchmark->start( ex );
}
}  // namespace Pol::Core
