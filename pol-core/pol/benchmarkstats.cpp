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
    const auto& times = version.times_us;
    const auto [min, max] = std::minmax_element( times.begin(), times.end() );
    const double sum = std::accumulate( times.begin(), times.end(), 0.0 );
    stats.push_back( { .name = version.name,
                       .median_us = median( times ),
                       .min_us = *min,
                       .avg_us = sum / static_cast<double>( times.size() ),
                       .max_us = *max,
                       .instructions = median( version.instructions ),
                       .relative = 1.0,
                       .elapsed_us = version.elapsed_us,
                       .errors = version.errors } );
  }
  std::stable_sort( stats.begin(), stats.end(),
                    []( const auto& a, const auto& b ) { return a.median_us < b.median_us; } );

  // A version can be too short for the clock to see. Nothing is a multiple of that.
  if ( !stats.empty() && stats.front().median_us > 0 )
  {
    const double fastest = stats.front().median_us;
    for ( auto& version : stats )
      version.relative = version.median_us / fastest;
  }
  return stats;
}

std::string benchmark_report( const std::vector<BenchmarkStats>& stats )
{
  size_t name_width = 0;
  for ( const auto& version : stats )
    name_width = std::max( name_width, version.name.size() );

  std::string report = fmt::format( "{:<{}}{:>12}{:>10}{:>10}{:>14}{:>8}", "", name_width,
                                    "median us", "min us", "avg us", "instructions", "errors" );
  for ( size_t i = 0; i < stats.size(); ++i )
  {
    const auto& version = stats[i];
    fmt::format_to( std::back_inserter( report ),
                    "\n{:<{}}{:>12.1f}{:>10.1f}{:>10.1f}{:>14.0f}{:>8}", version.name, name_width,
                    version.median_us, version.min_us, version.avg_us, version.instructions,
                    version.errors );
    if ( stats.size() == 1 )
      continue;
    if ( i == 0 )
      report += "  fastest";
    else
      fmt::format_to( std::back_inserter( report ), "  {:.2f}x slower", version.relative );
  }
  return report;
}
}  // namespace Pol::Core
