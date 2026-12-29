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
  auto old_samples = samples_of( "old", { 398.0, 412.0, 452.7 } );
  old_samples.instructions.assign( 3, 5210 );
  old_samples.elapsed_us = 1290;
  auto new_samples = samples_of( new_name, { 181.0, 187.0, 202.6 } );
  new_samples.instructions.assign( 3, 2090 );
  new_samples.elapsed_us = 150600;
  return Core::benchmark_stats( { old_samples, new_samples } );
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

// What the report says about the slower one of two versions.
std::string verdict_of( const std::vector<double>& fast, const std::vector<double>& slow )
{
  const auto line = lines_of( Core::benchmark_report( Core::benchmark_stats(
                                  { samples_of( "fast", fast ), samples_of( "slow", slow ) } ) ) )
                        .back();
  return line.substr( line.rfind( "  " ) + 2 );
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
      std::string(
          "      median us    min us    avg us    clock us  instructions  errors\n"
          "new       187.0     181.0     190.2     50200.0          2090       0  fastest\n"
          "old       412.0     398.0     420.9       430.0          5210       0  2.20x slower" ),
      "the report" );

  T_BENCH( verdict_of( { 100, 100, 100, 100 }, { 104, 104, 104, 104 } ),
           std::string( "about the same" ), "a few percent are not a difference" );
  T_BENCH( verdict_of( { 100, 100, 100, 100 }, { 110, 110, 110, 110 } ),
           std::string( "1.10x slower" ), "steady times show a small difference" );
  T_BENCH( verdict_of( { 90, 95, 105, 130 }, { 92, 100, 120, 140 } ),
           std::string( "about the same" ), "times that overlap are not a difference" );
  T_BENCH( verdict_of( { 0, 0, 0, 0 }, { 5, 5, 5, 5 } ), std::string( "slower" ),
           "nothing is a multiple of 0" );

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
