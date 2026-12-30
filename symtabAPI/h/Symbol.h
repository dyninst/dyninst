/*
 * See the dyninst/COPYRIGHT file for copyright information.
 * 
 * We provide the Paradyn Tools (below described as "Paradyn")
 * on an AS IS basis, and do not warrant its validity or performance.
 * We reserve the right to update, modify, or discontinue this
 * software at any time.  We shall have no obligation to supply such
 * updates or modifications or any other form of support to you.
 * 
 * By your use of Paradyn, you understand and agree that we (or any
 * other person or entity with proprietary rights in Paradyn) are
 * under no obligation to provide either maintenance services,
 * update services, notices of latent defects, or correction of
 * defects for Paradyn.
 * 
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 * 
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 * 
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

/************************************************************************
 * $Id: Symbol.h,v 1.20 2008/11/03 15:19:24 jaw Exp $
 * Symbol.h: symbol table objects.
************************************************************************/

#if !defined(_Symbol_h_)
#define _Symbol_h_


/************************************************************************
 * header files.
************************************************************************/

#include "symutil.h"
#include "Annotatable.h"
#include <iosfwd>
#include <string>
#include <vector>
#include <boost/shared_ptr.hpp>

#ifndef CASE_RETURN_STR
#define CASE_RETURN_STR(x) case x: return #x
#endif


namespace Dyninst{
namespace SymtabAPI{

class Module;
class typeCommon;
class localVarCollection;
class Region;
class Aggregate;
class Function;
class Variable;
class Type;
class typeCollection;
class Symtab;

/************************************************************************
 * class Symbol
************************************************************************/

class DYNINST_EXPORT Symbol : public AnnotatableSparse
{
   friend class typeCommon;
   friend class Symtab;
   friend class Object;
   friend class Aggregate;
   friend class relocationEntry;

   public:

   enum SymbolType {
      ST_UNKNOWN,
      ST_FUNCTION,
      ST_OBJECT,
      ST_MODULE,
      ST_SECTION,
      ST_TLS,
      ST_DELETED,
      ST_INDIRECT,
      ST_CODE,
      ST_NOTYPE
   };

   static const char *symbolType2Str(SymbolType t);

   enum SymbolLinkage {
      SL_UNKNOWN,
      SL_GLOBAL,
      SL_LOCAL,
      SL_WEAK,
      SL_UNIQUE
   };

   static const char *symbolLinkage2Str(SymbolLinkage t);

   enum SymbolVisibility {
       SV_UNKNOWN,
       SV_DEFAULT,
       SV_INTERNAL,
       SV_HIDDEN,
       SV_PROTECTED
   };
   static const char *symbolVisibility2Str(SymbolVisibility t);

   Symbol();

   static Symbol *magicEmitElfSymbol();

   Symbol (const std::string& name,
                         SymbolType t,
                         SymbolLinkage l,
                         SymbolVisibility v,
                         Offset o,
                         Module *module = NULL, 
                         Region *r = NULL, 
                         unsigned s = 0,
                         bool d = false,
                         bool a = false,
			 int index= -1,
			 int strindex = -1,
                         bool cs = false);
   ~Symbol();
   Symbol(const Symbol&) = default;

   bool          operator== (const Symbol &) const;

   /***********************************************************
     Name Output Functions
    ***********************************************************/		
   std::string      getMangledName () const { return mangledName_; }
   std::string      getPrettyName() const;
   std::string      getTypedName() const;

   std::string      getCloneSuffix() const  {return getCloneSuffix(getMangledName());}
   std::string      getVersionSuffix() const  {return getVersionSuffix(getMangledName());}
   bool             isClone() const  {return isClone(getMangledName());}
   bool             isColdClone() const  {return isColdClone(getMangledName());}
   static std::string   getCloneSuffix(const std::string& s);
   static std::string   getVersionSuffix(const std::string& s);
   static bool          isClone(const std::string& s) {return s.find('.') != std::string::npos;}
   static bool          isColdClone(const std::string& s);

   Module *getModule() const { return module_; } 
   Symtab *getSymtab() const;
   SymbolType getType () const { return type_; }
   SymbolLinkage getLinkage () const { return linkage_; }
   Offset getOffset() const { return offset_; }
   Offset getPtrOffset() const { return ptr_offset_; }
   Offset getLocalTOC() const { return localTOC_; }
   unsigned getSize() const { return size_; }
   Region *getRegion() const { return region_; }

   bool isInDynSymtab() const { return (type_ != ST_DELETED) && isDynamic_ && !isDebug_; }
   bool isInSymtab() const { return (type_ != ST_DELETED) && !isDynamic_ && !isDebug_; }
   bool isAbsolute() const { return isAbsolute_; }
   bool isDebug() const { return isDebug_; }
   bool isCommonStorage() const { return isCommonStorage_; }

   bool              isFunction()            const;
   bool              setFunction(Function * func);
   Function *        getFunction()           const;

   bool              isVariable()            const;
   bool              setVariable(Variable *var);
   Variable *        getVariable()           const;

   SymbolVisibility getVisibility() const { return visibility_; }

   // The st_other byte of the ELF symbol this was read from, or -1 for a
   // symbol that was not read from an ELF symbol table.  Besides the
   // visibility (getVisibility), it holds bits whose meaning depends on the
   // architecture, such as the local entry point of a ppc64 ELFv2 function.
   int getElfOther() const { return elfOther_; }
   void setElfOther(int other) { elfOther_ = other; }

   int getIndex() const { return index_; }
   bool setIndex(int index) { index_ = index; return true; }
   int getStrIndex() const { return strindex_; }
   bool setStrIndex(int strindex) { strindex_ = strindex; return true; }
   void setReferringSymbol (Symbol *referringSymbol);
   Symbol* getReferringSymbol () const;

   //////////////// Modification
   bool setOffset (Offset newOffset);
   bool setPtrOffset (Offset newOffset);
   bool setLocalTOC (Offset localTOC);
   bool setSize(unsigned ns);
   bool setRegion(Region *r);
   bool setModule(Module *mod);

   bool setMangledName(std::string name);

   bool setSymbolType(SymbolType sType);

   bool  setDynamic(bool d) { isDynamic_ = d; return true;}
   bool  setAbsolute(bool a) { isAbsolute_ = a; return true; }
   bool  setDebug(bool dbg) { isDebug_ = dbg; return true; }
   bool  setCommonStorage(bool cs) { isCommonStorage_ = cs; return true; }

   // ELF symbol versioning, for SymtabAPI and the rewriter only. The version
   // file name is the library that must provide this symbol's version (a
   // version requirement); it is empty for a symbol whose version, if any, is
   // defined by this file. The version names are the symbol's version first,
   // then any it inherits; they are empty for an unversioned symbol.
   void setVersionFileName(std::string fileName);
   void setVersions(std::vector<std::string> vers);
   void setVersionHidden() { versionHidden_ = true; }

   std::string const &getVersionFileName() const { return versionFileName_; }
   std::vector<std::string> const &getVersions() const { return verNames_; }
   bool  getVersionHidden() const { return versionHidden_; }

   friend
      std::ostream& operator<< (std::ostream &os, const Symbol &s);

   public:
   int getInternalType() const { return internal_type_; }
   void setInternalType(int i) { internal_type_ = i; }

   private:

   Module*       module_{nullptr};
   SymbolType    type_{ST_NOTYPE};
   int           internal_type_{0};
   SymbolLinkage linkage_{SL_UNKNOWN};
   SymbolVisibility visibility_{SV_UNKNOWN};
   Offset        offset_{0};
   Offset        ptr_offset_{0};  // Function descriptor offset.  Not available on all platforms.
   Offset        localTOC_{0};
   int           elfOther_{-1};
   Region*       region_{nullptr};
   Symbol* 	 referring_{nullptr};
   unsigned      size_{0};  // size of this symbol. This is NOT available on all platforms.

   bool          isDynamic_{false};
   bool          isAbsolute_{false};
   bool          isDebug_{false};

   Aggregate *   aggregate_{nullptr}; // Pointer to Function or Variable container, if appropriate.

   std::string mangledName_;

   int index_{-1};
   int strindex_{-1};

   bool          isCommonStorage_{false};

   std::string versionFileName_;
   std::vector<std::string> verNames_;

   bool versionHidden_{false};
};

class DYNINST_EXPORT LookupInterface 
{
   public:
      LookupInterface();
      virtual bool getAllSymbolsByType(std::vector<Symbol *> &ret,
            Symbol::SymbolType sType) = 0;
      virtual bool findSymbol(std::vector<Symbol *> &ret,
                                            const std::string& name,
                                            Symbol::SymbolType sType = Symbol::ST_UNKNOWN,
                                            NameType nameType = anyName,
                                            bool isRegex = false,
                                            bool checkCase = false,
                                            bool includeUndefined = false) = 0;
      virtual bool findType(boost::shared_ptr<Type>& type, std::string const& name) = 0;
      bool findType(Type*& t, std::string const& n) {
        boost::shared_ptr<Type> tp;
        auto r = findType(tp, n);
        t = tp.get();
        return r;
      }
      virtual bool findVariableType(boost::shared_ptr<Type>& type, std::string const& name)= 0;
      bool findVariableType(Type*& t, std::string const& n) {
        boost::shared_ptr<Type> tp;
        auto r = findVariableType(tp, n);
        t = tp.get();
        return r;
      }

      virtual ~LookupInterface();
};

DYNINST_EXPORT std::ostream& operator<< (std::ostream &os, const Symbol &s);

}//namespace SymtabAPI
}//namespace Dyninst

#endif /* !defined(_Symbol_h_) */
