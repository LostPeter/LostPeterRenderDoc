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

#include "metal_debug.h"
#include "metal_compute.h"
#include "metal_replay.h"
#include "metal_device.h"
#include "metal_texture.h"
#include "metal_buffer.h"
#include "metal_state.h"
#include "metal_function.h"
#include "metal_render_pipeline_state.h"
#include "replay/dummy_driver.h"
#include "serialise/rdcfile.h"

rdcarray<DescriptorStoreDescription> MetalReplay::GetDescriptorStores()
{
  DescriptorStoreDescription store;
  store.resourceId = m_pDriver->m_ID; store.descriptorCount = 768;
  return {store};
}
rdcarray<DebugMessage> MetalReplay::GetDebugMessages()
{
  rdcarray<DebugMessage> ret; ret.swap(m_DebugMessages); return ret;
}
rdcarray<rdcstr> MetalReplay::GetDisassemblyTargets(bool withPipeline)
{
  return {"Metal AIR"};
}
rdcstr MetalReplay::DisassembleShader(ResourceId pipeline, const ShaderReflection *refl, const rdcstr &target)
{
  auto program = refl ? GetDebugProgram(refl->resourceId) : NULL;
  return program ? program->disassembly : "";
}
rdcarray<Descriptor> MetalReplay::GetDescriptors(ResourceId descriptorStore, const rdcarray<DescriptorRange> &ranges)
{
  rdcarray<Descriptor> descriptors;
  for(const DescriptorRange &range : ranges)
    for(uint32_t i = 0; i < range.count; i++)
    {
      uint32_t index = range.offset + i, stage = index / 128, slot = index % 128;
      Descriptor desc;
      if(index >= 640 && index < 768) stage = 2;
      const bool texture = index < 256 || (index >= 640 && index < 768);
      desc.type = texture ? DescriptorType::Image : DescriptorType::Sampler;
      if(descriptorStore == m_pDriver->m_ID && texture && stage < 3)
      {
        auto binding = m_pDriver->m_ReplayTextures[stage].find(slot);
        if(binding != m_pDriver->m_ReplayTextures[stage].end())
        {
          desc.resource = binding->second; desc.format = GetTexture(desc.resource).format;
          if(stage == 2)
          {
            auto object = Find(desc.resource);
            if(object && (Unwrap((WrappedMTLTexture *)object)->usage() & MTL::TextureUsageShaderWrite))
              desc.type = DescriptorType::ReadWriteImage;
          }
        }
      }
      descriptors.push_back(desc);
    }
  return descriptors;
}
static AddressMode MetalAddressMode(uint32_t mode)
{
  switch(mode)
  {
    case MTL::SamplerAddressModeClampToEdge: return AddressMode::ClampEdge;
    case MTL::SamplerAddressModeMirrorClampToEdge: return AddressMode::MirrorOnce;
    case MTL::SamplerAddressModeRepeat: return AddressMode::Wrap;
    case MTL::SamplerAddressModeMirrorRepeat: return AddressMode::Mirror;
    default: return AddressMode::ClampBorder;
  }
}
static CompareFunction MetalCompare(uint32_t compare)
{
  const CompareFunction functions[] = {CompareFunction::Never, CompareFunction::Less,
    CompareFunction::Equal, CompareFunction::LessEqual, CompareFunction::Greater,
    CompareFunction::NotEqual, CompareFunction::GreaterEqual, CompareFunction::AlwaysTrue};
  return compare < 8 ? functions[compare] : CompareFunction::AlwaysTrue;
}
rdcarray<SamplerDescriptor> MetalReplay::GetSamplerDescriptors(ResourceId descriptorStore, const rdcarray<DescriptorRange> &ranges)
{
  rdcarray<SamplerDescriptor> descriptors;
  for(const DescriptorRange &range : ranges)
    for(uint32_t i = 0; i < range.count; i++)
    {
      uint32_t index = range.offset + i;
      SamplerDescriptor descriptor;
      if(descriptorStore == m_pDriver->m_ID && index >= 256 && index < 640)
      {
        uint32_t stage = (index - 256) / 128, slot = index % 128;
        auto binding = m_pDriver->m_ReplaySamplers[stage].find(slot);
        WrappedMTLObject *object = binding == m_pDriver->m_ReplaySamplers[stage].end() ? NULL : Find(binding->second);
        if(object && object->m_Type == eResSamplerState)
        {
          const RDMTL::SamplerDescriptor &native = ((WrappedMTLSamplerState *)object)->descriptor;
          descriptor.type = DescriptorType::Sampler; descriptor.object = object->m_ID;
          descriptor.addressU = MetalAddressMode(native.sAddressMode);
          descriptor.addressV = MetalAddressMode(native.tAddressMode);
          descriptor.addressW = MetalAddressMode(native.rAddressMode);
          descriptor.compareFunction = MetalCompare(native.compareFunction);
          descriptor.filter.minify = native.minFilter ? FilterMode::Linear : FilterMode::Point;
          descriptor.filter.magnify = native.magFilter ? FilterMode::Linear : FilterMode::Point;
          descriptor.filter.mip = native.mipFilter == 2 ? FilterMode::Linear :
                                  (native.mipFilter == 1 ? FilterMode::Point : FilterMode::NoFilter);
          if(native.maxAnisotropy > 1) descriptor.filter.minify = descriptor.filter.magnify = FilterMode::Anisotropic;
          descriptor.filter.filter = native.compareFunction == MTL::CompareFunctionNever ? FilterFunction::Normal : FilterFunction::Comparison;
          descriptor.maxAnisotropy = (float)native.maxAnisotropy;
          descriptor.minLOD = native.lodMinClamp; descriptor.maxLOD = native.lodMaxClamp; descriptor.mipBias = native.lodBias;
          descriptor.unnormalized = !native.normalizedCoordinates;
          if(native.sAddressMode != MTL::SamplerAddressModeClampToZero && native.tAddressMode != MTL::SamplerAddressModeClampToZero && native.rAddressMode != MTL::SamplerAddressModeClampToZero)
          {
            for(int c = 0; c < 3; c++) descriptor.borderColorValue.floatValue[c] = native.borderColor == MTL::SamplerBorderColorOpaqueWhite ? 1.0f : 0.0f;
            descriptor.borderColorValue.floatValue[3] = native.borderColor == MTL::SamplerBorderColorTransparentBlack ? 0.0f : 1.0f;
          }
        }
      }
      descriptors.push_back(descriptor);
    }
  return descriptors;
}
rdcarray<DescriptorAccess> MetalReplay::GetDescriptorAccess(uint32_t eventId)
{
  rdcarray<DescriptorAccess> access;
  for(uint32_t kind = 0; kind < 2; kind++) for(uint32_t stage = 0; stage < 3; stage++)
    for(const auto &binding : kind == 0 ? m_pDriver->m_ReplayTextures[stage] : m_pDriver->m_ReplaySamplers[stage])
    {
      if(binding.second == ResourceId() || (stage == 2) != m_pDriver->m_MetalState.computeActive) continue;
      DescriptorAccess entry;
      entry.stage = stage == 2 ? ShaderStage::Compute : (stage == 0 ? ShaderStage::Vertex : ShaderStage::Pixel);
      entry.type = kind == 0 ? DescriptorType::Image : DescriptorType::Sampler;
      entry.index = (uint16_t)binding.first;
      entry.descriptorStore = m_pDriver->m_ID;
      entry.byteOffset = (stage == 2 ? (kind == 0 ? 640 : 512) : kind * 256 + stage * 128) + binding.first;
      if(stage == 2 && kind == 0)
      { DescriptorRange range; range.offset = (uint32_t)entry.byteOffset; range.count = 1; entry.type = GetDescriptors(m_pDriver->m_ID, {range})[0].type; }
      entry.byteSize = 1;
      access.push_back(entry);
    }
  return access;
}
rdcarray<DescriptorLogicalLocation> MetalReplay::GetDescriptorLocations(ResourceId descriptorStore, const rdcarray<DescriptorRange> &ranges)
{
  rdcarray<DescriptorLogicalLocation> locations;
  for(const DescriptorRange &range : ranges) for(uint32_t i = 0; i < range.count; i++)
  {
    uint32_t index = range.offset + i;
    DescriptorLogicalLocation location;
    if(descriptorStore == m_pDriver->m_ID && index < 768)
    {
      if(index >= 512)
      {
        location.fixedBindNumber = index % 128; location.stageMask = ShaderStageMask::Compute;
        location.category = index < 640 ? DescriptorCategory::Sampler : DescriptorCategory::ReadOnlyResource;
        location.logicalBindName = StringFormat::Fmt("compute %s(%u)", index < 640 ? "sampler" : "texture", index % 128);
        locations.push_back(location); continue;
      }
      location.fixedBindNumber = index % 128;
      location.stageMask = (index / 128) % 2 == 0 ? ShaderStageMask::Vertex : ShaderStageMask::Pixel;
      location.category = index < 256 ? DescriptorCategory::ReadOnlyResource : DescriptorCategory::Sampler;
      location.logicalBindName = StringFormat::Fmt("%s %s(%u)", (index / 128) % 2 == 0 ? "vertex" : "fragment", index < 256 ? "texture" : "sampler", index % 128);
    }
    locations.push_back(location);
  }
  return locations;
}
rdcarray<uint32_t> MetalReplay::GetPassEvents(uint32_t eventId)
{
  rdcarray<uint32_t> events;
  auto selected = m_pDriver->m_ReplayActionPass.find(eventId);
  if(selected == m_pDriver->m_ReplayActionPass.end()) return events;
  for(const ActionDescription &action : m_Frame.actionList)
    if((action.flags & ActionFlags::Drawcall) && m_pDriver->m_ReplayActionPass[action.eventId] == selected->second)
      events.push_back(action.eventId);
  return events;
}
void MetalReplay::InitPostVSBuffers(uint32_t eventId)
{
}
void MetalReplay::InitPostVSBuffers(const rdcarray<uint32_t> &passEvents)
{
}
MeshFormat MetalReplay::GetPostVSBuffers(uint32_t eventId, uint32_t instID, uint32_t viewID, MeshDataStage stage)
{
  RDCWARN("Metal: GetPostVSBuffers is not supported");
  return {};
}
void MetalReplay::BuildTargetShader(ShaderEncoding sourceEncoding, const bytebuf &source, const rdcstr &entry, const ShaderCompileFlags &compileFlags, ShaderStage type, ResourceId &id, rdcstr &errors)
{
  id = ResourceId();
  errors = "Metal shader replacement is not implemented";
}
rdcarray<ShaderEncoding> MetalReplay::GetTargetShaderEncodings()
{
  return {};
}
void MetalReplay::ReplaceResource(ResourceId from, ResourceId to)
{
  RDCWARN("Metal: ReplaceResource is not supported");
}
void MetalReplay::RemoveReplacement(ResourceId id)
{
}
void MetalReplay::FreeTargetResource(ResourceId id)
{
}
void MetalReplay::ClearReplayCache()
{
}
void MetalReplay::ReloadShaderDebugInformation()
{
}
rdcarray<GPUCounter> MetalReplay::EnumerateCounters()
{
  return {};
}
CounterDescription MetalReplay::DescribeCounter(GPUCounter counterID)
{
  RDCWARN("Metal: DescribeCounter is not supported");
  return {};
}
rdcarray<CounterResult> MetalReplay::FetchCounters(const rdcarray<GPUCounter> &counterID)
{
  RDCWARN("Metal: FetchCounters is not supported");
  return {};
}
void MetalReplay::FillCBufferVariables(ResourceId pipeline, ResourceId shader, ShaderStage stage, rdcstr entryPoint, uint32_t cbufSlot, rdcarray<ShaderVariable> &outvars, const bytebuf &data)
{
  RDCWARN("Metal: FillCBufferVariables is not supported");
}
rdcarray<PixelModification> MetalReplay::PixelHistory(rdcarray<EventUsage> events, ResourceId target, uint32_t x, uint32_t y, const Subresource &sub, CompType typeCast)
{
  RDCWARN("Metal: PixelHistory is not supported");
  return {};
}
rdcarray<ShaderDebugState> MetalReplay::ContinueDebug(ShaderDebugger *debugger)
{
  auto trace = (MetalTraceDebugger *)debugger;
  rdcarray<ShaderDebugState> ret;
  if(trace) for(size_t i = 0; i < 128 && trace->cursor < trace->states.size(); i++)
    ret.push_back(trace->states[trace->cursor++]);
  return ret;
}
void MetalReplay::FreeDebugger(ShaderDebugger *debugger)
{
  delete debugger;
}
ResourceId MetalReplay::RenderOverlay(ResourceId texid, FloatVector clearCol, DebugOverlay overlay, uint32_t eventId, const rdcarray<uint32_t> &passEvents)
{
  RDCWARN("Metal: RenderOverlay is not supported");
  return {};
}
void MetalReplay::FileChanged()
{
}
bool MetalReplay::NeedRemapForFetch(const ResourceFormat &format)
{
  return false;
}
bool MetalReplay::IsRemoteProxy()
{
  return false;
}
rdcarray<WindowingSystem> MetalReplay::GetSupportedWindowSystems()
{
  if(EnsureProxy()) return m_Proxy->GetSupportedWindowSystems();
  return {};
}
uint64_t MetalReplay::MakeOutputWindow(WindowingData window, bool depth)
{
  if(EnsureProxy()) return m_Proxy->MakeOutputWindow(window, depth);
  return {};
}
void MetalReplay::DestroyOutputWindow(uint64_t id)
{
  if(EnsureProxy()) m_Proxy->DestroyOutputWindow(id);
}
bool MetalReplay::CheckResizeOutputWindow(uint64_t id)
{
  if(EnsureProxy()) return m_Proxy->CheckResizeOutputWindow(id);
  return {};
}
void MetalReplay::GetOutputWindowDimensions(uint64_t id, int32_t &w, int32_t &h)
{
  if(EnsureProxy()) m_Proxy->GetOutputWindowDimensions(id, w, h);
}
void MetalReplay::GetOutputWindowData(uint64_t id, bytebuf &retData)
{
  if(EnsureProxy()) m_Proxy->GetOutputWindowData(id, retData);
}
void MetalReplay::ClearOutputWindowColor(uint64_t id, FloatVector col)
{
  if(EnsureProxy()) m_Proxy->ClearOutputWindowColor(id, col);
}
void MetalReplay::ClearOutputWindowDepth(uint64_t id, float depth, uint8_t stencil)
{
  if(EnsureProxy()) m_Proxy->ClearOutputWindowDepth(id, depth, stencil);
}
void MetalReplay::BindOutputWindow(uint64_t id, bool depth)
{
  if(EnsureProxy()) m_Proxy->BindOutputWindow(id, depth);
}
bool MetalReplay::IsOutputWindowVisible(uint64_t id)
{
  if(EnsureProxy()) return m_Proxy->IsOutputWindowVisible(id);
  return {};
}
void MetalReplay::FlipOutputWindow(uint64_t id)
{
  if(EnsureProxy()) m_Proxy->FlipOutputWindow(id);
}
ResourceId MetalReplay::CreateProxyTexture(const TextureDescription &templateTex)
{
  if(EnsureProxy()) return m_Proxy->CreateProxyTexture(templateTex);
  return {};
}
void MetalReplay::SetProxyTextureData(ResourceId texid, const Subresource &sub, byte *data, size_t dataSize)
{
  if(EnsureProxy()) m_Proxy->SetProxyTextureData(texid, sub, data, dataSize);
}
ResourceId MetalReplay::CreateProxyBuffer(const BufferDescription &templateBuf)
{
  if(EnsureProxy()) return m_Proxy->CreateProxyBuffer(templateBuf);
  return {};
}
void MetalReplay::SetProxyBufferData(ResourceId bufid, byte *data, size_t dataSize)
{
  if(EnsureProxy()) m_Proxy->SetProxyBufferData(bufid, data, dataSize);
}
void MetalReplay::RenderMesh(uint32_t eventId, const rdcarray<MeshFormat> &secondaryDraws, const MeshDisplay &cfg)
{
  RDCWARN("Metal: RenderMesh is not supported");
}
void MetalReplay::SetCustomShaderIncludes(const rdcarray<rdcstr> &directories)
{
  if(EnsureProxy()) m_Proxy->SetCustomShaderIncludes(directories);
}
void MetalReplay::BuildCustomShader(ShaderEncoding sourceEncoding, const bytebuf &source, const rdcstr &entry, const ShaderCompileFlags &compileFlags, ShaderStage type, ResourceId &id, rdcstr &errors)
{
  if(EnsureProxy()) m_Proxy->BuildCustomShader(sourceEncoding, source, entry, compileFlags, type, id, errors);
}
rdcarray<ShaderEncoding> MetalReplay::GetCustomShaderEncodings()
{
  if(EnsureProxy()) return m_Proxy->GetCustomShaderEncodings();
  return {};
}
rdcarray<ShaderSourcePrefix> MetalReplay::GetCustomShaderSourcePrefixes()
{
  if(EnsureProxy()) return m_Proxy->GetCustomShaderSourcePrefixes();
  return {};
}
ResourceId MetalReplay::ApplyCustomShader(TextureDisplay &display)
{
  if(EnsureProxy()) return m_Proxy->ApplyCustomShader(display);
  return {};
}
void MetalReplay::FreeCustomShader(ResourceId id)
{
  if(EnsureProxy()) m_Proxy->FreeCustomShader(id);
}
void MetalReplay::RenderCheckerboard(FloatVector dark, FloatVector light)
{
  if(EnsureProxy()) m_Proxy->RenderCheckerboard(dark, light);
}
void MetalReplay::RenderHighlightBox(float w, float h, float scale)
{
  if(EnsureProxy()) m_Proxy->RenderHighlightBox(w, h, scale);
}
uint32_t MetalReplay::PickVertex(uint32_t eventId, int32_t width, int32_t height, const MeshDisplay &cfg, uint32_t x, uint32_t y)
{
  RDCWARN("Metal: PickVertex is not supported");
  return {};
}

MetalReplay::MetalReplay(WrappedMTLDevice *device) : m_pDriver(device), m_File(new SDFile) {}
MetalReplay::~MetalReplay()
{
  if(m_Proxy) m_Proxy->Shutdown();
  for(auto &entry : m_DebugPrograms) delete entry.second;
  delete m_File;
}
void MetalReplay::Shutdown()
{
  m_pDriver->ClearReplayTransients();
  m_pDriver->ReleaseReplayDevice();
  delete this;
}
ResourceDescription &MetalReplay::GetResourceDesc(ResourceId id)
{
  auto it = m_ResourceIdx.find(id);
  if(it == m_ResourceIdx.end())
  {
    m_ResourceIdx[id] = m_Resources.size();
    m_Resources.push_back(ResourceDescription());
    m_Resources.back().resourceId = id;
    return m_Resources.back();
  }
  return m_Resources[it->second];
}
WrappedMTLObject *MetalReplay::Find(ResourceId id)
{
  return m_pDriver->GetResourceManager()->HasResource(id) ? m_pDriver->GetResourceManager()->GetResource(id) : NULL;
}
APIProperties MetalReplay::GetAPIProperties()
{
  APIProperties props;
  props.pipelineType = GraphicsAPI::Metal;
  props.localRenderer = GraphicsAPI::Metal;
  props.shaderDebugging = true;
  return props;
}
rdcarray<ResourceDescription> MetalReplay::GetResources() { return m_Resources; }
BufferDescription MetalReplay::GetBuffer(ResourceId id)
{
  BufferDescription desc;
  WrappedMTLObject *object = Find(id);
  if(!object || object->m_Type != eResBuffer) return desc;
  desc.resourceId = id;
  desc.length = Unwrap((WrappedMTLBuffer *)object)->length();
  desc.creationFlags = BufferCategory::Vertex | BufferCategory::Index | BufferCategory::Constants;
  return desc;
}
rdcarray<BufferDescription> MetalReplay::GetBuffers()
{
  rdcarray<BufferDescription> ret;
  for(WrappedMTLObject *object : m_pDriver->GetResourceManager()->LiveResources())
    if(object->m_Type == eResBuffer) ret.push_back(GetBuffer(object->m_ID));
  return ret;
}
TextureDescription MetalReplay::GetTexture(ResourceId id)
{
  TextureDescription desc;
  WrappedMTLObject *object = Find(id);
  if(!object || object->m_Type != eResTexture) return desc;
  MTL::Texture *real = Unwrap((WrappedMTLTexture *)object);
  desc.resourceId = id;
  desc.width = (uint32_t)real->width(); desc.height = (uint32_t)real->height(); desc.depth = (uint32_t)real->depth();
  desc.mips = (uint32_t)real->mipmapLevelCount(); desc.arraysize = (uint32_t)real->arrayLength();
  desc.msSamp = (uint32_t)real->sampleCount(); desc.msQual = 0;
  desc.cubemap = real->textureType() == MTL::TextureTypeCube || real->textureType() == MTL::TextureTypeCubeArray;
  if(desc.cubemap) desc.arraysize *= 6;
  desc.dimension = real->textureType() == MTL::TextureType3D ? 3 :
                   (real->textureType() == MTL::TextureType1D || real->textureType() == MTL::TextureType1DArray ? 1 : 2);
  desc.type = desc.dimension == 3 ? TextureType::Texture3D : (desc.dimension == 1 ? TextureType::Texture1D : TextureType::Texture2D);
  if(desc.cubemap) desc.type = TextureType::TextureCube;
  desc.format = MakeResourceFormat(real->pixelFormat());
  desc.creationFlags = TextureCategory::ShaderRead;
  if(real->usage() & MTL::TextureUsageShaderWrite) desc.creationFlags |= TextureCategory::ShaderReadWrite;
  if(real->usage() & MTL::TextureUsageRenderTarget)
    desc.creationFlags |= (real->pixelFormat() == MTL::PixelFormatDepth32Float ||
        real->pixelFormat() == MTL::PixelFormatDepth32Float_Stencil8) ? TextureCategory::DepthTarget : TextureCategory::ColorTarget;
  for(uint32_t mip = 0; mip < desc.mips; mip++)
    desc.byteSize += uint64_t(GetByteSize(desc.width, desc.height, desc.depth, real->pixelFormat(), mip)) * desc.arraysize;
  return desc;
}
rdcarray<TextureDescription> MetalReplay::GetTextures()
{
  rdcarray<TextureDescription> ret;
  for(WrappedMTLObject *object : m_pDriver->GetResourceManager()->LiveResources())
    if(object->m_Type == eResTexture) ret.push_back(GetTexture(object->m_ID));
  return ret;
}
void MetalReplay::GetBufferData(ResourceId id, uint64_t offset, uint64_t len, bytebuf &data)
{
  data.clear();
  WrappedMTLObject *object = Find(id);
  if(!object || object->m_Type != eResBuffer) return;
  MTL::Buffer *buffer = Unwrap((WrappedMTLBuffer *)object);
  if(offset > buffer->length()) return;
  len = len ? RDCMIN(len, uint64_t(buffer->length()) - offset) : uint64_t(buffer->length()) - offset;
  if(!len) return;
  if(buffer->storageMode() == MTL::StorageModeShared)
  { data.assign((const byte *)buffer->contents() + offset, (size_t)len); return; }
  MTL::Buffer *readback = Unwrap(m_pDriver)->newBuffer(buffer->length(), MTL::ResourceStorageModeShared);
  if(!readback) return;
  MTL::CommandBuffer *commands = m_pDriver->m_mtlCommandQueue->commandBuffer();
  MTL::BlitCommandEncoder *blit = commands->blitCommandEncoder();
  blit->copyFromBuffer(buffer, 0, readback, 0, buffer->length());
  blit->endEncoding(); commands->commit(); commands->waitUntilCompleted();
  if(commands->status() == MTL::CommandBufferStatusCompleted)
    data.assign((const byte *)readback->contents() + offset, (size_t)len);
  readback->release();
}
void MetalReplay::GetTextureData(ResourceId id, const Subresource &sub, const GetTextureDataParams &params, bytebuf &data)
{
  data.clear();
  WrappedMTLObject *object = Find(id);
  if(!object || object->m_Type != eResTexture) return;
  MTL::Texture *texture = Unwrap((WrappedMTLTexture *)object);
  MetalInitialContents initial;
  if(!ReadMetalTexture(Unwrap(m_pDriver), m_pDriver->m_mtlCommandQueue, texture, initial)) return;
  if(texture->pixelFormat() == MTL::PixelFormatDepth32Float_Stencil8)
  {
    const MetalTextureSubresource *depth = NULL, *stencil = NULL;
    for(const MetalTextureSubresource &part : initial.textureSubresources)
      if(part.mip == sub.mip && part.slice == sub.slice)
      {
        if(part.plane == 1) depth = &part;
        if(part.plane == 2) stencil = &part;
      }
    if(!depth || !stencil) return;
    data.resize(size_t(depth->width) * depth->height * depth->depth * 8);
    memset(data.data(), 0, data.size());
    for(uint32_t z = 0; z < depth->depth; z++)
      for(uint32_t y = 0; y < depth->height; y++)
        for(uint32_t x = 0; x < depth->width; x++)
        {
          byte *pixel = data.data() + ((size_t(z) * depth->height + y) * depth->width + x) * 8;
          memcpy(pixel, initial.resourceContents.data() + depth->offset + z * depth->imagePitch + y * depth->rowPitch + x * 4, 4);
          pixel[4] = initial.resourceContents[stencil->offset + z * stencil->imagePitch + y * stencil->rowPitch + x];
        }
    return;
  }
  for(const MetalTextureSubresource &part : initial.textureSubresources)
  {
    if(part.mip != sub.mip || part.slice != sub.slice) continue;
    uint64_t rowBytes = GetByteSize(part.width, 1, 1, texture->pixelFormat(), 0);
    uint64_t imageBytes = GetByteSize(part.width, part.height, 1, texture->pixelFormat(), 0);
    uint64_t rows = imageBytes / rowBytes;
    data.resize((size_t)(imageBytes * part.depth));
    for(uint32_t z = 0; z < part.depth; z++)
      for(uint64_t y = 0; y < rows; y++)
        memcpy(data.data() + z * imageBytes + y * rowBytes,
          initial.resourceContents.data() + part.offset + z * part.imagePitch + y * part.rowPitch, rowBytes);
    return;
  }
}
FrameRecord MetalReplay::GetFrameRecord() { return m_Frame; }
SDFile *MetalReplay::GetStructuredFile() { return m_File; }
RDResult MetalReplay::FatalErrorCheck() { return m_Error; }
static rdcstr MetalChunkName(uint32_t chunk)
{
  if(chunk < (uint32_t)SystemChunk::FirstDriverChunk) return ToStr((SystemChunk)chunk);
  return ToStr((MetalChunk)chunk);
}
RDResult MetalReplay::Load(bool structured)
{
  ScopedMetalAutoreleasePool pool;
  ReadSerialiser ser(new StreamReader(m_CaptureBytes.data(), m_CaptureBytes.size()), Ownership::Stream);
  ser.SetUserData(m_pDriver->GetResourceManager());
  ser.SetVersion(m_CaptureVersion);
  if(structured) ser.ConfigureStructuredExport(&MetalChunkName, true, 0, 1.0);
  if(structured) m_pDriver->m_StructuredFile = &ser.GetStructuredFile();
  bool inFrame = false;
  while(!ser.GetReader()->AtEnd())
  {
    MetalChunk chunk = ser.ReadChunk<MetalChunk>();
    if(inFrame) m_pDriver->AddEvent();
    if(!m_pDriver->ReplayChunk(ser, chunk) || ser.IsErrored())
      return RDResult(ResultCode::APIUnsupported, "Metal capture contains a corrupt or unsupported command: " + MetalChunkName((uint32_t)chunk));
    ser.EndChunk();
    if((SystemChunk)chunk == SystemChunk::CaptureScope)
    {
      m_FrameOffset = ser.GetReader()->GetOffset();
      inFrame = true;
    }
    else if(inFrame) m_pDriver->m_ReplayEvent++;
  }
  m_pDriver->FinishReplayCommands();
  m_pDriver->m_StructuredFile = NULL;
  if(structured) { ser.GetStructuredFile().Swap(*m_File); m_File->Detach(); }
  m_Frame.frameInfo.frameNumber = m_pDriver->m_ReplayFrameNumber;
  m_Frame.actionList = m_pDriver->m_ReplayActions;
  // Read BEFORE each dispatch: CPU contents at encode time and the final frame contents
  // are both incorrect for GPU-produced arguments, including arguments overwritten by dispatch.
  for(auto &entry : m_pDriver->m_IndirectDispatches)
  {
    ReplayLog(entry.first, eReplay_WithoutDraw);
    if(m_Error != ResultCode::Succeeded) return m_Error;
    bytebuf data; GetBufferData(entry.second.buffer, entry.second.offset, 12, data);
    if(data.size() != 12) return RDResult(ResultCode::APIReplayFailed, "Cannot resolve indirect Metal dispatch arguments");
    uint32_t groups[3]; memcpy(groups, data.data(), 12);
    entry.second.groups = MTL::Size(groups[0], groups[1], groups[2]);
    for(auto &action : m_Frame.actionList) if(action.eventId == entry.first)
    {
      for(int i = 0; i < 3; i++) action.dispatchDimension[i] = groups[i];
      action.customName = StringFormat::Fmt("dispatchThreadgroups(indirect: %u, %u, %u)", groups[0], groups[1], groups[2]);
    }
  }
  return ResultCode::Succeeded;
}
RDResult MetalReplay::ReadLogInitialisation(RDCFile *rdc, bool storeStructuredBuffers)
{
  int section = rdc->SectionIndex(SectionType::FrameCapture);
  if(section < 0) return RDResult(ResultCode::FileCorrupted, "Missing Metal frame section");
  m_CaptureVersion = rdc->GetSectionProperties(section).version;
  if(m_CaptureVersion < 0x2 || m_CaptureVersion > MetalInitParams::CurrentVersion)
    return RDResult(ResultCode::APIUnsupported, "Unsupported experimental Metal capture version");
  StreamReader *reader = rdc->ReadSection(section);
  m_CaptureBytes.resize((size_t)reader->GetSize());
  reader->Read(m_CaptureBytes.data(), m_CaptureBytes.size());
  RDResult error = reader->GetError(); delete reader;
  if(error != ResultCode::Succeeded) return error;
  m_pDriver->GetStateRef() = CaptureState::LoadingReplaying;
  m_pDriver->m_ReplayEvent = 1;
  m_Error = Load(true);
  return m_Error;
}
void MetalReplay::ReplayLog(uint32_t endEventID, ReplayLogType replayType)
{
  ScopedMetalAutoreleasePool pool;
  if(m_Error != ResultCode::Succeeded) return;
  m_pDriver->ClearReplayTransients();
  m_pDriver->GetStateRef() = CaptureState::ActiveReplaying;
  m_pDriver->GetResourceManager()->ApplyInitialContents();
  m_pDriver->m_ReplayState.clear(); m_pDriver->m_ReplayOutputs.clear();
  m_pDriver->m_ReplayComputePipeline = NULL;
  m_pDriver->m_MetalState = MetalPipe::State();
  m_pDriver->m_ReplayPipeline = ResourceId(); m_pDriver->m_ReplayPipelineObject = NULL;
  m_pDriver->m_MetalBuffers[0].clear(); m_pDriver->m_MetalBuffers[1].clear();
  ReadSerialiser ser(new StreamReader(m_CaptureBytes.data(), m_CaptureBytes.size()), Ownership::Stream);
  ser.SetUserData(m_pDriver->GetResourceManager()); ser.SetVersion(m_CaptureVersion);
  ser.GetReader()->SetOffset(m_FrameOffset);
  uint32_t event = 1;
  while(!ser.GetReader()->AtEnd() && event <= endEventID)
  {
    MetalChunk chunk = ser.ReadChunk<MetalChunk>();
    bool draw = chunk == MetalChunk::MTLRenderCommandEncoder_drawIndexedPrimitives_instanced_base ||
                chunk == MetalChunk::MTLRenderCommandEncoder_drawPrimitives_instanced ||
                chunk == MetalChunk::MTLComputeCommandEncoder_dispatchThreadgroups ||
                chunk == MetalChunk::MTLComputeCommandEncoder_dispatchThreads ||
                chunk == MetalChunk::MTLComputeCommandEncoder_dispatchThreadgroupsIndirect;
    if(event == endEventID && replayType == eReplay_WithoutDraw && draw) break;
    m_pDriver->m_ReplayEvent = event;
    if(!m_pDriver->ReplayChunk(ser, chunk) || ser.IsErrored())
    { m_Error = RDResult(ResultCode::APIReplayFailed, "Failed to replay Metal event " + ToStr(event)); break; }
    ser.EndChunk(); event++;
  }
  m_pDriver->FinishReplayCommands();
}
bool MetalReplay::EnsureProxy()
{
  if(m_Proxy) return true;
  RDResult result = RenderDoc::Inst().CreateProxyReplayDriver(RDCDriver::OpenGL, &m_Proxy);
  if(result != ResultCode::Succeeded) { m_Error = result; return false; }
  return true;
}
ResourceId MetalReplay::SyncTexture(ResourceId id, const Subresource &sub)
{
  if(!EnsureProxy()) return ResourceId();
  auto it = m_ProxyTextures.find(id);
  ResourceId proxy;
  if(it == m_ProxyTextures.end())
  {
    TextureDescription texture = GetTexture(id);
    if(texture.resourceId == ResourceId()) return ResourceId();
    proxy = m_Proxy->CreateProxyTexture(texture); m_ProxyTextures[id] = proxy;
  }
  else proxy = it->second;
  bytebuf data;
  GetTextureData(id, sub, GetTextureDataParams(), data);
  if(data.empty()) return ResourceId();
  m_Proxy->SetProxyTextureData(proxy, sub, data.data(), data.size());
  return proxy;
}
bool MetalReplay::RenderTexture(TextureDisplay cfg)
{
  ResourceId proxy = SyncTexture(cfg.resourceId, cfg.subresource);
  if(proxy == ResourceId()) return false;
  cfg.resourceId = proxy; cfg.flipY = !cfg.flipY;
  return m_Proxy->RenderTexture(cfg);
}
bool MetalReplay::IsTextureSupported(const TextureDescription &tex)
{ return EnsureProxy() && m_Proxy->IsTextureSupported(tex); }
void MetalReplay::PickPixel(ResourceId texture, uint32_t x, uint32_t y, const Subresource &sub, CompType typeCast, float pixel[4])
{
  ResourceId proxy = SyncTexture(texture, sub);
  if(proxy == ResourceId()) return;
  uint32_t height = RDCMAX(1U, GetTexture(texture).height >> sub.mip);
  m_Proxy->PickPixel(proxy, x, height - 1 - y, sub, typeCast, pixel);
}
bool MetalReplay::GetMinMax(ResourceId texid, const Subresource &sub, CompType typeCast, float *minval, float *maxval)
{
  ResourceId proxy = SyncTexture(texid, sub);
  return proxy != ResourceId() && m_Proxy->GetMinMax(proxy, sub, typeCast, minval, maxval);
}
bool MetalReplay::GetHistogram(ResourceId texid, const Subresource &sub, CompType typeCast, float minval,
 float maxval, const rdcfixedarray<bool, 4> &channels, rdcarray<uint32_t> &histogram)
{
  ResourceId proxy = SyncTexture(texid, sub);
  return proxy != ResourceId() && m_Proxy->GetHistogram(proxy, sub, typeCast, minval, maxval, channels, histogram);
}
rdcarray<EventUsage> MetalReplay::GetUsage(ResourceId id)
{
  rdcarray<EventUsage> usage;
  for(const ActionDescription &action : m_Frame.actionList)
    for(ResourceId output : action.outputs)
      if(output == id) usage.push_back(EventUsage(action.eventId, ResourceUsage::ColorTarget));
  return usage;
}
bool MetalReplay::IsRenderOutput(ResourceId id)
{
  for(const ActionDescription &action : m_Frame.actionList)
    for(ResourceId output : action.outputs) if(output == id) return true;
  return false;
}
IReplayDriver *MetalReplay::MakeDummyDriver()
{
  IReplayDriver *driver = new DummyDriver(this, {}, m_File, {});
  m_File = NULL; return driver;
}
DriverInformation MetalReplay::GetDriverInfo()
{
  DriverInformation info = {};
  info.vendor = GPUVendor::Unknown;
  strncpy(info.version, Unwrap(m_pDriver)->name()->utf8String(), sizeof(info.version) - 1);
  return info;
}
rdcarray<GPUDevice> MetalReplay::GetAvailableGPUs() { return {}; }
rdcarray<ShaderEntryPoint> MetalReplay::GetShaderEntryPoints(ResourceId id)
{
  WrappedMTLObject *object = Find(id);
  if(!object || object->m_Type != eResFunction) return {};
  MTL::Function *function = Unwrap((WrappedMTLFunction *)object);
  ShaderEntryPoint entry;
  entry.name = function->name()->utf8String();
  entry.stage = function->functionType() == MTL::FunctionTypeKernel ? ShaderStage::Compute :
      (function->functionType() == MTL::FunctionTypeVertex ? ShaderStage::Vertex : ShaderStage::Pixel);
  return {entry};
}
void MetalReplay::SetPipelineStates(D3D11Pipe::State *d3d11, D3D12Pipe::State *d3d12, GLPipe::State *gl, VKPipe::State *vk) {}
void MetalReplay::SavePipelineState(uint32_t eventId)
{
  m_pDriver->RecordState("Event", ToStr(eventId));
}
rdcstr MetalReplay::GetNativePipelineState()
{
  rdcstr text = "Metal native pipeline state\n";
  for(const auto &entry : m_pDriver->m_ReplayState) text += entry.first + ": " + entry.second + "\n";
  for(size_t i = 0; i < m_pDriver->m_ReplayOutputs.size(); i++)
    text += "Color attachment " + ToStr(i) + ": " + ToStr(m_pDriver->m_ReplayOutputs[i]) + "\n";
  text += "\nBound sampler descriptors\n";
  DescriptorRange range; range.offset = 256; range.count = 256;
  auto samplers = GetSamplerDescriptors(m_pDriver->m_ID, {range});
  for(size_t i = 0; i < samplers.size(); i++)
  {
    const auto &sampler = samplers[i];
    if(sampler.type != DescriptorType::Sampler) continue;
    text += StringFormat::Fmt("%s sampler %zu: %s; %s/%s mip %s; address %s/%s/%s; LOD %.3f..%.3f bias %.3f; anisotropy %.0f\n",
      i < 128 ? "vertex" : "fragment", i % 128, ToStr(sampler.object).c_str(),
      ToStr(sampler.filter.minify).c_str(), ToStr(sampler.filter.magnify).c_str(), ToStr(sampler.filter.mip).c_str(),
      ToStr(sampler.addressU).c_str(), ToStr(sampler.addressV).c_str(), ToStr(sampler.addressW).c_str(),
      sampler.minLOD, sampler.maxLOD, sampler.mipBias, sampler.maxAnisotropy);
  }
  auto depthBinding = m_pDriver->m_ReplayState.find("setDepthStencilState");
  if(depthBinding != m_pDriver->m_ReplayState.end())
    for(WrappedMTLObject *object : m_pDriver->GetResourceManager()->LiveResources())
      if(object->m_Type == eResDepthStencilState && ToStr(object->m_ID) == depthBinding->second)
      {
        const auto &depth = ((WrappedMTLDepthStencilState *)object)->descriptor;
        text += "\nDepth compare: " + ToStr(MetalCompare(depth.depthCompareFunction)) + "  write: " + ToStr(depth.depthWriteEnabled) + "\n";
        text += StringFormat::Fmt("Stencil front: compare %s readMask 0x%x writeMask 0x%x; operations %u/%u/%u\n",
          ToStr(MetalCompare(depth.front.compareFunction)).c_str(), depth.front.readMask, depth.front.writeMask,
          depth.front.stencilFailure, depth.front.depthFailure, depth.front.depthStencilPass);
        text += StringFormat::Fmt("Stencil back: compare %s readMask 0x%x writeMask 0x%x; operations %u/%u/%u\n",
          ToStr(MetalCompare(depth.back.compareFunction)).c_str(), depth.back.readMask, depth.back.writeMask,
          depth.back.stencilFailure, depth.back.depthFailure, depth.back.depthStencilPass);
      }
  if(m_pDriver->m_ReplayPipelineObject)
  {
    const auto &pipeline = m_pDriver->m_ReplayPipelineObject->descriptor;
    for(size_t i = 0; i < pipeline.colorAttachments.size(); i++)
    {
      const auto &color = pipeline.colorAttachments[i];
      text += StringFormat::Fmt("Color %zu blend: %s; RGB %s/%s %s; alpha %s/%s %s; writeMask 0x%llx\n", i,
        ToStr(color.blendingEnabled).c_str(), ToStr(color.sourceRGBBlendFactor).c_str(), ToStr(color.destinationRGBBlendFactor).c_str(),
        ToStr(color.rgbBlendOperation).c_str(), ToStr(color.sourceAlphaBlendFactor).c_str(), ToStr(color.destinationAlphaBlendFactor).c_str(),
        ToStr(color.alphaBlendOperation).c_str(), (unsigned long long)color.writeMask);
    }
  }
  return text;
}
RDResult Metal_CreateReplayDevice(RDCFile *rdc, const ReplayOptions &opts, IReplayDriver **driver)
{
  if(!rdc) return RDResult(ResultCode::APIUnsupported, "Metal proxy creation requires a capture");
  int section = rdc->SectionIndex(SectionType::FrameCapture);
  if(section < 0) return RDResult(ResultCode::FileCorrupted, "Missing Metal frame section");
  ReadSerialiser ser(rdc->ReadSection(section), Ownership::Stream);
  if(ser.ReadChunk<SystemChunk>() != SystemChunk::DriverInit)
    return RDResult(ResultCode::FileCorrupted, "Metal capture has no driver initialisation");
  MetalInitParams params;
  ser.Serialise("InitParams"_lit, params);
  ser.EndChunk();
  if(ser.IsErrored()) return ser.GetError();
  MTL::Device *real = MTL::CreateSystemDefaultDevice();
  if(!real) return RDResult(ResultCode::APIInitFailed, "Cannot create a Metal device");
  WrappedMTLDevice *wrapped = new WrappedMTLDevice(real, params.DeviceID);
  *driver = wrapped->GetReplay();
  return ResultCode::Succeeded;
}
struct MetalReplayRegistration
{
  MetalReplayRegistration() { RenderDoc::Inst().RegisterReplayProvider(RDCDriver::Metal, Metal_CreateReplayDevice); }
} metalReplayRegistration;
const ShaderReflection *MetalReplay::GetShader(ResourceId pipeline, ResourceId shader, ShaderEntryPoint entry)
{
  auto object = Find(shader);
  if(!object || object->m_Type != eResFunction ||
     Unwrap((WrappedMTLFunction *)object)->functionType() != MTL::FunctionTypeKernel) return NULL;
  auto program = GetDebugProgram(shader);
  return program ? &program->reflection : NULL;
}
ShaderDebugTrace *MetalReplay::DebugVertex(uint32_t eventId, uint32_t vertid, uint32_t instid, uint32_t idx, uint32_t view)
{
  DebugError(eventId, "Metal Vertex shader debugging is not implemented");
  auto trace = new ShaderDebugTrace; trace->stage = ShaderStage::Vertex; return trace;
}
ShaderDebugTrace *MetalReplay::DebugPixel(uint32_t eventId, uint32_t x, uint32_t y, const DebugPixelInputs &inputs)
{
  DebugError(eventId, "Metal Pixel shader debugging is not implemented");
  auto trace = new ShaderDebugTrace; trace->stage = ShaderStage::Pixel; return trace;
}
ShaderDebugTrace *MetalReplay::DebugMeshThread(uint32_t eventId, const rdcfixedarray<uint32_t, 3> &groupid, const rdcfixedarray<uint32_t, 3> &threadid)
{
  DebugError(eventId, "Metal Mesh shader debugging is not implemented");
  auto trace = new ShaderDebugTrace; trace->stage = ShaderStage::Mesh; return trace;
}
AMDRGPControl *MetalReplay::GetRGPControl()
{
  RDCWARN("Metal: GetRGPControl is not supported");
  return NULL;
}

void MetalReplay::SetNativePipelineState(PipeState &state)
{
  ResourceId vertexShader, fragmentShader;
  rdcarray<BoundVBuffer> buffers = m_pDriver->m_ReplayVBuffers;
  if(m_pDriver->m_ReplayPipelineObject)
  {
    const RDMTL::RenderPipelineDescriptor &pipeline = m_pDriver->m_ReplayPipelineObject->descriptor;
    vertexShader = GetResID(pipeline.vertexFunction); fragmentShader = GetResID(pipeline.fragmentFunction);
    for(size_t slot = 0; slot < buffers.size() && slot < pipeline.vertexDescriptor.layouts.size(); slot++)
      buffers[slot].byteStride = (uint32_t)pipeline.vertexDescriptor.layouts[slot].stride;
  }
  rdcarray<Descriptor> outputs;
  for(ResourceId id : m_pDriver->m_ReplayOutputs)
  {
    Descriptor desc; desc.resource = id; desc.type = DescriptorType::ReadWriteImage;
    if(id != ResourceId()) desc.format = GetTexture(id).format;
    outputs.push_back(desc);
  }
  Descriptor depth; depth.resource = m_pDriver->m_ReplayDepthTarget; depth.type = DescriptorType::ReadWriteImage;
  if(depth.resource != ResourceId()) depth.format = GetTexture(depth.resource).format;
  Topology topology = Topology::TriangleList;
  switch(m_pDriver->m_ReplayTopology)
  {
    case MTL::PrimitiveTypePoint: topology = Topology::PointList; break;
    case MTL::PrimitiveTypeLine: topology = Topology::LineList; break;
    case MTL::PrimitiveTypeLineStrip: topology = Topology::LineStrip; break;
    case MTL::PrimitiveTypeTriangle: topology = Topology::TriangleList; break;
    case MTL::PrimitiveTypeTriangleStrip: topology = Topology::TriangleStrip; break;
  }
  state.SetMetalState(m_pDriver->m_ReplayPipeline, vertexShader, fragmentShader, buffers,
                     m_pDriver->m_ReplayIBuffer, outputs, depth, topology);
  if(m_pDriver->m_MetalState.computeActive && m_pDriver->m_ReplayComputePipeline)
    {
    ResourceId shader = GetResID(m_pDriver->m_ReplayComputePipeline->descriptor.computeFunction);
    state.SetMetalComputeState(GetResID(m_pDriver->m_ReplayComputePipeline), shader,
                              GetShader(ResourceId(), shader, ShaderEntryPoint()));
  }
}

MetalPipe::State MetalReplay::GetMetalPipelineState()
{
  MetalPipe::State state = m_pDriver->m_MetalState;
  state.eventId = m_pDriver->m_ReplayEvent;
  if(state.computeActive)
  {
    auto pipeline = m_pDriver->m_ReplayComputePipeline;
    state.valid = pipeline != NULL;
    if(!pipeline) return state;
    state.pipeline = GetResID(pipeline); state.label = pipeline->descriptor.label;
    state.compute.function = GetResID(pipeline->descriptor.computeFunction);
    if(pipeline->descriptor.computeFunction)
      state.compute.entryPoint = Unwrap(pipeline->descriptor.computeFunction)->name()->utf8String();
    auto real = Unwrap(pipeline);
    state.threadExecutionWidth = real->threadExecutionWidth();
    state.maxTotalThreadsPerThreadgroup = real->maxTotalThreadsPerThreadgroup();
    state.staticThreadgroupMemoryLength = real->staticThreadgroupMemoryLength();
    for(const auto &binding : m_pDriver->m_MetalBuffers[2]) state.compute.buffers.push_back(binding.second);
    for(const auto &binding : m_pDriver->m_ReplayTextures[2])
    { MetalPipe::TextureBinding texture; texture.slot = binding.first; texture.resource = binding.second; state.compute.textures.push_back(texture); }
    for(const auto &binding : m_pDriver->m_ReplaySamplers[2])
    {
      DescriptorRange range; range.offset = 512 + binding.first; range.count = 1;
      MetalPipe::SamplerBinding sampler; sampler.slot = binding.first;
      sampler.descriptor = GetSamplerDescriptors(m_pDriver->m_ID, {range})[0];
      auto lod = m_pDriver->m_ComputeSamplerLOD.find(binding.first);
      if(lod != m_pDriver->m_ComputeSamplerLOD.end())
      { sampler.descriptor.minLOD = lod->second.first; sampler.descriptor.maxLOD = lod->second.second; }
      state.compute.samplers.push_back(sampler);
    }
    return state;
  }
  state.pipeline = m_pDriver->m_ReplayPipeline;
  state.valid = m_pDriver->m_ReplayPipelineObject != NULL;
  if(!state.valid) return state;
  const auto &pipeline = m_pDriver->m_ReplayPipelineObject->descriptor;
  state.label = pipeline.label;
  state.sampleCount = (uint32_t)pipeline.rasterSampleCount;
  state.alphaToCoverage = pipeline.alphaToCoverageEnabled;
  state.alphaToOne = pipeline.alphaToOneEnabled;
  state.rasterizationEnabled = pipeline.rasterizationEnabled;
  const auto &pass = m_pDriver->m_MetalRenderPass;
  state.renderTargetArrayLength = (uint32_t)pass.renderTargetArrayLength;
  switch(m_pDriver->m_ReplayTopology)
  {
    case MTL::PrimitiveTypePoint: state.topology = Topology::PointList; break;
    case MTL::PrimitiveTypeLine: state.topology = Topology::LineList; break;
    case MTL::PrimitiveTypeLineStrip: state.topology = Topology::LineStrip; break;
    case MTL::PrimitiveTypeTriangle: state.topology = Topology::TriangleList; break;
    case MTL::PrimitiveTypeTriangleStrip: state.topology = Topology::TriangleStrip; break;
  }
  state.indexBuffer = m_pDriver->m_ReplayIBuffer;
  if(state.indexed) state.indexBuffer.byteOffset = state.first * state.indexBuffer.byteStride;
  for(uint32_t stage = 0; stage < 2; stage++)
  {
    MetalPipe::Shader &shader = stage == 0 ? state.vertex : state.fragment;
    WrappedMTLFunction *function = stage == 0 ? pipeline.vertexFunction : pipeline.fragmentFunction;
    shader.function = GetResID(function);
    if(function) shader.entryPoint = Unwrap(function)->name()->utf8String();
    for(const auto &binding : m_pDriver->m_MetalBuffers[stage]) shader.buffers.push_back(binding.second);
    for(const auto &binding : m_pDriver->m_ReplayTextures[stage])
    {
      MetalPipe::TextureBinding texture; texture.slot = binding.first; texture.resource = binding.second;
      shader.textures.push_back(texture);
    }
    for(const auto &binding : m_pDriver->m_ReplaySamplers[stage])
    {
      DescriptorRange range; range.offset = 256 + stage * 128 + binding.first; range.count = 1;
      MetalPipe::SamplerBinding sampler; sampler.slot = binding.first;
      sampler.descriptor = GetSamplerDescriptors(m_pDriver->m_ID, {range})[0];
      shader.samplers.push_back(sampler);
    }
  }
  for(uint32_t slot = 0; slot < pipeline.vertexDescriptor.attributes.size(); slot++)
  {
    const auto &native = pipeline.vertexDescriptor.attributes[slot];
    if(native.format == MTL::VertexFormatInvalid) continue;
    MetalPipe::VertexAttribute attribute; attribute.index = slot;
    attribute.bufferSlot = (uint32_t)native.bufferIndex; attribute.byteOffset = native.offset;
    attribute.format = ToStr(native.format); state.attributes.push_back(attribute);
  }
  for(uint32_t slot = 0; slot < pipeline.vertexDescriptor.layouts.size(); slot++)
  {
    const auto &native = pipeline.vertexDescriptor.layouts[slot];
    if(native.stride == 0) continue;
    MetalPipe::VertexLayout layout; layout.slot = slot; layout.stride = native.stride;
    layout.stepFunction = ToStr(native.stepFunction); layout.stepRate = native.stepRate;
    state.layouts.push_back(layout);
  }
  auto addAttachment = [&](const RDMTL::RenderPassAttachmentDescriptor &native, const rdcstr &name) {
    MetalPipe::Attachment attachment; attachment.name = name;
    attachment.resource = GetResID(native.texture); attachment.resolveResource = GetResID(native.resolveTexture);
    attachment.mip = (uint32_t)native.level; attachment.slice = (uint32_t)native.slice;
    attachment.depthPlane = (uint32_t)native.depthPlane;
    attachment.resolveMip = (uint32_t)native.resolveLevel; attachment.resolveSlice = (uint32_t)native.resolveSlice;
    attachment.resolveDepthPlane = (uint32_t)native.resolveDepthPlane;
    attachment.loadAction = ToStr(native.loadAction); attachment.storeAction = ToStr(native.storeAction);
    attachment.storeOptions = ToStr(native.storeActionOptions);
    return attachment;
  };
  for(uint32_t slot = 0; slot < pass.colorAttachments.size(); slot++)
  {
    const auto &native = pass.colorAttachments[slot];
    auto attachment = addAttachment(native, "Color " + ToStr(slot));
    attachment.clearColor = FloatVector((float)native.clearColor.red, (float)native.clearColor.green,
                                       (float)native.clearColor.blue, (float)native.clearColor.alpha);
    state.attachments.push_back(attachment);
  }
  auto depth = addAttachment(pass.depthAttachment, "Depth"); depth.clearDepth = pass.depthAttachment.clearDepth;
  state.attachments.push_back(depth);
  auto stencil = addAttachment(pass.stencilAttachment, "Stencil"); stencil.clearStencil = pass.stencilAttachment.clearStencil;
  state.attachments.push_back(stencil);
  for(uint32_t slot = 0; slot < pipeline.colorAttachments.size(); slot++)
  {
    const auto &native = pipeline.colorAttachments[slot];
    MetalPipe::ColorBlend blend; blend.slot = slot; blend.enabled = native.blendingEnabled;
    blend.sourceRGB = ToStr(native.sourceRGBBlendFactor); blend.destinationRGB = ToStr(native.destinationRGBBlendFactor);
    blend.operationRGB = ToStr(native.rgbBlendOperation); blend.sourceAlpha = ToStr(native.sourceAlphaBlendFactor);
    blend.destinationAlpha = ToStr(native.destinationAlphaBlendFactor); blend.operationAlpha = ToStr(native.alphaBlendOperation);
    blend.writeMask = (uint32_t)native.writeMask; state.blends.push_back(blend);
  }
  WrappedMTLObject *object = Find(m_pDriver->m_MetalDepthState);
  if(object && object->m_Type == eResDepthStencilState)
  {
    const auto &native = ((WrappedMTLDepthStencilState *)object)->descriptor;
    state.depthStencil.state = object->m_ID;
    state.depthStencil.depthCompare = MetalCompare(native.depthCompareFunction);
    state.depthStencil.depthWrite = native.depthWriteEnabled;
    auto copyFace = [&](MetalPipe::StencilFace &face, const RDMTL::StencilDescriptor &desc) {
      face.compare = MetalCompare(desc.compareFunction);
      face.failOperation = ToStr((MTL::StencilOperation)desc.stencilFailure);
      face.depthFailOperation = ToStr((MTL::StencilOperation)desc.depthFailure);
      face.passOperation = ToStr((MTL::StencilOperation)desc.depthStencilPass);
      face.readMask = desc.readMask; face.writeMask = desc.writeMask;
    };
    copyFace(state.depthStencil.front, native.front); copyFace(state.depthStencil.back, native.back);
  }
  return state;
}
