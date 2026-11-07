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
#include "api/replay/metal_pipestate.h"

#include "metal_common.h"
#include "metal_core.h"
#include "metal_manager.h"
#include "metal_state.h"

class WrappedMTLDevice;
class MetalReplay;

struct MetalDrawableInfo
{
  CA::MetalLayer *mtlLayer;
  WrappedMTLTexture *texture;
  NS::UInteger drawableID;
};

class MetalCapturer : public IFrameCapturer
{
public:
  MetalCapturer(WrappedMTLDevice &device) : m_Device(device) {}
  // IFrameCapturer interface
  RDCDriver GetFrameCaptureDriver() { return RDCDriver::Metal; }
  void StartFrameCapture(DeviceOwnedWindow devWnd);
  bool EndFrameCapture(DeviceOwnedWindow devWnd);
  bool DiscardFrameCapture(DeviceOwnedWindow devWnd);

  uint32_t SetObjectAnnotation(void *object, const char *key, RENDERDOC_AnnotationType valueType,
                               uint32_t valueVectorWidth, const RENDERDOC_AnnotationValue *value)
  {
    return 2;
  }
  uint32_t SetCommandAnnotation(void *queueOrCommandBuffer, const char *key,
                                RENDERDOC_AnnotationType valueType, uint32_t valueVectorWidth,
                                const RENDERDOC_AnnotationValue *value)
  {
    return 2;
  }
  // IFrameCapturer interface

private:
  WrappedMTLDevice &m_Device;
};

class WrappedMTLDevice : public WrappedMTLObject
{
public:
  WrappedMTLDevice(MTL::Device *realMTLDevice, ResourceId objId, bool replay = RenderDoc::Inst().IsReplayApp());
  ~WrappedMTLDevice() {}
  template <typename SerialiserType>
  bool Serialise_MTLCreateSystemDefaultDevice(SerialiserType &ser);
  static WrappedMTLDevice *MTLCreateSystemDefaultDevice(MTL::Device *realMTLDevice);

  // Serialised MTLDevice APIs
  DECLARE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLCommandQueue *, newCommandQueue);
  DECLARE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLCommandQueue *, newCommandQueueWithMaxCommandBufferCount,
      uint64_t maxCount);
  DECLARE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLLibrary *, newDefaultLibrary);
  DECLARE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLLibrary *, newLibraryWithData,
                                          void *data, NS::Error **error);
  DECLARE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLLibrary *, newLibraryWithSource,
                                          NS::String *source, MTL::CompileOptions *options,
                                          NS::Error **error);
  DECLARE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLRenderPipelineState *,
                                          newRenderPipelineStateWithDescriptor,
                                          RDMTL::RenderPipelineDescriptor &descriptor,
                                          NS::Error **error);
  DECLARE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLRenderPipelineState *, newRenderPipelineStateWithOptions,
      RDMTL::RenderPipelineDescriptor &descriptor, MTL::PipelineOption options,
      MTL::RenderPipelineReflection **reflection, NS::Error **error);
  DECLARE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLComputePipelineState *,
      newComputePipelineStateWithDescriptor, RDMTL::ComputePipelineDescriptor &descriptor,
      MTL::PipelineOption options, MTL::ComputePipelineReflection **reflection, NS::Error **error);
  WrappedMTLTexture *newTextureWithDescriptor(RDMTL::TextureDescriptor &descriptor,
                                              IOSurfaceRef iosurface, NS::UInteger plane);
  DECLARE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLTexture *, newTextureWithDescriptor,
                                          RDMTL::TextureDescriptor &descriptor);
  WrappedMTLBuffer *newBufferWithLength(NS::UInteger length, MTL::ResourceOptions options);
  DECLARE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLBuffer *, newBufferWithBytes, const void *pointer,
                                          NS::UInteger length, MTL::ResourceOptions options);

  DECLARE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLSamplerState *, newSamplerStateWithDescriptor, RDMTL::SamplerDescriptor &descriptor);

  DECLARE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLDepthStencilState *, newDepthStencilStateWithDescriptor, RDMTL::DepthStencilDescriptor &descriptor);

  WrappedMTLHeap *newHeapWithDescriptor(MTL::HeapDescriptor *descriptor);
  template <typename SerialiserType>
  bool Serialise_newHeap(SerialiserType &ser, WrappedMTLHeap *heap, uint64_t size,
                         uint64_t options, uint64_t type);
  WrappedMTLBuffer *NewHeapBuffer(WrappedMTLHeap *heap, uint64_t length,
                                 uint64_t options, bool placement, uint64_t offset);
  template <typename SerialiserType>
  bool Serialise_newHeapBuffer(SerialiserType &ser, WrappedMTLHeap *heap,
      WrappedMTLBuffer *buffer, uint64_t length, uint64_t options, bool placement, uint64_t offset);
  WrappedMTLTexture *NewHeapTexture(WrappedMTLHeap *heap, RDMTL::TextureDescriptor &descriptor,
                                  bool placement, uint64_t offset);
  template <typename SerialiserType>
  bool Serialise_newHeapTexture(SerialiserType &ser, WrappedMTLHeap *heap,
      WrappedMTLTexture *texture, RDMTL::TextureDescriptor &descriptor, bool placement, uint64_t offset);

  // Non-Serialised MTLDevice APIs
  bool isDepth24Stencil8PixelFormatSupported();
  MTL::ReadWriteTextureTier readWriteTextureSupport();
  MTL::ArgumentBuffersTier argumentBuffersSupport();
  bool areRasterOrderGroupsSupported();
  bool supports32BitFloatFiltering();
  bool supports32BitMSAA();
  bool supportsQueryTextureLOD();
  bool supportsBCTextureCompression();
  bool supportsPullModelInterpolation();
  bool areBarycentricCoordsSupported();
  bool supportsShaderBarycentricCoordinates();
  bool supportsFeatureSet(MTL::FeatureSet featureSet);
  bool supportsFamily(MTL::GPUFamily gpuFamily);
  bool supportsTextureSampleCount(NS::UInteger sampleCount);
  bool areProgrammableSamplePositionsSupported();
  bool supportsRasterizationRateMapWithLayerCount(NS::UInteger layerCount);
  bool supportsCounterSampling(MTL::CounterSamplingPoint samplingPoint);
  bool supportsVertexAmplificationCount(NS::UInteger count);
  bool supportsDynamicLibraries();
  bool supportsRenderDynamicLibraries();
  bool supportsRaytracing();
  bool supportsFunctionPointers();
  bool supportsFunctionPointersFromRender();
  bool supportsRaytracingFromRender();
  bool supportsPrimitiveMotionBlur();
  bool shouldMaximizeConcurrentCompilation();
  NS::UInteger maximumConcurrentCompilationTaskCount();
  // End of MTLDevice APIs

  CaptureState &GetStateRef() { return m_State; }
  CaptureState GetState() { return m_State; }
  MetalResourceManager *GetResourceManager() { return m_ResourceManager; };
  void WaitForGPU();
  WriteSerialiser &GetThreadSerialiser();

  // IFrameCapturer interface
  RDCDriver GetFrameCaptureDriver() { return RDCDriver::Metal; }
  void StartFrameCapture(DeviceOwnedWindow devWnd);
  bool EndFrameCapture(DeviceOwnedWindow devWnd);
  bool DiscardFrameCapture(DeviceOwnedWindow devWnd);
  // IFrameCapturer interface

  void CaptureCmdBufCommit(MetalResourceRecord *cbRecord);
  void CaptureCmdBufEnqueue(MetalResourceRecord *cbRecord);

  void AddFrameCaptureRecordChunk(Chunk *chunk) { m_FrameCaptureRecord->AddChunk(chunk); }
  // From ResourceManager interface
  bool Prepare_InitialState(WrappedMTLObject *res);
  uint64_t GetSize_InitialState(ResourceId id, const MetalInitialContents &initial);
  template <typename SerialiserType>
  bool Serialise_InitialState(SerialiserType &ser, ResourceId id, MetalResourceRecord *record,
                              const MetalInitialContents *initial);
  void Create_InitialState(ResourceId id, WrappedMTLObject *live, bool hasData);
  void Apply_InitialState(WrappedMTLObject *live, MetalInitialContents &initial);
  // From ResourceManager interface

  void RegisterMetalLayer(CA::MetalLayer *mtlLayer);
  void UnregisterMetalLayer(CA::MetalLayer *mtlLayer);

  void RegisterDrawableInfo(CA::MetalDrawable *caMtlDrawable);
  void OnDrawablePresent(MTL::Drawable *drawable);
  bool SetCaptureOutputTexture(WrappedMTLTexture *texture);
  void ProcessPendingDrawablePresents();
  MetalDrawableInfo UnregisterDrawableInfo(MTL::Drawable *mtlDrawable);

  void AddEvent();
  void AddAction(const ActionDescription &a);

  bool ReplayChunk(ReadSerialiser &ser, MetalChunk chunk) { return ProcessChunk(ser, chunk); }
  void TrackReplayTransient(WrappedMTLObject *object) { m_ReplayTransients.push_back(object); }
  void EndReplayEncoder(WrappedMTLObject *object) { m_ReplayOpenEncoders.erase(object); }
  void RecordState(const rdcstr &key, const rdcstr &value) { m_ReplayState[key] = value; }
  void RecordDraw(uint64_t count, uint64_t instances, uint64_t first, int64_t baseVertex,
                  uint64_t baseInstance, bool indexed, uint32_t indexStride);
  void ReplayRenderPass(WrappedMTLObject *encoder, const RDMTL::RenderPassDescriptor &descriptor);
  void EndReplayEncoders();
  void FinishReplayCommands();
  void ClearReplayTransients();
  void ReleaseReplayDevice();
  void ReplayComputePass(WrappedMTLObject *encoder, const RDMTL::ComputePassDescriptor &descriptor);
  void RecordDispatch(MTL::Size size, MTL::Size threads, bool usesThreads);
  struct IndirectDispatch
  {
    ResourceId buffer;
    uint64_t offset = 0;
    MTL::Size threads, groups;
  };
  std::map<uint32_t, IndirectDispatch> m_IndirectDispatches;

  std::map<uint32_t, rdcpair<float, float>> m_ComputeSamplerLOD;
  WrappedMTLComputePipelineState *m_ReplayComputePipeline = NULL;
  std::mutex m_ShaderSymbolsLock;
  std::map<ResourceId,std::pair<rdcstr,std::shared_ptr<MetalSymbolLibrary>>> m_ShaderSymbolSources;
  void RegisterShaderDebugSymbols(const RDMTL::RenderPipelineDescriptor &descriptor);
  void WriteShaderDebugSymbols(RDCFile *rdc);
  MetalPipe::State m_MetalState;
  std::map<uint32_t, MetalPipe::BufferBinding> m_MetalBuffers[3];
  ResourceId m_MetalDepthState;
  RDMTL::RenderPassDescriptor m_MetalRenderPass;
  ResourceId m_ReplayPipeline, m_ReplayDepthTarget;
  WrappedMTLRenderPipelineState *m_ReplayPipelineObject = NULL;
  rdcarray<BoundVBuffer> m_ReplayVBuffers;
  BoundVBuffer m_ReplayIBuffer;
  MTL::PrimitiveType m_ReplayTopology = MTL::PrimitiveTypeTriangle;
  std::map<uint32_t, ResourceId> m_ReplayTextures[3], m_ReplaySamplers[3];
  std::map<rdcstr, rdcstr> m_ReplayState;
  uint32_t m_ReplayPass = 0;
  std::map<uint32_t, uint32_t> m_ReplayActionPass;
  rdcarray<ResourceId> m_ReplayOutputs;
  rdcarray<WrappedMTLObject *> m_ReplayTransients;
  std::set<WrappedMTLObject *> m_ReplayOpenEncoders;
  MTL::RenderPipelineState *m_ShaderTracePipeline = NULL;
  MTL::Buffer *m_ShaderTraceBuffer = NULL;
  uint32_t m_ShaderTraceEvent = 0, m_ShaderTraceSlot = 30;
  ShaderStage m_ShaderTraceStage = ShaderStage::Vertex;
  void ApplyShaderTrace(MTL::RenderCommandEncoder *encoder);
  uint32_t m_ReplayEvent = 1;
  uint32_t m_ReplayFrameNumber = 0;
  rdcarray<APIEvent> m_ReplayAPIEvents;
  rdcarray<ActionDescription> m_ReplayActions;

  MetalReplay *GetReplay() { return m_Replay; }
  void AddResource(ResourceId id, ResourceType type, const char *defaultNamePrefix);
  void DerivedResource(ResourceId parentLive, ResourceId child);
  template <typename MetalType>
  void DerivedResource(MetalType parent, ResourceId child)
  {
    DerivedResource(GetResID(parent), child);
  }

  void SetLastPresentedIamge(ResourceId lastPresentedImage)
  {
    m_LastPresentedImage = lastPresentedImage;
  }

  enum
  {
    TypeEnum = eResDevice
  };

  static uint64_t g_nextDrawableTLSSlot;
  static IMP g_real_CAMetalLayer_nextDrawable;

friend class MetalReplay;
private:
  static void MTLFixupForMetalDriverAssert();
  static void MTLHookObjcMethods();
  void FirstFrame();
  Threading::CriticalSection m_PendingPresentsLock;
  rdcarray<MetalDrawableInfo> m_PendingPresents;
  bool m_ProcessingPresents = false;
  WrappedMTLTexture *m_SelectedCaptureOutput = NULL;
  void AdvanceFrame();
  void Present(MetalResourceRecord *record);
  void Present(WrappedMTLTexture *backBuffer, CA::MetalLayer *outputLayer);

  void CaptureClearSubmittedCmdBuffers();
  void CaptureCmdBufSubmit(MetalResourceRecord *record);
  void EndCaptureFrame(ResourceId backbuffer);

  template <typename SerialiserType>
  bool Serialise_CaptureScope(SerialiserType &ser);
  template <typename SerialiserType>
  bool Serialise_BeginCaptureFrame(SerialiserType &ser);

  void AddResourceCurChunk(ResourceDescription &descr);

  bool ProcessChunk(ReadSerialiser &ser, MetalChunk chunk);
  WrappedMTLTexture *Common_NewTexture(RDMTL::TextureDescriptor &descriptor, MetalChunk chunkType,
                                       bool ioSurfaceTexture, IOSurfaceRef iosurface,
                                       NS::UInteger plane);
  WrappedMTLBuffer *Common_NewBuffer(bool withBytes, const void *pointer, NS::UInteger length,
                                     MTL::ResourceOptions options);

  MetalResourceManager *m_ResourceManager = NULL;
  ResourceId m_LastPresentedImage;

  // Dummy objects used for serialisation replay
  WrappedMTLTexture *m_DummyReplayTexture = NULL;
  WrappedMTLBuffer *m_DummyBuffer = NULL;
  WrappedMTLCommandBuffer *m_DummyReplayCommandBuffer = NULL;
  WrappedMTLCommandQueue *m_DummyReplayCommandQueue = NULL;
  WrappedMTLLibrary *m_DummyReplayLibrary = NULL;
  WrappedMTLRenderCommandEncoder *m_DummyReplayRenderCommandEncoder = NULL;
  WrappedMTLBlitCommandEncoder *m_DummyReplayBlitCommandEncoder = NULL;
  WrappedMTLComputeCommandEncoder *m_DummyReplayComputeCommandEncoder = NULL;

  MetalReplay *m_Replay = NULL;

  // Back buffer and swap chain emulation
  Threading::CriticalSection m_CapturePotentialBackBuffersLock;
  std::unordered_set<WrappedMTLTexture *> m_CapturePotentialBackBuffers;
  Threading::CriticalSection m_CaptureOutputLayersLock;
  std::unordered_set<CA::MetalLayer *> m_CaptureOutputLayers;
  WrappedMTLTexture *m_CapturedBackbuffer = NULL;
  Threading::CriticalSection m_CaptureDrawablesLock;
  rdcflatmap<MTL::Drawable *, MetalDrawableInfo> m_CaptureDrawableInfos;

  CaptureState m_State;
  bool m_AppControlledCapture = false;
  SDFile *m_StructuredFile = NULL;

  uint64_t threadSerialiserTLSSlot;
  Threading::CriticalSection m_ThreadSerialisersLock;
  rdcarray<WriteSerialiser *> m_ThreadSerialisers;
  uint64_t m_SectionVersion = 0;

  MetalCapturer m_Capturer;
  uint32_t m_FrameCounter = 0;
  rdcarray<FrameDescription> m_CapturedFrames;
  Threading::RWLock m_CapTransitionLock;
  MetalResourceRecord *m_FrameCaptureRecord = NULL;

  // record the command buffer records to insert them individually
  // (even if they were recorded locklessly in parallel)
  // queue submit order will enforce/display ordering, record order is not important
  Threading::CriticalSection m_CaptureCommandBuffersLock;
  rdcarray<MetalResourceRecord *> m_CaptureCommandBuffersEnqueued;
  rdcarray<MetalResourceRecord *> m_CaptureCommandBuffersSubmitted;

  PerformanceTimer m_CaptureTimer;
  MetalInitParams m_InitParams;

  MTL::CommandQueue *m_mtlCommandQueue = NULL;
};

inline void MetalCapturer::StartFrameCapture(DeviceOwnedWindow devWnd)
{
  return m_Device.StartFrameCapture(devWnd);
}
inline bool MetalCapturer::EndFrameCapture(DeviceOwnedWindow devWnd)
{
  return m_Device.EndFrameCapture(devWnd);
}
inline bool MetalCapturer::DiscardFrameCapture(DeviceOwnedWindow devWnd)
{
  return m_Device.DiscardFrameCapture(devWnd);
}
