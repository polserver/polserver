#pragma once

#include "bscript/bobject.h"
#include "bscript/bobjectimp.h"
#include "bscript/exectype.h"


namespace Pol::Bscript
{
class Executor;
class BContinuation;
class BFunctionRef;

struct ContinuationCallbackWrapper
{
  BObjectImp* ( *call )( Executor&, BContinuation*, void* /*wrapper data*/, BObjectRef /*result*/ );
  void ( *free )( void* );
  size_t ( *size )();
};

class BContinuation : public BObjectImp
{
public:
  BContinuation( BObjectRef funcref, BObjectRefVec args, ContinuationCallbackWrapper wrapper,
                 void* wrapperData );
  ~BContinuation() override;

  BObjectImp* continueWith( Executor& exec, BObjectRef result );
  BFunctionRef* func();
  // An empty list for the arguments of the next call. It has the memory of the previous one.
  BObjectRefVec take_args();

  BObjectImp* copy() const override;
  size_t sizeEstimate() const override;
  std::string getStringRep() const override;

private:
  BObjectRef funcref_;
  ContinuationCallbackWrapper wrapper_;
  void* wrapperData_;

public:
  BObjectRefVec args;
};
}  // namespace Pol::Bscript
