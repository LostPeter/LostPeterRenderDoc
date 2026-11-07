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
#include "maths/formatpacking.h"
#include "metal_compute.h"
#include "metal_replay.h"
#include "metal_device.h"
#include "metal_texture.h"
#include "metal_buffer.h"
#include "metal_command_buffer.h"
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
  rdcarray<const ActionDescription *> pending;
  for(const auto &a : m_Frame.actionList) pending.push_back(&a);
  for(size_t i=0;i<pending.size();i++)
  {
    const auto &action=*pending[i];
    auto pass=m_pDriver->m_ReplayActionPass.find(action.eventId);
    if(action.eventId < eventId && (action.flags & ActionFlags::Drawcall) &&
       pass!=m_pDriver->m_ReplayActionPass.end() && pass->second==selected->second)
      events.push_back(action.eventId);
    for(const auto &child:action.children) pending.push_back(&child);
  }
  std::sort(events.begin(),events.end());
  return events;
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
  m_PostVS.clear();
  m_MeshData.clear();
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
  return ~0U;
}

MetalReplay::MetalReplay(WrappedMTLDevice *device) : m_pDriver(device), m_File(new SDFile) {}
MetalReplay::~MetalReplay()
{
  for(auto &pipeline : m_TextureReadPipelines) pipeline.second->release();
  if(m_Proxy) m_Proxy->Shutdown();
  for(auto &entry : m_DebugPrograms) delete entry.second;
  for(auto &entry : m_VertexPrograms) delete entry.second;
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
  auto mesh = m_MeshData.find(id);
  if(mesh != m_MeshData.end())
  { desc.resourceId = id; desc.length = mesh->second.size(); desc.creationFlags = BufferCategory::Vertex | BufferCategory::Index; return desc; }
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
  switch(real->textureType())
  {
    case MTL::TextureType1D: desc.type = TextureType::Texture1D; break;
    case MTL::TextureType1DArray: desc.type = TextureType::Texture1DArray; break;
    case MTL::TextureType2DArray: desc.type = TextureType::Texture2DArray; break;
    case MTL::TextureType2DMultisample: desc.type = TextureType::Texture2DMS; break;
    case MTL::TextureType2DMultisampleArray: desc.type = TextureType::Texture2DMSArray; break;
    case MTL::TextureType3D: desc.type = TextureType::Texture3D; break;
    case MTL::TextureTypeCube: desc.type = TextureType::TextureCube; break;
    case MTL::TextureTypeCubeArray: desc.type = TextureType::TextureCubeArray; break;
    default: desc.type = TextureType::Texture2D; break;
  }
  desc.format = MakeResourceFormat(real->pixelFormat());
  desc.creationFlags = TextureCategory::ShaderRead;
  if(real->usage() & MTL::TextureUsageShaderWrite) desc.creationFlags |= TextureCategory::ShaderReadWrite;
  if(real->usage() & MTL::TextureUsageRenderTarget)
    desc.creationFlags |= (desc.format.compType == CompType::Depth ||
        desc.format.type == ResourceFormatType::D32S8 || desc.format.type == ResourceFormatType::D24S8 ||
        desc.format.type == ResourceFormatType::S8) ? TextureCategory::DepthTarget : TextureCategory::ColorTarget;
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
  auto mesh = m_MeshData.find(id);
  if(mesh != m_MeshData.end())
  {
    if(offset <= mesh->second.size())
    {
      len = len ? RDCMIN(len, uint64_t(mesh->second.size()) - offset) : mesh->second.size() - offset;
      data.assign(mesh->second.data() + offset, (size_t)len);
    }
    return;
  }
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
  if(params.remap != RemapTexture::NoRemap)
  {
    // Keep row order and channel packing independent of GL's internal formats.
    // Decode the regular/packed Metal pixels before exporting RGBA8/16F/32F.
    TextureDescription texture = GetTexture(id);
    ResourceFormat source = texture.format;
    if(params.typeCast != CompType::Typeless) source.compType = params.typeCast;
    if(!source.BlockFormat())
    {
      bytebuf raw; GetTextureData(id, sub, GetTextureDataParams(), raw);
      uint64_t pixels = uint64_t(RDCMAX(1U, texture.width >> sub.mip)) *
          RDCMAX(1U, texture.height >> sub.mip) * RDCMAX(1U, texture.depth >> sub.mip);
      if(!raw.empty() && pixels && raw.size() % pixels == 0)
      {
        bool valid = false; DecodeFormattedComponents(source, raw.data(), &valid);
        if(valid)
        {
          ResourceFormat destination;
          destination.type = ResourceFormatType::Regular; destination.compCount = 4;
          destination.compByteWidth = params.remap == RemapTexture::RGBA8 ? 1 : (params.remap == RemapTexture::RGBA16 ? 2 : 4);
          destination.compType = destination.compByteWidth == 1 ?
              (source.SRGBCorrected() ? CompType::UNormSRGB : CompType::UNorm) : CompType::Float;
          size_t sourceStride = raw.size() / pixels, destStride = destination.compByteWidth * 4;
          data.resize(pixels * destStride);
          float range = params.whitePoint != params.blackPoint ? params.whitePoint - params.blackPoint : 1.0f;
          for(size_t i = 0; i < pixels; i++)
          {
            FloatVector value = DecodeFormattedComponents(source, raw.data() + i * sourceStride);
            value.x = (value.x - params.blackPoint) / range;
            value.y = (value.y - params.blackPoint) / range;
            value.z = (value.z - params.blackPoint) / range;
            value.w = (value.w - params.blackPoint) / range;
            EncodeFormattedComponents(destination, value, data.data() + i * destStride);
          }
          return;
        }
      }
    }
    ResourceId proxy = SyncTexture(id, sub);
    if(proxy == ResourceId()) return;
    Subresource proxySub = sub; proxySub.sample = 0;
    m_Proxy->GetTextureData(proxy, proxySub, params, data);
    return;
  }
  WrappedMTLObject *object = Find(id);
  if(!object || object->m_Type != eResTexture) return;
  MTL::Texture *texture = Unwrap((WrappedMTLTexture *)object);
  if(texture->sampleCount() > 1)
  {
    rdcstr key = StringFormat::Fmt("%s/%u/%u/%u", ToStr(id).c_str(), sub.mip, sub.slice, sub.sample);
    auto cached = m_TextureReadCache.find(key);
    if(cached != m_TextureReadCache.end()) data = cached->second;
    else if(ReadMultisampleTexture(texture, sub, data)) m_TextureReadCache[key] = data;
    return;
  }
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
  rdcarray<ActionDescription> roots;
  rdcarray<uint32_t> path;
  for(const ActionDescription &action : m_Frame.actionList)
  {
    rdcarray<ActionDescription> *siblings = &roots;
    for(uint32_t index : path) siblings = &(*siblings)[index].children;
    siblings->push_back(action);
    if(action.flags & ActionFlags::PushMarker) path.push_back((uint32_t)siblings->size() - 1);
    else if((action.flags & ActionFlags::PopMarker) && !path.empty()) path.pop_back();
  }
  m_Frame.actionList.swap(roots);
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
  m_Error = ReadShaderDebugSymbols(rdc);
  if(m_Error != ResultCode::Succeeded) return m_Error;
  m_Error = Load(true);
  return m_Error;
}
RDResult MetalReplay::SubmitPartialReplay(uint64_t offset)
{
  // Applications may fill/flush a shared or managed buffer after encoding draws,
  // but before committing the command buffer. A replay stopped at one of those
  // draws must use the bytes visible at submit, not the stale encode-time bytes.
  m_pDriver->EndReplayEncoders();
  std::map<ResourceId, MTL::CommandBuffer *> pending;
  for(WrappedMTLObject *object : m_pDriver->m_ReplayTransients)
  {
    if(object->m_Type != eResCommandBuffer) continue;
    auto wrapped = (WrappedMTLCommandBuffer *)object;
    auto commands = Unwrap(wrapped);
    if(wrapped->HasReplayEncoder() && commands->status() < MTL::CommandBufferStatusCommitted)
      pending[GetResID(wrapped)] = commands;
  }

  ReadSerialiser tail(new StreamReader(m_CaptureBytes.data(), m_CaptureBytes.size()), Ownership::Stream);
  tail.SetUserData(m_pDriver->GetResourceManager());
  tail.SetVersion(m_CaptureVersion);
  tail.GetReader()->SetOffset(offset);
  while(!pending.empty() && !tail.GetReader()->AtEnd())
  {
    MetalChunk chunk = tail.ReadChunk<MetalChunk>();
    if(chunk == MetalChunk::MTLBuffer_didModifyRange ||
       chunk == MetalChunk::MTLBuffer_InternalModifyCPUContents)
    {
      if(!m_pDriver->ReplayChunk(tail, chunk))
        return RDResult(ResultCode::APIReplayFailed, "Failed to apply Metal submit-time CPU upload");
    }
    else if(chunk == MetalChunk::MTLCommandBuffer_commit)
    {
      // Wrapped pointers are stored as ResourceId. Do not execute unrelated
      // future GPU commands, or change the selected event's pipeline state.
      ResourceId id;
      tail.Serialise("CommandBuffer"_lit, id);
      auto it = pending.find(id);
      if(it != pending.end())
      {
        // Submit in captured order. Applying all later CPU writes first could
        // import the next command buffer's overwrite of the same uniform ring.
        it->second->commit();
        it->second->waitUntilCompleted();
        if(it->second->status() == MTL::CommandBufferStatusError)
          return RDResult(ResultCode::APIReplayFailed, "Metal partial submission failed");
        pending.erase(it);
      }
    }
    else
    {
      tail.SkipCurrentChunk();
    }
    tail.EndChunk();
    if(tail.IsErrored()) return RDResult(ResultCode::FileCorrupted, "Invalid Metal submit-time CPU upload");
  }
  return ResultCode::Succeeded;
}

void MetalReplay::ReplayLog(uint32_t endEventID, ReplayLogType replayType)
{
  ScopedMetalAutoreleasePool pool;
  if(m_Error != ResultCode::Succeeded) return;
  m_TextureReadCache.clear();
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
    if(event == endEventID && replayType == eReplay_WithoutDraw && draw)
    {
      ser.SkipCurrentChunk(); ser.EndChunk();
      break;
    }
    m_pDriver->m_ReplayEvent = event;
    if(!m_pDriver->ReplayChunk(ser, chunk) || ser.IsErrored())
    { m_Error = RDResult(ResultCode::APIReplayFailed, "Failed to replay Metal event " + ToStr(event)); break; }
    ser.EndChunk(); event++;
  }
  if(m_Error == ResultCode::Succeeded)
    m_Error = SubmitPartialReplay(ser.GetReader()->GetOffset());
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
  TextureDescription texture = GetTexture(id);
  if(texture.resourceId == ResourceId()) return ResourceId();
  bool bgra = texture.format.BGRAOrder();
  ResourceFormat nativeFormat = texture.format;
  bool depthStencil = nativeFormat.type == ResourceFormatType::D32S8 ||
                      nativeFormat.type == ResourceFormatType::D24S8 ||
                      nativeFormat.type == ResourceFormatType::S8;
  // macOS GL lacks stencil texturing. Use two float channels for inspection only:
  // depth in R, stencil/255 in G, matching ReplayController's pixel/range contract.
  if(depthStencil)
  {
    texture.format = ResourceFormat(); texture.format.type = ResourceFormatType::Regular;
    texture.format.compType = CompType::Float; texture.format.compCount = 2;
    texture.format.compByteWidth = 4;
  }
  if(texture.msSamp > 1)
  {
    texture.msSamp = 1;
    texture.type = texture.arraysize > 1 ? TextureType::Texture2DArray : TextureType::Texture2D;
  }
  auto it = m_ProxyTextures.find(id);
  ResourceId proxy;
  if(it == m_ProxyTextures.end())
  {
    if(bgra) texture.format.SetBGRAOrder(false);
    proxy = m_Proxy->CreateProxyTexture(texture); m_ProxyTextures[id] = proxy;
  }
  else proxy = it->second;
  bytebuf data;
  GetTextureData(id, sub, GetTextureDataParams(), data);
  if(data.empty()) return ResourceId();
  if(depthStencil)
  {
    size_t stride = nativeFormat.type == ResourceFormatType::D32S8 ? 8 :
                    (nativeFormat.type == ResourceFormatType::D24S8 ? 4 : 1);
    bytebuf converted; converted.resize((data.size() / stride) * 8);
    for(size_t i = 0; i < data.size() / stride; i++)
    {
      float pair[2] = {0, 0};
      if(nativeFormat.type == ResourceFormatType::D32S8)
      { memcpy(&pair[0], data.data() + i * stride, 4); pair[1] = data[i * stride + 4] / 255.0f; }
      else if(nativeFormat.type == ResourceFormatType::D24S8)
      { uint32_t value; memcpy(&value, data.data() + i * stride, 4); pair[0] = (value & 0xffffffU) / 16777215.0f; pair[1] = (value >> 24) / 255.0f; }
      else pair[1] = data[i] / 255.0f;
      memcpy(converted.data() + i * 8, pair, 8);
    }
    data.swap(converted);
  }
  if(bgra)
  {
    ResourceFormat format = GetTexture(id).format;
    if(format.type == ResourceFormatType::Regular && format.compByteWidth == 1 && format.compCount == 4)
      for(size_t i = 0; i + 3 < data.size(); i += 4) std::swap(data[i], data[i+2]);
    else if(format.type == ResourceFormatType::R10G10B10A2)
      for(size_t i = 0; i + 3 < data.size(); i += 4)
      {
        uint32_t pixel; memcpy(&pixel, data.data() + i, 4);
        pixel = (pixel & 0xc00ffc00U) | ((pixel & 0x3ffU) << 20) | ((pixel >> 20) & 0x3ffU);
        memcpy(data.data() + i, &pixel, 4);
      }
    else { RDCERR("Unsupported BGRA Metal proxy format"); return ResourceId(); }
  }
  Subresource proxySub = sub; proxySub.sample = 0;
  m_Proxy->SetProxyTextureData(proxy, proxySub, data.data(), data.size());
  return proxy;
}
bool MetalReplay::RenderTexture(TextureDisplay cfg)
{
  ResourceId proxy = SyncTexture(cfg.resourceId, cfg.subresource);
  if(proxy == ResourceId()) return false;
  ResourceFormat format = GetTexture(cfg.resourceId).format;
  if(format.type == ResourceFormatType::D32S8 || format.type == ResourceFormatType::D24S8 ||
     format.type == ResourceFormatType::S8) cfg.typeCast = CompType::Typeless;
  cfg.resourceId = proxy; cfg.flipY = !cfg.flipY; cfg.subresource.sample = 0;
  return m_Proxy->RenderTexture(cfg);
}
bool MetalReplay::IsTextureSupported(const TextureDescription &tex)
{ return EnsureProxy() && m_Proxy->IsTextureSupported(tex); }
void MetalReplay::PickPixel(ResourceId texture, uint32_t x, uint32_t y, const Subresource &sub, CompType typeCast, float pixel[4])
{
  memset(pixel, 0, sizeof(float) * 4);
  ResourceId proxy = SyncTexture(texture, sub);
  if(proxy == ResourceId()) return;
  Subresource proxySub = sub; proxySub.sample = 0;
  uint32_t height = RDCMAX(1U, GetTexture(texture).height >> sub.mip);
  ResourceFormat format = GetTexture(texture).format;
  if(format.type == ResourceFormatType::D32S8 || format.type == ResourceFormatType::D24S8 ||
     format.type == ResourceFormatType::S8) typeCast = CompType::Typeless;
  m_Proxy->PickPixel(proxy, x, height - 1 - y, proxySub, typeCast, pixel);
}
// The macOS GL proxy has no compute shaders for min/max or histograms. Decode the
// selected native sample on CPU; keep integer extrema in the API's bit representation.
static PixelValue MetalInspectionPixel(const ResourceFormat &format, const byte *bytes)
{
  PixelValue pixel; DecodePixelData(format, bytes, pixel);
  if(format.type == ResourceFormatType::S8)
    pixel.floatValue = {0, bytes[0] / 255.0f, 0, 1};
  return pixel;
}
bool MetalReplay::GetMinMax(ResourceId texid, const Subresource &sub, CompType typeCast, float *minval, float *maxval)
{
  TextureDescription texture = GetTexture(texid);
  ResourceFormat format = texture.format;
  if(typeCast != CompType::Typeless && format.type != ResourceFormatType::D32S8 &&
     format.type != ResourceFormatType::D24S8 && format.type != ResourceFormatType::S8) format.compType = typeCast;
  bytebuf data; GetTextureData(texid, sub, GetTextureDataParams(), data);
  size_t pixels = size_t(RDCMAX(1U, texture.width >> sub.mip)) * RDCMAX(1U, texture.height >> sub.mip) * RDCMAX(1U, texture.depth >> sub.mip);
  if(!pixels || data.empty() || data.size() % pixels || format.BlockFormat()) return false;
  size_t stride = data.size() / pixels;
  bool valid = true; PixelValue check; DecodePixelData(format, data.data(), check, &valid);
  if(!valid) return false;
  PixelValue low = MetalInspectionPixel(format, data.data()), high = low;
  bool uintType = format.compType == CompType::UInt && format.type != ResourceFormatType::S8;
  bool sintType = format.compType == CompType::SInt;
  for(size_t i = 0; i < pixels; i++)
  {
    PixelValue value = MetalInspectionPixel(format, data.data() + i * stride);
    for(uint32_t c = 0; c < 4; c++)
    {
      if(uintType) { low.uintValue[c] = RDCMIN(low.uintValue[c], value.uintValue[c]); high.uintValue[c] = RDCMAX(high.uintValue[c], value.uintValue[c]); }
      else if(sintType) { low.intValue[c] = RDCMIN(low.intValue[c], value.intValue[c]); high.intValue[c] = RDCMAX(high.intValue[c], value.intValue[c]); }
      else if(!RDCISNAN(value.floatValue[c]))
      {
        if(RDCISNAN(low.floatValue[c]) || value.floatValue[c] < low.floatValue[c]) low.floatValue[c] = value.floatValue[c];
        if(RDCISNAN(high.floatValue[c]) || value.floatValue[c] > high.floatValue[c]) high.floatValue[c] = value.floatValue[c];
      }
    }
  }
  memcpy(minval, &low, sizeof(float) * 4); memcpy(maxval, &high, sizeof(float) * 4);
  return true;
}
bool MetalReplay::GetHistogram(ResourceId texid, const Subresource &sub, CompType typeCast, float minval,
 float maxval, const rdcfixedarray<bool, 4> &channels, rdcarray<uint32_t> &histogram)
{
  histogram.clear(); if(!(maxval > minval)) return false;
  TextureDescription texture = GetTexture(texid); ResourceFormat format = texture.format;
  if(typeCast != CompType::Typeless && format.type != ResourceFormatType::D32S8 &&
     format.type != ResourceFormatType::D24S8 && format.type != ResourceFormatType::S8) format.compType = typeCast;
  bytebuf data; GetTextureData(texid, sub, GetTextureDataParams(), data);
  size_t pixels = size_t(RDCMAX(1U, texture.width >> sub.mip)) * RDCMAX(1U, texture.height >> sub.mip) * RDCMAX(1U, texture.depth >> sub.mip);
  if(!pixels || data.empty() || data.size() % pixels || format.BlockFormat()) return false;
  size_t stride = data.size() / pixels;
  bool valid = true; PixelValue check; DecodePixelData(format, data.data(), check, &valid); if(!valid) return false;
  histogram.resize(256); memset(histogram.data(), 0, histogram.byteSize());
  for(size_t i = 0; i < pixels; i++)
  {
    PixelValue pixel = MetalInspectionPixel(format, data.data() + i * stride);
    for(uint32_t c = 0; c < 4; c++) if(channels[c])
    {
      double value = format.compType == CompType::UInt && format.type != ResourceFormatType::S8 ? double(pixel.uintValue[c]) :
                     (format.compType == CompType::SInt ? double(pixel.intValue[c]) : double(pixel.floatValue[c]));
      double normal = (value - minval) / (maxval - minval);
      if(normal >= 0 && normal < 1) histogram[size_t(normal * 256)]++;
    }
  }
  return true;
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
  if(!object || object->m_Type != eResFunction) return NULL;
  auto program = GetDebugProgram(shader);
  return program ? &program->reflection : NULL;
}
ShaderDebugTrace *MetalReplay::DebugVertex(uint32_t eventId, uint32_t vertid, uint32_t instid, uint32_t idx, uint32_t view)
{
  if(view) { DebugError(eventId,"Metal vertex amplification views are not supported"); return new ShaderDebugTrace; }
  // idx is the fetched index including baseVertex; instid is relative to baseInstance.
  const auto state=GetMetalPipelineState();
  uint32_t vertex=state.indexed ? idx : vertid+(uint32_t)state.first;
  return DebugGraphics(eventId,ShaderStage::Vertex,vertex,instid+(uint32_t)state.baseInstance,0,~0U);
}
ShaderDebugTrace *MetalReplay::DebugPixel(uint32_t eventId, uint32_t x, uint32_t y, const DebugPixelInputs &inputs)
{
  if(inputs.view!=~0U && inputs.view!=0) { DebugError(eventId,"Metal layered fragment debugging is not supported"); return new ShaderDebugTrace; }
  return DebugGraphics(eventId,ShaderStage::Pixel,x,y,inputs.sample==~0U ? 0:inputs.sample,inputs.primitive);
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
      buffers[slot].byteStride = pipeline.vertexDescriptor.layouts[slot].stepFunction == MTL::VertexStepFunctionConstant ?
                                    0 : (uint32_t)pipeline.vertexDescriptor.layouts[slot].stride;
  }
  rdcarray<Descriptor> outputs;
  for(size_t slot = 0; slot < m_pDriver->m_ReplayOutputs.size(); slot++)
  {
    ResourceId id = m_pDriver->m_ReplayOutputs[slot];
    Descriptor desc; desc.resource = id; desc.type = DescriptorType::ReadWriteImage;
    if(slot < m_pDriver->m_MetalRenderPass.colorAttachments.size())
    {
      const auto &attachment = m_pDriver->m_MetalRenderPass.colorAttachments[slot];
      desc.firstMip = (uint32_t)attachment.level;
      desc.firstSlice = (uint32_t)attachment.slice;
      desc.numMips = desc.numSlices = 1;
    }
    if(id != ResourceId()) desc.format = GetTexture(id).format;
    outputs.push_back(desc);
  }
  Descriptor depth; depth.resource = m_pDriver->m_ReplayDepthTarget; depth.type = DescriptorType::ReadWriteImage;
  const RDMTL::RenderPassAttachmentDescriptor &depthAttachment = m_pDriver->m_MetalRenderPass.depthAttachment.texture ?
      (const RDMTL::RenderPassAttachmentDescriptor &)m_pDriver->m_MetalRenderPass.depthAttachment :
      (const RDMTL::RenderPassAttachmentDescriptor &)m_pDriver->m_MetalRenderPass.stencilAttachment;
  depth.firstMip = (uint32_t)depthAttachment.level;
  depth.firstSlice = (uint32_t)depthAttachment.slice;
  depth.numMips = depth.numSlices = 1;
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
  SetMeshPipelineState(state);
  state.SetMetalFragmentState(fragmentShader != ResourceId() ? GetShader(ResourceId(),fragmentShader,ShaderEntryPoint()) : NULL);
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
