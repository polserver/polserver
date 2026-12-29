/** @file
 *
 * @par History
 */


#ifndef SCRIPTBENCHMARK_H
#define SCRIPTBENCHMARK_H

namespace Pol
{
namespace Bscript
{
class BObjectImp;
}
namespace Core
{
class UOExecutor;

/**
 * Checks the parameters of Run_Benchmark() and starts it. Returns an error, or a continuation that
 * calls the first of the script's functions. The last one of those answers with the result struct.
 */
Bscript::BObjectImp* start_benchmark( UOExecutor& ex, Bscript::BObjectImp* functions,
                                      Bscript::BObjectImp* options );
}  // namespace Core
}  // namespace Pol

#endif
