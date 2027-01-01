#include "pol/dap/handles.h"

#include "bscript/buninit.h"
#include "bscript/eprog.h"
#include "bscript/executor.inl.h"
#include "bscript/objmembers.h"
#include "clib/strutil.h"
#include "pol/uoexec.h"


namespace Pol::Network::DAP
{
using namespace Bscript;

Handles::Handles() : _nextHandle( START_HANDLE ) {}

void Handles::reset()
{
  _nextHandle = START_HANDLE;
  _handleMap.clear();
}

int Handles::create( const Reference& value )
{
  int handle = _nextHandle++;
  _handleMap.insert( { handle, value } );
  return handle;
}

Reference* Handles::get( int handle )
{
  auto iter = _handleMap.find( handle );
  if ( iter != _handleMap.end() )
  {
    return &iter->second;
  }
  return nullptr;
}

BObjectRef Handles::set_index_or_member( const BObjectRef& objref, const std::string& key,
                                         BObjectRef& value )
{
  auto impptr = objref->impptr();

  if ( impptr != nullptr )
  {
    if ( impptr->isa( BObjectImp::OTStruct ) )
    {
      BStruct* bstruct = static_cast<BStruct*>( impptr );
      bstruct->addMember( key.c_str(), value );
      return value;
    }
    if ( impptr->isa( BObjectImp::OTDictionary ) )
    {
      BDictionary* dict = static_cast<BDictionary*>( impptr );
      dict->addMember( key.c_str(), value );
      return value;
    }
    if ( impptr->isa( BObjectImp::OTArray ) )
    {
      ObjArray* objarr = static_cast<ObjArray*>( impptr );
      auto index = strtoul( key.c_str(), nullptr, 0 );
      objarr->ref_arr.at( index ) = value;
      return value;
    }
    if ( impptr->isa( BObjectImp::OTApplicObj ) )
    {
      impptr->set_member( key.c_str(), value->impptr(), true );
      return impptr->get_member( key.c_str() );
    }
  }
  return BObjectRef( UninitObject::create() );
}

dap::array<dap::Variable> Handles::to_variables( const BObjectRef& objref )
{
  dap::array<dap::Variable> variables;
  auto impptr = objref->impptr();

  if ( impptr != nullptr )
  {
    if ( impptr->isa( BObjectImp::OTStruct ) )
    {
      BStruct* bstruct = static_cast<BStruct*>( impptr );

      for ( const auto& content : bstruct->contents() )
      {
        dap::Variable current_var;
        current_var.name = content.first;
        set_response_details( content.second, current_var );
        variables.push_back( current_var );
      }
    }
    else if ( impptr->isa( BObjectImp::OTDictionary ) )
    {
      BDictionary* dict = static_cast<BDictionary*>( impptr );
      for ( const auto& content : dict->contents() )
      {
        dap::Variable current_var;
        current_var.name = content.first->getStringRep();
        set_response_details( content.second, current_var );
        variables.push_back( current_var );
      }
    }
    else if ( impptr->isa( BObjectImp::OTArray ) )
    {
      ObjArray* objarr = static_cast<ObjArray*>( impptr );
      size_t index = 1;
      for ( const auto& content : objarr->ref_arr )
      {
        dap::Variable current_var;
        current_var.name = Clib::tostring( index++ );
        set_response_details( content, current_var );
        variables.push_back( current_var );
      }
    }
    else if ( impptr->isa( BObjectImp::OTApplicObj ) )
    {
      for ( int i = 0; i < Bscript::n_objmembers; ++i )
      {
        const auto& object_member = Bscript::object_members[i];
        auto member_value = impptr->get_member_id( object_member.id );
        if ( !member_value->isa( BObjectImp::BObjectType::OTUninit ) )
        {
          dap::Variable variable;
          variable.name = object_member.code;
          set_response_details( member_value, variable );
          variables.push_back( variable );
        }
      }

      std::sort( variables.begin(), variables.end(),
                 []( const auto& a, const auto& b ) { return a.name < b.name; } );
    }
  }
  return variables;
}

FrameReference::FrameReference( Core::UOExecutor* uoexec, size_t frameId ) : contents()
{
  if ( frameId > uoexec->ControlStack.size() )
  {
    throw std::runtime_error( "Invalid frame id" );
  }

  // Frame ids count up from the outermost frame, 0, so the innermost one is the stack size.
  size_t currentFrameId = uoexec->ControlStack.size() + 1;
  uoexec->walkCallStack(
      [&]( EScriptProgram* prog, unsigned PC, BObjectRefVec* locals )
      {
        if ( --currentFrameId != frameId || locals == nullptr || !prog->has_debug_info( PC ) )
          return;

        auto names = prog->local_var_names( PC, locals->size() );
        // Outer blocks last, so a shadowed name shows the outer value as it always has.
        for ( size_t slot = names.size(); slot-- > 0; )
        {
          if ( names[slot] != nullptr )
            contents[*names[slot]] = &( *locals )[slot];
        }
      } );
}

GlobalReference::GlobalReference( Core::UOExecutor* uoexec ) : contents()
{
  // Names and values both come from the executor as it stands, which during an external call is
  // the callee's program and the callee's globals.
  const EScriptProgram* prog = uoexec->prog();
  BObjectRefVec::iterator itr = uoexec->Globals2->begin(), end = uoexec->Globals2->end();

  for ( unsigned idx = 0; itr != end; ++itr, ++idx )
  {
    if ( prog->globalvarnames.size() > idx )
    {
      contents[prog->globalvarnames[idx]] = &( *itr );
    }
  }
}
}  // namespace Pol::Network::DAP
