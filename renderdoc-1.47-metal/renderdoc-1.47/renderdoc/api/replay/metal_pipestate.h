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
#include "common_pipestate.h"

namespace MetalPipe
{
DOCUMENT("A Metal buffer binding, including setVertexBytes/setFragmentBytes data.");
struct BufferBinding
{
  bool operator<(const BufferBinding &o) const
  {
    if(!(slot == o.slot)) return slot < o.slot;
    if(!(buffer == o.buffer)) return buffer < o.buffer;
    if(!(inlineData == o.inlineData)) return inlineData < o.inlineData;
    return false;
  }
  bool operator==(const BufferBinding &o) const { return slot == o.slot && buffer == o.buffer && inlineData == o.inlineData; }
  DOCUMENT(""); uint32_t slot = 0;
  DOCUMENT(""); BoundVBuffer buffer;
  DOCUMENT(""); bytebuf inlineData;
};
DOCUMENT("A texture bound to a Metal shader stage.");
struct TextureBinding
{
  bool operator<(const TextureBinding &o) const
  {
    if(!(slot == o.slot)) return slot < o.slot;
    if(!(resource == o.resource)) return resource < o.resource;
    return false;
  }
  bool operator==(const TextureBinding &o) const { return slot == o.slot && resource == o.resource; }
  DOCUMENT(""); uint32_t slot = 0;
  DOCUMENT(""); ResourceId resource;
};
DOCUMENT("A sampler bound independently from Metal textures.");
struct SamplerBinding
{
  bool operator<(const SamplerBinding &o) const
  {
    if(!(slot == o.slot)) return slot < o.slot;
    if(!(descriptor == o.descriptor)) return descriptor < o.descriptor;
    return false;
  }
  bool operator==(const SamplerBinding &o) const { return slot == o.slot && descriptor == o.descriptor; }
  DOCUMENT(""); uint32_t slot = 0;
  DOCUMENT(""); SamplerDescriptor descriptor;
};
DOCUMENT("A Metal vertex or fragment function and its encoder bindings.");
struct Shader
{
  DOCUMENT(""); ResourceId function;
  DOCUMENT(""); rdcstr entryPoint;
  DOCUMENT(""); rdcarray<BufferBinding> buffers;
  DOCUMENT(""); rdcarray<TextureBinding> textures;
  DOCUMENT(""); rdcarray<SamplerBinding> samplers;
};
DOCUMENT("An attribute in MTLVertexDescriptor, preserving its native Metal format.");
struct VertexAttribute
{
  bool operator<(const VertexAttribute &o) const
  {
    if(!(index == o.index)) return index < o.index;
    if(!(bufferSlot == o.bufferSlot)) return bufferSlot < o.bufferSlot;
    if(!(byteOffset == o.byteOffset)) return byteOffset < o.byteOffset;
    if(!(format == o.format)) return format < o.format;
    return false;
  }
  bool operator==(const VertexAttribute &o) const { return index == o.index && bufferSlot == o.bufferSlot && byteOffset == o.byteOffset && format == o.format; }
  DOCUMENT(""); uint32_t index = 0;
  DOCUMENT(""); uint32_t bufferSlot = 0;
  DOCUMENT(""); uint64_t byteOffset = 0;
  DOCUMENT(""); rdcstr format;
};
DOCUMENT("A buffer layout in MTLVertexDescriptor.");
struct VertexLayout
{
  bool operator<(const VertexLayout &o) const
  {
    if(!(slot == o.slot)) return slot < o.slot;
    if(!(stride == o.stride)) return stride < o.stride;
    if(!(stepRate == o.stepRate)) return stepRate < o.stepRate;
    if(!(stepFunction == o.stepFunction)) return stepFunction < o.stepFunction;
    return false;
  }
  bool operator==(const VertexLayout &o) const { return slot == o.slot && stride == o.stride && stepRate == o.stepRate && stepFunction == o.stepFunction; }
  DOCUMENT(""); uint32_t slot = 0;
  DOCUMENT(""); uint64_t stride = 0;
  DOCUMENT(""); uint64_t stepRate = 1;
  DOCUMENT(""); rdcstr stepFunction;
};
DOCUMENT("Metal encoder rasterization state. Defaults are reset for each render pass.");
struct Rasterizer
{
  DOCUMENT(""); rdcstr cullMode = "MTLCullModeNone";
  DOCUMENT(""); rdcstr winding = "MTLWindingClockwise";
  DOCUMENT(""); rdcstr fillMode = "MTLTriangleFillModeFill";
  DOCUMENT(""); rdcstr depthClipMode = "MTLDepthClipModeClip";
  DOCUMENT(""); Viewport viewport;
  DOCUMENT(""); Scissor scissor;
  DOCUMENT(""); float depthBias = 0, slopeScale = 0, depthBiasClamp = 0;
};
DOCUMENT("One face of a Metal depth/stencil descriptor with dynamic reference value.");
struct StencilFace
{
  DOCUMENT(""); CompareFunction compare = CompareFunction::AlwaysTrue;
  DOCUMENT(""); rdcstr failOperation = "MTLStencilOperationKeep";
  DOCUMENT(""); rdcstr depthFailOperation = "MTLStencilOperationKeep";
  DOCUMENT(""); rdcstr passOperation = "MTLStencilOperationKeep";
  DOCUMENT(""); uint32_t readMask = ~0U, writeMask = ~0U, reference = 0;
};
DOCUMENT("The Metal depth/stencil object and encoder dynamic stencil references.");
struct DepthStencil
{
  DOCUMENT(""); ResourceId state;
  DOCUMENT(""); CompareFunction depthCompare = CompareFunction::AlwaysTrue;
  DOCUMENT(""); bool depthWrite = false;
  DOCUMENT(""); StencilFace front, back;
};
DOCUMENT("A color, depth or stencil attachment of the active MTLRenderPassDescriptor.");
struct Attachment
{
  bool operator<(const Attachment &o) const
  {
    if(!(name == o.name)) return name < o.name;
    if(!(resource == o.resource)) return resource < o.resource;
    if(!(resolveResource == o.resolveResource)) return resolveResource < o.resolveResource;
    if(!(mip == o.mip)) return mip < o.mip;
    if(!(slice == o.slice)) return slice < o.slice;
    if(!(depthPlane == o.depthPlane)) return depthPlane < o.depthPlane;
    if(!(resolveMip == o.resolveMip)) return resolveMip < o.resolveMip;
    if(!(resolveSlice == o.resolveSlice)) return resolveSlice < o.resolveSlice;
    if(!(resolveDepthPlane == o.resolveDepthPlane)) return resolveDepthPlane < o.resolveDepthPlane;
    if(!(loadAction == o.loadAction)) return loadAction < o.loadAction;
    if(!(storeAction == o.storeAction)) return storeAction < o.storeAction;
    if(!(storeOptions == o.storeOptions)) return storeOptions < o.storeOptions;
    if(!(clearColor.x == o.clearColor.x)) return clearColor.x < o.clearColor.x;
    if(!(clearColor.y == o.clearColor.y)) return clearColor.y < o.clearColor.y;
    if(!(clearColor.z == o.clearColor.z)) return clearColor.z < o.clearColor.z;
    if(!(clearColor.w == o.clearColor.w)) return clearColor.w < o.clearColor.w;
    if(!(clearDepth == o.clearDepth)) return clearDepth < o.clearDepth;
    if(!(clearStencil == o.clearStencil)) return clearStencil < o.clearStencil;
    return false;
  }
  bool operator==(const Attachment &o) const { return name == o.name && resource == o.resource && resolveResource == o.resolveResource && mip == o.mip && slice == o.slice && depthPlane == o.depthPlane && resolveMip == o.resolveMip && resolveSlice == o.resolveSlice && resolveDepthPlane == o.resolveDepthPlane && loadAction == o.loadAction && storeAction == o.storeAction && storeOptions == o.storeOptions && clearColor.x == o.clearColor.x && clearColor.y == o.clearColor.y && clearColor.z == o.clearColor.z && clearColor.w == o.clearColor.w && clearDepth == o.clearDepth && clearStencil == o.clearStencil; }
  DOCUMENT(""); rdcstr name;
  DOCUMENT(""); ResourceId resource, resolveResource;
  DOCUMENT(""); uint32_t mip = 0, slice = 0, depthPlane = 0;
  DOCUMENT(""); uint32_t resolveMip = 0, resolveSlice = 0, resolveDepthPlane = 0;
  DOCUMENT(""); rdcstr loadAction, storeAction, storeOptions;
  DOCUMENT(""); FloatVector clearColor;
  DOCUMENT(""); double clearDepth = 1;
  DOCUMENT(""); uint32_t clearStencil = 0;
};
DOCUMENT("Metal per-color-attachment blending and write mask.");
struct ColorBlend
{
  bool operator<(const ColorBlend &o) const
  {
    if(!(slot == o.slot)) return slot < o.slot;
    if(!(enabled == o.enabled)) return enabled < o.enabled;
    if(!(sourceRGB == o.sourceRGB)) return sourceRGB < o.sourceRGB;
    if(!(destinationRGB == o.destinationRGB)) return destinationRGB < o.destinationRGB;
    if(!(operationRGB == o.operationRGB)) return operationRGB < o.operationRGB;
    if(!(sourceAlpha == o.sourceAlpha)) return sourceAlpha < o.sourceAlpha;
    if(!(destinationAlpha == o.destinationAlpha)) return destinationAlpha < o.destinationAlpha;
    if(!(operationAlpha == o.operationAlpha)) return operationAlpha < o.operationAlpha;
    if(!(writeMask == o.writeMask)) return writeMask < o.writeMask;
    return false;
  }
  bool operator==(const ColorBlend &o) const { return slot == o.slot && enabled == o.enabled && sourceRGB == o.sourceRGB && destinationRGB == o.destinationRGB && operationRGB == o.operationRGB && sourceAlpha == o.sourceAlpha && destinationAlpha == o.destinationAlpha && operationAlpha == o.operationAlpha && writeMask == o.writeMask; }
  DOCUMENT(""); uint32_t slot = 0;
  DOCUMENT(""); bool enabled = false;
  DOCUMENT(""); rdcstr sourceRGB, destinationRGB, operationRGB;
  DOCUMENT(""); rdcstr sourceAlpha, destinationAlpha, operationAlpha;
  DOCUMENT(""); uint32_t writeMask = 0xf;
};
DOCUMENT("Structured local Metal graphics state at the selected replay event.");
struct State
{
  DOCUMENT(""); bool valid = false;
  DOCUMENT(""); uint32_t eventId = 0;
  DOCUMENT(""); ResourceId pipeline;
  DOCUMENT(""); rdcstr label;
  DOCUMENT(""); Shader vertex, fragment, compute;
  DOCUMENT(""); bool computeActive = false, dispatchUsesThreads = false;
  DOCUMENT(""); rdcarray<uint32_t> dispatchSize = {0, 0, 0};
  DOCUMENT(""); rdcarray<uint32_t> threadsPerThreadgroup = {0, 0, 0};
  DOCUMENT(""); rdcarray<uint64_t> threadgroupMemory;
  DOCUMENT(""); uint64_t threadExecutionWidth = 0, maxTotalThreadsPerThreadgroup = 0;
  DOCUMENT(""); uint64_t staticThreadgroupMemoryLength = 0;
  DOCUMENT(""); rdcstr dispatchType;
  DOCUMENT("Indirect dispatch argument buffer, if bound."); ResourceId indirectBuffer;
  DOCUMENT("Byte offset of the three uint32 group counts."); uint64_t indirectOffset = 0;
  DOCUMENT(""); rdcarray<VertexAttribute> attributes;
  DOCUMENT(""); rdcarray<VertexLayout> layouts;
  DOCUMENT(""); BoundVBuffer indexBuffer;
  DOCUMENT(""); Topology topology = Topology::Unknown;
  DOCUMENT(""); uint64_t count = 0, instances = 0, first = 0, baseInstance = 0;
  DOCUMENT(""); int64_t baseVertex = 0;
  DOCUMENT(""); bool indexed = false;
  DOCUMENT(""); Rasterizer rasterizer;
  DOCUMENT(""); DepthStencil depthStencil;
  DOCUMENT(""); FloatVector blendColor;
  DOCUMENT(""); rdcarray<Attachment> attachments;
  DOCUMENT(""); rdcarray<ColorBlend> blends;
  DOCUMENT(""); uint32_t sampleCount = 1, renderTargetArrayLength = 1;
  DOCUMENT(""); bool alphaToCoverage = false, alphaToOne = false, rasterizationEnabled = true;
};
}
DECLARE_REFLECTION_STRUCT(MetalPipe::BufferBinding);
DECLARE_REFLECTION_STRUCT(MetalPipe::TextureBinding);
DECLARE_REFLECTION_STRUCT(MetalPipe::SamplerBinding);
DECLARE_REFLECTION_STRUCT(MetalPipe::Shader);
DECLARE_REFLECTION_STRUCT(MetalPipe::VertexAttribute);
DECLARE_REFLECTION_STRUCT(MetalPipe::VertexLayout);
DECLARE_REFLECTION_STRUCT(MetalPipe::Rasterizer);
DECLARE_REFLECTION_STRUCT(MetalPipe::StencilFace);
DECLARE_REFLECTION_STRUCT(MetalPipe::DepthStencil);
DECLARE_REFLECTION_STRUCT(MetalPipe::Attachment);
DECLARE_REFLECTION_STRUCT(MetalPipe::ColorBlend);
DECLARE_REFLECTION_STRUCT(MetalPipe::State);
