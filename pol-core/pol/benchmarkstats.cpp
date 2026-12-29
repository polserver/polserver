/** @file
 *
 * @par History
 */


#include "pol/benchmarkstats.h"

#include <algorithm>
#include <fmt/format.h>
#include <iterator>
#include <numeric>


namespace Pol::Core
{
namespace
{
// Two benchmarks of the same function differ by this much without any reason to be seen.
constexpr double NOISE = 1.05;

template <typename T>
double median( std::vector<T> values )
{
  std::sort( values.begin(), values.end() );
  const size_t middle = values.size() / 2;
  const double upper = static_cast<double>( values[middle] );
  if ( values.size() % 2 != 0 )
    return upper;
  return ( static_cast<double>( values[middle - 1] ) + upper ) / 2;
}
}  // namespace

std::vector<BenchmarkStats> benchmark_stats( const std::vector<BenchmarkSamples>& samples )
{
  std::vector<BenchmarkStats> stats;
  stats.reserve( samples.size() );
  for ( const auto& version : samples )
  {
    auto times = version.times_us;
    std::sort( times.begin(), times.end() );
    const double sum = std::accumulate( times.begin(), times.end(), 0.0 );
    const double runs = static_cast<double>( times.size() );
    stats.push_back( { .name = version.name,
                       .median_us = median( times ),
                       .min_us = times.front(),
                       .avg_us = sum / runs,
                       .max_us = times.back(),
                       .instructions = median( version.instructions ),
                       .relative = 1.0,
                       .elapsed_us = version.elapsed_us,
                       .clock_us = version.elapsed_us / runs,
                       .errors = version.errors,
                       .lower_quartile_us = times[times.size() / 4],
                       .upper_quartile_us = times[times.size() * 3 / 4],
                       .like_fastest = false } );
  }
  std::stable_sort( stats.begin(), stats.end(),
                    []( const auto& a, const auto& b ) { return a.median_us < b.median_us; } );

  for ( auto& version : stats )
  {
    const auto& fastest = stats.front();
    // A version can be too short for the clock to see. Nothing is a multiple of that.
    if ( fastest.median_us > 0 )
      version.relative = version.median_us / fastest.median_us;
    version.like_fastest = version.median_us <= fastest.median_us * NOISE ||
                           version.lower_quartile_us <= fastest.upper_quartile_us;
  }
  return stats;
}

std::string benchmark_report( const std::vector<BenchmarkStats>& stats )
{
  size_t name_width = 0;
  for ( const auto& version : stats )
    name_width = std::max( name_width, version.name.size() );

  std::string report =
      fmt::format( "{:<{}}{:>12}{:>10}{:>10}{:>12}{:>14}{:>8}", "", name_width, "median us",
                   "min us", "avg us", "clock us", "instructions", "errors" );
  for ( size_t i = 0; i < stats.size(); ++i )
  {
    const auto& version = stats[i];
    fmt::format_to( std::back_inserter( report ),
                    "\n{:<{}}{:>12.1f}{:>10.1f}{:>10.1f}{:>12.1f}{:>14.0f}{:>8}", version.name,
                    name_width, version.median_us, version.min_us, version.avg_us, version.clock_us,
                    version.instructions, version.errors );
    if ( stats.size() == 1 )
      continue;
    if ( i == 0 )
      report += "  fastest";
    else if ( version.like_fastest )
      report += "  about the same";
    else if ( stats.front().median_us <= 0 )
      report += "  slower";
    else
      fmt::format_to( std::back_inserter( report ), "  {:.2f}x slower", version.relative );
  }
  return report;
}
}  // namespace Pol::Core
