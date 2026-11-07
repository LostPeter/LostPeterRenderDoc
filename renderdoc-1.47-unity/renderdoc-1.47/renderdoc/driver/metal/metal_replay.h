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
#include "metal_shader_symbols.h"
#include "metal_common.h"
#include "replay/replay_driver.h"
struct MetalDebugProgram;
class MetalReplay : public IReplayDriver
{
public:
  MetalReplay(WrappedMTLDevice *device);
  virtual ~MetalReplay();
  ResourceDescription &GetResourceDesc(ResourceId id);
  MetalPipe::State GetMetalPipelineState() override;
  rdcstr GetNativePipelineState() override;
  void SetNativePipelineState(PipeState &state) override;
  void Shutdown() override;
  APIProperties GetAPIProperties() override;
  rdcarray<ResourceDescription> GetResources() override;
  rdcarray<DescriptorStoreDescription> GetDescriptorStores() override;
  rdcarray<BufferDescription> GetBuffers() override;
  BufferDescription GetBuffer(ResourceId id) override;
  rdcarray<TextureDescription> GetTextures() override;
  TextureDescription GetTexture(ResourceId id) override;
  rdcarray<DebugMessage> GetDebugMessages() override;
  rdcarray<ShaderEntryPoint> GetShaderEntryPoints(ResourceId shader) override;
  rdcarray<rdcstr> GetDisassemblyTargets(bool withPipeline) override;
  rdcstr DisassembleShader(ResourceId pipeline, const ShaderReflection *refl, const rdcstr &target) override;
  rdcarray<EventUsage> GetUsage(ResourceId id) override;
  void SetPipelineStates(D3D11Pipe::State *d3d11, D3D12Pipe::State *d3d12, GLPipe::State *gl, VKPipe::State *vk) override;
  void SavePipelineState(uint32_t eventId) override;
  rdcarray<Descriptor> GetDescriptors(ResourceId descriptorStore, const rdcarray<DescriptorRange> &ranges) override;
  rdcarray<SamplerDescriptor> GetSamplerDescriptors(ResourceId descriptorStore, const rdcarray<DescriptorRange> &ranges) override;
  rdcarray<DescriptorAccess> GetDescriptorAccess(uint32_t eventId) override;
  rdcarray<DescriptorLogicalLocation> GetDescriptorLocations(ResourceId descriptorStore, const rdcarray<DescriptorRange> &ranges) override;
  FrameRecord GetFrameRecord() override;
  RDResult ReadLogInitialisation(RDCFile *rdc, bool storeStructuredBuffers) override;
  void ReplayLog(uint32_t endEventID, ReplayLogType replayType) override;
  rdcarray<uint32_t> GetPassEvents(uint32_t eventId) override;
  void InitPostVSBuffers(uint32_t eventId) override;
  void InitPostVSBuffers(const rdcarray<uint32_t> &passEvents) override;
  MeshFormat GetPostVSBuffers(uint32_t eventId, uint32_t instID, uint32_t viewID, MeshDataStage stage) override;
  void GetBufferData(ResourceId buff, uint64_t offset, uint64_t len, bytebuf &retData) override;
  void GetTextureData(ResourceId tex, const Subresource &sub, const GetTextureDataParams &params, bytebuf &data) override;
  void BuildTargetShader(ShaderEncoding sourceEncoding, const bytebuf &source, const rdcstr &entry, const ShaderCompileFlags &compileFlags, ShaderStage type, ResourceId &id, rdcstr &errors) override;
  rdcarray<ShaderEncoding> GetTargetShaderEncodings() override;
  void ReplaceResource(ResourceId from, ResourceId to) override;
  void RemoveReplacement(ResourceId id) override;
  void FreeTargetResource(ResourceId id) override;
  void ClearReplayCache() override;
  void ReloadShaderDebugInformation() override;
  rdcarray<GPUCounter> EnumerateCounters() override;
  CounterDescription DescribeCounter(GPUCounter counterID) override;
  rdcarray<CounterResult> FetchCounters(const rdcarray<GPUCounter> &counterID) override;
  void FillCBufferVariables(ResourceId pipeline, ResourceId shader, ShaderStage stage, rdcstr entryPoint, uint32_t cbufSlot, rdcarray<ShaderVariable> &outvars, const bytebuf &data) override;
  rdcarray<PixelModification> PixelHistory(rdcarray<EventUsage> events, ResourceId target, uint32_t x, uint32_t y, const Subresource &sub, CompType typeCast) override;
  rdcarray<ShaderDebugState> ContinueDebug(ShaderDebugger *debugger) override;
  void FreeDebugger(ShaderDebugger *debugger) override;
  ResourceId RenderOverlay(ResourceId texid, FloatVector clearCol, DebugOverlay overlay, uint32_t eventId, const rdcarray<uint32_t> &passEvents) override;
  bool IsRenderOutput(ResourceId id) override;
  void FileChanged() override;
  RDResult FatalErrorCheck() override;
  bool NeedRemapForFetch(const ResourceFormat &format) override;
  DriverInformation GetDriverInfo() override;
  rdcarray<GPUDevice> GetAvailableGPUs() override;
  bool IsRemoteProxy() override;
  rdcarray<WindowingSystem> GetSupportedWindowSystems() override;
  uint64_t MakeOutputWindow(WindowingData window, bool depth) override;
  void DestroyOutputWindow(uint64_t id) override;
  bool CheckResizeOutputWindow(uint64_t id) override;
  void GetOutputWindowDimensions(uint64_t id, int32_t &w, int32_t &h) override;
  void GetOutputWindowData(uint64_t id, bytebuf &retData) override;
  void ClearOutputWindowColor(uint64_t id, FloatVector col) override;
  void ClearOutputWindowDepth(uint64_t id, float depth, uint8_t stencil) override;
  void BindOutputWindow(uint64_t id, bool depth) override;
  bool IsOutputWindowVisible(uint64_t id) override;
  void FlipOutputWindow(uint64_t id) override;
  bool GetMinMax(ResourceId texid, const Subresource &sub, CompType typeCast, float *minval, float *maxval) override;
  bool GetHistogram(ResourceId texid, const Subresource &sub, CompType typeCast, float minval, float maxval, const rdcfixedarray<bool, 4> &channels, rdcarray<uint32_t> &histogram) override;
  void PickPixel(ResourceId texture, uint32_t x, uint32_t y, const Subresource &sub, CompType typeCast, float pixel[4]) override;
  ResourceId CreateProxyTexture(const TextureDescription &templateTex) override;
  void SetProxyTextureData(ResourceId texid, const Subresource &sub, byte *data, size_t dataSize) override;
  bool IsTextureSupported(const TextureDescription &tex) override;
  ResourceId CreateProxyBuffer(const BufferDescription &templateBuf) override;
  void SetProxyBufferData(ResourceId bufid, byte *data, size_t dataSize) override;
  void RenderMesh(uint32_t eventId, const rdcarray<MeshFormat> &secondaryDraws, const MeshDisplay &cfg) override;
  bool RenderTexture(TextureDisplay cfg) override;
  void SetCustomShaderIncludes(const rdcarray<rdcstr> &directories) override;
  void BuildCustomShader(ShaderEncoding sourceEncoding, const bytebuf &source, const rdcstr &entry, const ShaderCompileFlags &compileFlags, ShaderStage type, ResourceId &id, rdcstr &errors) override;
  rdcarray<ShaderEncoding> GetCustomShaderEncodings() override;
  rdcarray<ShaderSourcePrefix> GetCustomShaderSourcePrefixes() override;
  ResourceId ApplyCustomShader(TextureDisplay &display) override;
  void FreeCustomShader(ResourceId id) override;
  void RenderCheckerboard(FloatVector dark, FloatVector light) override;
  void RenderHighlightBox(float w, float h, float scale) override;
  uint32_t PickVertex(uint32_t eventId, int32_t width, int32_t height, const MeshDisplay &cfg, uint32_t x, uint32_t y) override;
  const ShaderReflection *GetShader(ResourceId pipeline, ResourceId shader, ShaderEntryPoint entry) override;
  SDFile *GetStructuredFile() override;
  ShaderDebugTrace *DebugVertex(uint32_t eventId, uint32_t vertid, uint32_t instid, uint32_t idx, uint32_t view) override;
  ShaderDebugTrace *DebugPixel(uint32_t eventId, uint32_t x, uint32_t y, const DebugPixelInputs &inputs) override;
  ShaderDebugTrace *DebugThread(uint32_t eventId, const rdcfixedarray<uint32_t, 3> &groupid, const rdcfixedarray<uint32_t, 3> &threadid) override;
  ShaderDebugTrace *DebugMeshThread(uint32_t eventId, const rdcfixedarray<uint32_t, 3> &groupid, const rdcfixedarray<uint32_t, 3> &threadid) override;
  IReplayDriver *MakeDummyDriver() override;
  AMDRGPControl *GetRGPControl() override;
private:
  std::map<ResourceId,MetalShaderSymbolRecord> m_ShaderSymbols;
  RDResult ReadShaderDebugSymbols(RDCFile *rdc);
  MetalDebugProgram *GetDebugProgram(ResourceId shader);
  ShaderDebugTrace *ReadShaderTrace(uint32_t eventId, MetalDebugProgram &program,uint32_t *data,ShaderStage stage,const rdcstr &inputName);
  ShaderDebugTrace *DebugGraphics(uint32_t eventId, ShaderStage stage, uint32_t x, uint32_t y, uint32_t z, uint32_t primitive);
  std::map<ResourceId, MetalDebugProgram *> m_DebugPrograms;
  rdcarray<DebugMessage> m_DebugMessages;
  void DebugError(uint32_t event, const rdcstr &message);
  bool ReadMultisampleTexture(MTL::Texture *texture, const Subresource &sub, bytebuf &data);
  std::map<rdcstr, MTL::ComputePipelineState *> m_TextureReadPipelines;
  std::map<rdcstr, bytebuf> m_TextureReadCache;
  MetalDebugProgram *GetVertexProgram(ResourceId shader);
  void SetMeshPipelineState(PipeState &state);
  ResourceId SyncMeshBuffer(ResourceId id);
  MeshDisplay ProxyMeshDisplay(const MeshDisplay &cfg);
  struct PostVSData
  {
    MeshFormat mesh;
    uint64_t instanceStride = 0;
    uint32_t instances = 0;
  };
  std::map<ResourceId, MetalDebugProgram *> m_VertexPrograms;
  std::map<uint32_t, PostVSData> m_PostVS;
  std::map<ResourceId, bytebuf> m_MeshData;
  std::map<ResourceId, ResourceId> m_ProxyMeshBuffers;
  bool EnsureProxy();
  ResourceId SyncTexture(ResourceId id, const Subresource &sub);
  WrappedMTLObject *Find(ResourceId id);
  RDResult Load(bool structured);
  RDResult SubmitPartialReplay(uint64_t offset);
  WrappedMTLDevice *m_pDriver = NULL;
  IReplayDriver *m_Proxy = NULL;
  std::map<ResourceId, ResourceId> m_ProxyTextures;
  rdcarray<ResourceDescription> m_Resources;
  std::map<ResourceId, size_t> m_ResourceIdx;
  bytebuf m_CaptureBytes;
  uint64_t m_FrameOffset = 0;
  uint64_t m_CaptureVersion = 0x3;
  FrameRecord m_Frame;
  SDFile *m_File = NULL;
  RDResult m_Error;
};
