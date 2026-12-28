/** @file
 *
 * @par History
 */

#include <fmt/format.h>
#include <string>
#include <vector>

#include "clib/rawtypes.h"
#include "pol/benchmarkstats.h"
#include "pol/testing/testenv.h"


namespace Pol::Testing
{
namespace
{
Core::BenchmarkSamples samples_of( const std::string& name, const std::vector<double>& times )
{
  Core::BenchmarkSamples samples;
  samples.name = name;
  samples.times_us = times;
  samples.instructions.assign( times.size(), 10 );
  return samples;
}

Core::BenchmarkStats stats_of( const std::vector<double>& times )
{
  return Core::benchmark_stats( { samples_of( "one", times ) } ).front();
}

std::vector<Core::BenchmarkStats> old_and_new( const std::string& new_name = "new" )
{
  return { { new_name, 187.0, 181.0, 190.2, 260.0, 2090, 1.0, 1000, 0 },
           { "old", 412.0, 398.0, 420.9, 500.0, 5210, 412.0 / 187.0, 2000, 0 } };
}

std::vector<std::string> lines_of( const std::string& text )
{
  std::vector<std::string> lines( 1 );
  for ( char c : text )
  {
    if ( c == '\n' )
      lines.emplace_back();
    else
      lines.back() += c;
  }
  return lines;
}
}  // namespace

void benchmark_stats_test()
{
#define T_BENCH( expr, expected, msg ) UnitTest( []() { return ( expr ); }, expected, msg )

  T_BENCH( stats_of( { 4, 1, 3 } ).median_us, 3.0, "median of an odd number of runs" );
  T_BENCH( stats_of( { 4, 1, 3 } ).min_us, 1.0, "min" );
  T_BENCH( stats_of( { 4, 1, 3 } ).max_us, 4.0, "max" );
  T_BENCH( stats_of( { 4, 1, 3, 2 } ).median_us, 2.5, "median of an even number of runs" );
  T_BENCH( stats_of( { 4, 1, 3, 2 } ).avg_us, 2.5, "average" );

  T_BENCH( stats_of( { 7 } ).median_us, 7.0, "median of a single run" );
  T_BENCH( stats_of( { 7 } ).min_us, 7.0, "min of a single run" );
  T_BENCH( stats_of( { 7 } ).avg_us, 7.0, "average of a single run" );
  T_BENCH( stats_of( { 7 } ).max_us, 7.0, "max of a single run" );

  UnitTest(
      []()
      {
        auto samples = samples_of( "one", { 1, 2, 3 } );
        samples.instructions = { 30, 10, 20 };
        samples.elapsed_us = 77;
        samples.errors = 2;
        const auto stats = Core::benchmark_stats( { samples } ).front();
        return fmt::format( "{} {} {} {}", stats.name, stats.instructions, stats.elapsed_us,
                            stats.errors );
      },
      std::string( "one 20 77 2" ), "instructions are a median, the rest is passed through" );

  UnitTest(
      []()
      {
        const auto stats =
            Core::benchmark_stats( { samples_of( "old", { 412 } ), samples_of( "new", { 187 } ) } );
        return stats[0].name == "new" && stats[0].relative == 1.0 && stats[1].name == "old" &&
               stats[1].relative == 412.0 / 187.0;
      },
      true, "the fastest version comes first and the others are relative to it" );

  UnitTest(
      []()
      {
        const auto stats =
            Core::benchmark_stats( { samples_of( "a", { 5 } ), samples_of( "b", { 5 } ) } );
        return stats[0].name + stats[1].name;
      },
      std::string( "ab" ), "equal medians keep the order" );

  UnitTest(
      []()
      {
        const auto stats =
            Core::benchmark_stats( { samples_of( "a", { 0 } ), samples_of( "b", { 5 } ) } );
        return stats[0].relative == 1.0 && stats[1].relative == 1.0;
      },
      true, "a median of 0 does not divide by zero" );

  UnitTest(
      []() { return Core::benchmark_report( old_and_new() ); },
      std::string( "      median us    min us    avg us  instructions  errors\n"
                   "new       187.0     181.0     190.2          2090       0  fastest\n"
                   "old       412.0     398.0     420.9          5210       0  2.20x slower" ),
      "the report" );

  UnitTest(
      []()
      {
        const auto lines =
            lines_of( Core::benchmark_report( old_and_new( std::string( 40, 'n' ) ) ) );
        const auto header_end = lines[0].find( "median us" ) + 9;
        return lines.size() == 3 && lines[1].find( "187.0" ) + 5 == header_end &&
               lines[2].find( "412.0" ) + 5 == header_end;
      },
      true, "a long name keeps the columns aligned" );

  UnitTest(
      []()
      {
        const auto report =
            Core::benchmark_report( Core::benchmark_stats( { samples_of( "function", { 5 } ) } ) );
        return report.find( "fastest" ) == std::string::npos &&
               report.find( "slower" ) == std::string::npos && lines_of( report ).size() == 2;
      },
      true, "a single version is not compared" );

#undef T_BENCH
}
}  // namespace Pol::Testing
