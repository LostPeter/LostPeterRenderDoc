#pragma once
#include "metal_types.h"

struct MetalFunctionConstant
{
  uint64_t type = 0, index = 0;
  bool byName = false;
  rdcstr name;
  bytebuf data;
};
DECLARE_REFLECTION_STRUCT(MetalFunctionConstant);

void MetalHookFunctionConstants();
rdcarray<MetalFunctionConstant> MetalGetFunctionConstants(MTL::FunctionConstantValues *values);
MTL::FunctionConstantValues *MetalMakeFunctionConstants(const rdcarray<MetalFunctionConstant> &constants);
