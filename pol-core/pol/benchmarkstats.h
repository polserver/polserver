/** @file
 *
 * @par History
 */


#ifndef BENCHMARKSTATS_H
#define BENCHMARKSTATS_H

#include <string>
#include <vector>

#include "clib/rawtypes.h"


namespace Pol::Core
{
/// What Run_Benchmark() measured of one version. One entry per measured run in each list.
struct BenchmarkSamples
{
  std::string name;
  std::vector<double> times_us;
  std::vector<u64> instructions;
  double elapsed_us = 0;
  unsigned errors = 0;
};

struct BenchmarkStats
{
  std::string name;
  double median_us;
  double min_us;
  double avg_us;
  double max_us;
  double instructions;  // median
  double relative;      // median_us divided by that of the fastest version
  double elapsed_us;
  double clock_us;  // elapsed_us of one run
  unsigned errors;
  double lower_quartile_us;
  double upper_quartile_us;
  bool like_fastest;  // the difference to the fastest version may be noise
};

/// Fastest median first; equal medians keep their order. Every version needs at least one run.
std::vector<BenchmarkStats> benchmark_stats( const std::vector<BenchmarkSamples>& samples );

/// A text table with one line per version, in the order given.
std::string benchmark_report( const std::vector<BenchmarkStats>& stats );
}  // namespace Pol::Core

#endif
