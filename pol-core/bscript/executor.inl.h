#ifndef BSCRIPT_EXECUTOR_INL_H
#define BSCRIPT_EXECUTOR_INL_H

#include "bscript/bcontinuation.h"
#include "bscript/berror.h"
#include "bscript/bfuncref.h"
#include "bscript/bobject.h"
#include "bscript/buninit.h"
#include "bscript/eprog.h"
#include "bscript/executor.h"

#include <ranges>

namespace Pol::Bscript
{
template <typename Callback>
struct CallbackData
{
  CallbackData( Callback&& callback ) : callback( std::move( callback ) ) {}

  CallbackData( const CallbackData& data ) = delete;
  CallbackData& operator=( const CallbackData& data ) = delete;
  CallbackData( CallbackData&& data ) = default;
  CallbackData& operator=( CallbackData&& data ) = default;
  ~CallbackData() = default;


  static BObjectImp* call( Executor& exec, BContinuation* continuation, void* data,
                           BObjectRef result )
  {
    CallbackData* cbData = static_cast<CallbackData*>( data );

    return cbData->callback( exec, continuation, result );
  }

  static void free( void* data )
  {
    CallbackData* cbData = static_cast<CallbackData*>( data );

    delete cbData;
  }

  static size_t size() { return sizeof( CallbackData ); }

private:
  Callback callback;
};

// returns BError* or BContinuation*
template <typename Callback>
BObjectImp* Executor::makeContinuation( BObjectRef funcref, Callback&& callback,
                                        BObjectRefVec args )
{
  auto* func = funcref->impptr_if<BFunctionRef>();
  if ( !func )
    return new BError( "Invalid parameter type" );

  // Add function arguments to value stack. Add arguments if there are not enough.  Remove if
  // there are too many
  while ( func->numParams() > static_cast<int>( args.size() ) )
  {
    args.emplace_back( UninitObject::create() );
  }

  // Resize args only for non-varadic functions
  if ( !func->variadic() )
    args.resize( func->numParams() );

  CallbackData<Callback>* details = new CallbackData<Callback>( std::move( callback ) );

  return new BContinuation(
      std::move( funcref ), std::move( args ),
      { CallbackData<Callback>::call, CallbackData<Callback>::free, CallbackData<Callback>::size },
      std::move( details ) );
}
}  // namespace Pol::Bscript

template <typename Callback>
inline void Pol::Bscript::Executor::walkCallStack( Callback&& callback )
{
  EScriptProgram* prog = prog_.get();
  callback( prog, PC, Locals2 );

  // ins_makelocal saves the caller's locals only when there were any, so the program-level frame
  // at the bottom has no entry and upperLocals2 runs out there.
  auto locals = upperLocals2.rbegin();
  for ( auto& call : ControlStack | std::views::reverse )
  {
    // A frame that entered an external call saved the program it was running.
    if ( call.ExternalContext.has_value() )
      prog = call.ExternalContext->Program.get();
    BObjectRefVec* frame_locals = nullptr;
    if ( locals != upperLocals2.rend() )
      frame_locals = *locals++;
    callback( prog, call.PC, frame_locals );
  }
}

#endif
