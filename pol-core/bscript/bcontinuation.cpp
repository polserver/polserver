#include "bscript/bcontinuation.h"
#include "bscript/bfuncref.h"
#include "bscript/executor.h"


namespace Pol::Bscript
{
BContinuation::BContinuation( BObjectRef funcref, BObjectRefVec args,
                              ContinuationCallbackWrapper wrapper, void* wrapperData )
    : BObjectImp( BObjectImp::OTContinuation ),
      funcref_( std::move( funcref ) ),
      wrapper_( wrapper ),
      wrapperData_( wrapperData ),
      args( std::move( args ) )
{
}

BContinuation::~BContinuation()
{
  wrapper_.free( wrapperData_ );
}

BObjectImp* BContinuation::continueWith( Executor& exec, BObjectRef result )
{
  return wrapper_.call( exec, this, wrapperData_, std::move( result ) );
}

BFunctionRef* BContinuation::func()
{
  return funcref_->impptr<BFunctionRef>();
}

BObjectRefVec BContinuation::take_args()
{
  BObjectRefVec empty = std::move( args );
  args.clear();
  empty.clear();
  return empty;
}

BObjectImp* BContinuation::copy() const
{
  return nullptr;
}

size_t BContinuation::sizeEstimate() const
{
  return sizeof( BContinuation ) + wrapper_.size();
}

std::string BContinuation::getStringRep() const
{
  return "<continuation>";
}
}  // namespace Pol::Bscript
