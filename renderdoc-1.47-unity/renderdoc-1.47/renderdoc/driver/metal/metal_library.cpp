/******************************************************************************
 * The MIT License (MIT)
 *
 * Copyright (c) 2022-2026 Baldur Karlsson
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 ******************************************************************************/

#include "metal_library.h"
#include "metal_device.h"
#include "metal_function.h"

WrappedMTLLibrary::WrappedMTLLibrary(MTL::Library *realMTLLibrary, ResourceId objId,
                                     WrappedMTLDevice *wrappedMTLDevice)
    : WrappedMTLObject(realMTLLibrary, objId, wrappedMTLDevice, wrappedMTLDevice->GetStateRef())
{
  if(realMTLLibrary && objId != ResourceId())
    AllocateObjCBridge(this);
}

template <typename SerialiserType>
bool WrappedMTLLibrary::Serialise_newFunctionWithName(SerialiserType &ser,
                                                      WrappedMTLFunction *function,
                                                      NS::String *FunctionName)
{
  SERIALISE_ELEMENT_LOCAL(Library, this);
  SERIALISE_ELEMENT_LOCAL(Function, GetResID(function)).TypedAs("MTLFunction"_lit);
  SERIALISE_ELEMENT(FunctionName).Important();

  SERIALISE_CHECK_READ_ERRORS();

  // TODO: implement RD MTL replay
  if(IsReplayingAndReading())
  {
    MTL::Function *realMTLFunction = Unwrap(Library)->newFunction(FunctionName);
    if(!realMTLFunction)
    {
      RDCERR("Cannot recreate Metal function %s", FunctionName->utf8String());
      return false;
    }
    WrappedMTLFunction *wrappedMTLFunction;
    GetResourceManager()->WrapResource(Function, realMTLFunction, wrappedMTLFunction);
    wrappedMTLFunction->libraryId = GetResID(Library);
    m_Device->AddResource(Function, ResourceType::Shader, "Function");
    m_Device->DerivedResource(Library, Function);
  }
  return true;
}

WrappedMTLFunction *WrappedMTLLibrary::newFunctionWithName(NS::String *functionName)
{
  MTL::Function *realMTLFunction;
  SERIALISE_TIME_CALL(realMTLFunction = Unwrap(this)->newFunction(functionName));
  if(!realMTLFunction)
    return NULL;

  WrappedMTLFunction *wrappedMTLFunction;
  ResourceId id =
      GetResourceManager()->WrapResource(ResourceId(), realMTLFunction, wrappedMTLFunction);

  wrappedMTLFunction->libraryId=GetResID(this);
  wrappedMTLFunction->symbolLibrary=symbolLibrary;
  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLLibrary_newFunctionWithName);
      Serialise_newFunctionWithName(ser, wrappedMTLFunction, functionName);
      chunk = scope.Get();
    }
    MetalResourceRecord *record = GetResourceManager()->AddResourceRecord(wrappedMTLFunction);
    record->AddChunk(chunk);
    record->AddParent(GetRecord(this));
  }
  else
  {
    // TODO: implement RD MTL replay
  }
  return wrappedMTLFunction;
}

INSTANTIATE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLLibrary, WrappedMTLFunction *function,
                                            newFunctionWithName, NS::String *functionName);

template <typename SerialiserType>
bool WrappedMTLLibrary::Serialise_newFunctionWithConstants(SerialiserType &ser,
    WrappedMTLFunction *function, NS::String *name, rdcarray<MetalFunctionConstant> &constants)
{
  SERIALISE_ELEMENT_LOCAL(Library, this);
  SERIALISE_ELEMENT_LOCAL(Function, GetResID(function)).TypedAs("MTLFunction"_lit);
  SERIALISE_ELEMENT(name).Important();
  SERIALISE_ELEMENT(constants).Important();
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!Library || !name) return false;
    MTL::FunctionConstantValues *values = MetalMakeFunctionConstants(constants);
    if(!values) { RDCERR("Invalid Metal function constants"); return false; }
    NS::Error *error = NULL;
    MTL::Function *real = Unwrap(Library)->newFunction(name, values, &error);
    values->release();
    if(!real)
    {
      RDCERR("Cannot specialise Metal function %s: %s", name->utf8String(),
          error ? error->localizedDescription()->utf8String() : "unknown error");
      return false;
    }
    WrappedMTLFunction *wrapped = NULL;
    GetResourceManager()->WrapResource(Function, real, wrapped);
    wrapped->libraryId = GetResID(Library);
    wrapped->specialised = true;
    wrapped->constants = constants;
    m_Device->AddResource(Function, ResourceType::Shader, "Specialised Function");
    m_Device->DerivedResource(Library, Function);
  }
  return true;
}

WrappedMTLFunction *WrappedMTLLibrary::newFunctionWithConstants(NS::String *name,
    MTL::FunctionConstantValues *values, NS::Error **error)
{
  rdcarray<MetalFunctionConstant> constants = MetalGetFunctionConstants(values);
  for(const auto &constant : constants)
    if(constant.data.empty()) RDCFATAL("Metal function constant type %llu is not captured", constant.type);
  MTL::Function *real = NULL;
  SERIALISE_TIME_CALL(real = Unwrap(this)->newFunction(name, values, error));
  if(!real) return NULL;
  WrappedMTLFunction *function = NULL;
  GetResourceManager()->WrapResource(ResourceId(), real, function);
  function->libraryId = GetResID(this);
  function->symbolLibrary=symbolLibrary;
  function->specialised = true;
  function->constants = constants;
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLLibrary_newFunctionWithName_constantValues);
    Serialise_newFunctionWithConstants(ser, function, name, constants);
    MetalResourceRecord *record = GetResourceManager()->AddResourceRecord(function);
    record->AddChunk(scope.Get());
    record->AddParent(GetRecord(this));
  }
  return function;
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLLibrary, bool, newFunctionWithConstants,
    WrappedMTLFunction *function, NS::String *name, rdcarray<MetalFunctionConstant> &constants);
