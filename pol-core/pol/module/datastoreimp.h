/** @file
 *
 * @par History
 */


#ifndef DATASTOREIMP_H
#define DATASTOREIMP_H

#include "bscript/bapplicobj.h"
#include "clib/maputil.h"
#include "clib/refptr.h"

#include "pol/proplist.h"

#include <map>
#include <string>

namespace Pol
{
namespace Clib
{
class ConfigElem;
class ConfigFile;
class StreamWriter;
}  // namespace Clib
namespace Plib
{
class Package;
}
namespace Module
{
class DataStoreFile;
class DataFileElement final : public ref_counted
{
public:
  DataFileElement();
  explicit DataFileElement( Clib::ConfigElem& elem,
                            const Core::PropertyList::OwnerName& owner = {} );
  void printOn( Clib::StreamWriter& sw ) const;

  Core::PropertyList proplist;
};
using DataFileElementRef = ref_ptr<DataFileElement>;

// const int DF_KEYTYPE_STRING = 0x00; // currently unneeded
const int DF_KEYTYPE_INTEGER = 0x01;

class DataFileContents final : public ref_counted
{
public:
  DataFileContents( DataStoreFile* dsf );
  ~DataFileContents() override;
  size_t estimateSize() const;

  void load( Clib::ConfigFile& cf );
  void save( Clib::StreamWriter& sw );

  Bscript::BObjectImp* methodCreateElement( int key );
  Bscript::BObjectImp* methodCreateElement( const std::string& key );

  Bscript::BObjectImp* methodFindElement( int key );
  Bscript::BObjectImp* methodFindElement( const std::string& key );

  Bscript::BObjectImp* methodDeleteElement( int key );
  Bscript::BObjectImp* methodDeleteElement( const std::string& key );

  Bscript::BObjectImp* methodKeys() const;

  DataStoreFile* dsf;
  bool dirty;

private:
  using ElementsByString = std::map<std::string, DataFileElementRef, Clib::ci_cmp_pred>;
  using ElementsByInteger = std::map<int, DataFileElementRef>;

  ElementsByString elements_by_string;
  ElementsByInteger elements_by_integer;
};
using DataFileContentsRef = ref_ptr<DataFileContents>;


using DataFileRefObjImpBase = Bscript::BApplicObj<DataFileContentsRef>;

class DataFileRefObjImp final : public DataFileRefObjImpBase
{
public:
  explicit DataFileRefObjImp( DataFileContentsRef dfref );

  const char* typeOf() const override;
  u8 typeOfInt() const override;
  Bscript::BObjectImp* copy() const override;

  Bscript::BObjectImp* call_method( const char* methodname, Bscript::Executor& ex ) override;
  Bscript::BObjectImp* call_method_id( const int id, Bscript::Executor& ex,
                                       bool forcebuiltin = false ) override;
};


class DataFileElemObj
{
public:
  DataFileElemObj( DataFileContentsRef dfcontents, DataFileElementRef dfelem )
      : dfcontents( std::move( dfcontents ) ), dfelem( std::move( dfelem ) )
  {
  }

public:
  DataFileContentsRef dfcontents;
  DataFileElementRef dfelem;
};

using DataElemRefObjImpBase = Bscript::BApplicObj<DataFileElemObj>;
class DataElemRefObjImp final : public DataElemRefObjImpBase
{
public:
  DataElemRefObjImp( DataFileContentsRef dfcontents, DataFileElementRef dflem );
  const char* typeOf() const override;
  u8 typeOfInt() const override;
  Bscript::BObjectImp* copy() const override;

  Bscript::BObjectImp* call_method( const char* methodname, Bscript::Executor& ex ) override;
  Bscript::BObjectImp* call_method_id( const int id, Bscript::Executor& ex,
                                       bool forcebuiltin = false ) override;
};

class DataStoreFile
{
public:
  explicit DataStoreFile( Clib::ConfigElem& elem );
  DataStoreFile( const std::string& descriptor, const Plib::Package* pkg, const std::string& name,
                 int flags );
  ~DataStoreFile();
  size_t estimateSize() const;
  bool loaded() const;
  void load();
  /// Create the ds/ subdirectory this file's generations live in, if it is not there yet.
  ///
  /// Separate from save() because two datafiles of one package share a directory, and a world
  /// save formats the datafiles on several threads at once - std::filesystem::create_directories
  /// is not something to race on the same path.
  void ensure_directory() const;
  void save() const;
  std::string filename() const;
  std::string filename( unsigned ver ) const;
  void printOn( Clib::StreamWriter& sw ) const;

  std::string descriptor;
  std::string name;

  std::string pkgname;
  const Plib::Package* pkg;
  unsigned version;
  unsigned oldversion;
  int flags;
  bool unload;

  unsigned delversion;

  DataFileContentsRef dfcontents;
};
}  // namespace Module
}  // namespace Pol

#endif
