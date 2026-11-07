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

#pragma once
#include "metal_common.h"
namespace RDMTL
{
struct SamplerDescriptor
{
  SamplerDescriptor() = default;
  SamplerDescriptor(MTL::SamplerDescriptor *desc);
  MTL::SamplerDescriptor *Make() const;
  uint32_t minFilter = 0, magFilter = 0, mipFilter = 0, maxAnisotropy = 1;
  uint32_t sAddressMode = 0, tAddressMode = 0, rAddressMode = 0, compareFunction = 0, borderColor = 0;
  bool normalizedCoordinates = true, lodAverage = false, supportArgumentBuffers = false;
  float lodMinClamp = 0, lodMaxClamp = 1000, lodBias = 0;
  rdcstr label;
};
struct StencilDescriptor
{
  uint32_t compareFunction = 7, stencilFailure = 0, depthFailure = 0, depthStencilPass = 0;
  uint32_t readMask = 0xff, writeMask = 0xff;
};
struct DepthStencilDescriptor
{
  DepthStencilDescriptor() = default;
  DepthStencilDescriptor(MTL::DepthStencilDescriptor *desc);
  MTL::DepthStencilDescriptor *Make() const;
  uint32_t depthCompareFunction = 7;
  bool depthWriteEnabled = false;
  StencilDescriptor front, back;
  rdcstr label;
};
}
DECLARE_REFLECTION_STRUCT(RDMTL::SamplerDescriptor);
DECLARE_REFLECTION_STRUCT(RDMTL::StencilDescriptor);
DECLARE_REFLECTION_STRUCT(RDMTL::DepthStencilDescriptor);
class WrappedMTLSamplerState : public WrappedMTLObject
{
public:
  WrappedMTLSamplerState(MTL::SamplerState *real, ResourceId id, WrappedMTLDevice *device);
  RDMTL::SamplerDescriptor descriptor;
  enum { TypeEnum = eResSamplerState };
};
class WrappedMTLDepthStencilState : public WrappedMTLObject
{
public:
  WrappedMTLDepthStencilState(MTL::DepthStencilState *real, ResourceId id, WrappedMTLDevice *device);
  RDMTL::DepthStencilDescriptor descriptor;
  enum { TypeEnum = eResDepthStencilState };
};
