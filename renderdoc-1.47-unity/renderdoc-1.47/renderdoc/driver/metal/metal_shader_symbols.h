#pragma once
#include <memory>
#include <mutex>
#include "metal_common.h"

// Retain the exact source/options used for Unity's runtime Metal library even after the
// application releases its MTLLibrary. Functions and opt-in pipelines share this snapshot.
struct MetalSymbolLibrary
{
  rdcstr source, flags;
  bytebuf binary;
  rdcstr error;
  bool attempted = false;
  std::mutex lock;
};
struct MetalShaderSymbolRecord
{
  rdcstr shaderName, error;
  bytebuf binary;
};
class RDCFile;
std::shared_ptr<MetalSymbolLibrary> MetalSnapshotLibrary(NS::String *source, MTL::CompileOptions *options);
bool MetalBuildShaderSymbols(const rdcstr &source,const rdcstr &flags,const rdcstr &filename,
                              bytebuf &binary,rdcstr &error);
extern "C" uint32_t RENDERDOC_Metal_SetShaderDebugSymbols(const char *name,uint32_t enabled);
