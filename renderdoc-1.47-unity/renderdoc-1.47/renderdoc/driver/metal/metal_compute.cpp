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

#include "metal_compute.h"
#include "metal_buffer.h"
#include "metal_command_buffer.h"
#include "metal_device.h"
#include "metal_function.h"
#include "metal_state.h"
#include "metal_texture.h"

WrappedMTLComputePipelineState::WrappedMTLComputePipelineState(MTL::ComputePipelineState *real,
    ResourceId id, WrappedMTLDevice *device) : WrappedMTLObject(real, id, device, device->GetStateRef())
{ if(real && id != ResourceId()) AllocateObjCBridge(this); }
WrappedMTLComputeCommandEncoder::WrappedMTLComputeCommandEncoder(MTL::ComputeCommandEncoder *real,
    ResourceId id, WrappedMTLDevice *device) : WrappedMTLObject(real, id, device, device->GetStateRef())
{ if(real && id != ResourceId()) AllocateObjCBridge(this); }

template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_endEncoding(SerialiserType &ser)
{
  SERIALISE_ELEMENT_LOCAL(ComputeCommandEncoder, this);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!ComputeCommandEncoder) return false;
    Unwrap(ComputeCommandEncoder)->endEncoding(); m_Device->EndReplayEncoder(ComputeCommandEncoder);
  }
  return true;
}
void WrappedMTLComputeCommandEncoder::endEncoding()
{
  SERIALISE_TIME_CALL(Unwrap(this)->endEncoding());
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_endEncoding);
    Serialise_endEncoding(ser);
    auto record = GetRecord(m_CommandBuffer); record->AddChunk(scope.Get());
    
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, endEncoding);

template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_setComputePipelineState(SerialiserType &ser, WrappedMTLComputePipelineState * pipeline)
{
  SERIALISE_ELEMENT_LOCAL(ComputeCommandEncoder, this);
  SERIALISE_ELEMENT(pipeline);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!ComputeCommandEncoder) return false;
    if(!pipeline) return false;
    Unwrap(ComputeCommandEncoder)->setComputePipelineState(Unwrap(pipeline));
    m_Device->m_ReplayComputePipeline = pipeline;
    m_Device->RecordState("Compute pipeline", ToStr(GetResID(pipeline)));
  }
  return true;
}
void WrappedMTLComputeCommandEncoder::setComputePipelineState(WrappedMTLComputePipelineState * pipeline)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setComputePipelineState(Unwrap(pipeline)));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_setComputePipelineState);
    Serialise_setComputePipelineState(ser, pipeline);
    auto record = GetRecord(m_CommandBuffer); record->AddChunk(scope.Get());
    record->MarkResourceFrameReferenced(GetResID(pipeline), eFrameRef_Read);
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, setComputePipelineState, WrappedMTLComputePipelineState * pipeline);

template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_setBuffer(SerialiserType &ser, WrappedMTLBuffer * buffer, NS::UInteger offset, NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(ComputeCommandEncoder, this);
  SERIALISE_ELEMENT(buffer);
  SERIALISE_ELEMENT(offset);
  SERIALISE_ELEMENT(index);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!ComputeCommandEncoder) return false;
    if(index >= 31 || (buffer && offset > Unwrap(buffer)->length())) return false;
    Unwrap(ComputeCommandEncoder)->setBuffer(Unwrap(buffer), offset, index);
    MetalPipe::BufferBinding binding; binding.slot = (uint32_t)index;
    binding.buffer.resourceId = GetResID(buffer); binding.buffer.byteOffset = offset;
    binding.buffer.byteSize = buffer ? Unwrap(buffer)->length() - offset : 0;
    m_Device->m_MetalBuffers[2][(uint32_t)index] = binding;
  }
  return true;
}
void WrappedMTLComputeCommandEncoder::setBuffer(WrappedMTLBuffer * buffer, NS::UInteger offset, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setBuffer(Unwrap(buffer), offset, index));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_setBuffer);
    Serialise_setBuffer(ser, buffer, offset, index);
    auto record = GetRecord(m_CommandBuffer); record->AddChunk(scope.Get());
    record->MarkResourceFrameReferenced(GetResID(buffer), eFrameRef_ReadBeforeWrite);
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, setBuffer, WrappedMTLBuffer * buffer, NS::UInteger offset, NS::UInteger index);

template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_setBufferOffset(SerialiserType &ser, NS::UInteger offset, NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(ComputeCommandEncoder, this);
  SERIALISE_ELEMENT(offset);
  SERIALISE_ELEMENT(index);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!ComputeCommandEncoder) return false;
    auto it = m_Device->m_MetalBuffers[2].find((uint32_t)index);
    if(index >= 31 || it == m_Device->m_MetalBuffers[2].end() || it->second.buffer.resourceId == ResourceId()) return false;
    auto object = GetResourceManager()->GetResource(it->second.buffer.resourceId);
    if(!object || offset > Unwrap((WrappedMTLBuffer *)object)->length()) return false;
    Unwrap(ComputeCommandEncoder)->setBufferOffset(offset, index);
    it->second.buffer.byteOffset = offset;
    it->second.buffer.byteSize = Unwrap((WrappedMTLBuffer *)object)->length() - offset;
  }
  return true;
}
void WrappedMTLComputeCommandEncoder::setBufferOffset(NS::UInteger offset, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setBufferOffset(offset, index));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_setBufferOffset);
    Serialise_setBufferOffset(ser, offset, index);
    auto record = GetRecord(m_CommandBuffer); record->AddChunk(scope.Get());
    
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, setBufferOffset, NS::UInteger offset, NS::UInteger index);

template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_setTexture(SerialiserType &ser, WrappedMTLTexture * texture, NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(ComputeCommandEncoder, this);
  SERIALISE_ELEMENT(texture);
  SERIALISE_ELEMENT(index);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!ComputeCommandEncoder) return false;
    if(index >= 128) return false;
    Unwrap(ComputeCommandEncoder)->setTexture(Unwrap(texture), index);
    m_Device->m_ReplayTextures[2][(uint32_t)index] = GetResID(texture);
  }
  return true;
}
void WrappedMTLComputeCommandEncoder::setTexture(WrappedMTLTexture * texture, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setTexture(Unwrap(texture), index));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_setTexture);
    Serialise_setTexture(ser, texture, index);
    auto record = GetRecord(m_CommandBuffer); record->AddChunk(scope.Get());
    record->MarkResourceFrameReferenced(GetResID(texture), eFrameRef_ReadBeforeWrite);
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, setTexture, WrappedMTLTexture * texture, NS::UInteger index);

template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_setSamplerState(SerialiserType &ser, WrappedMTLSamplerState * sampler, NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(ComputeCommandEncoder, this);
  SERIALISE_ELEMENT(sampler);
  SERIALISE_ELEMENT(index);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!ComputeCommandEncoder) return false;
    if(index >= 16) return false;
    Unwrap(ComputeCommandEncoder)->setSamplerState(Unwrap(sampler), index);
    m_Device->m_ComputeSamplerLOD.erase((uint32_t)index);
    m_Device->m_ReplaySamplers[2][(uint32_t)index] = GetResID(sampler);
  }
  return true;
}
void WrappedMTLComputeCommandEncoder::setSamplerState(WrappedMTLSamplerState * sampler, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setSamplerState(Unwrap(sampler), index));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_setSamplerState);
    Serialise_setSamplerState(ser, sampler, index);
    auto record = GetRecord(m_CommandBuffer); record->AddChunk(scope.Get());
    record->MarkResourceFrameReferenced(GetResID(sampler), eFrameRef_Read);
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, setSamplerState, WrappedMTLSamplerState * sampler, NS::UInteger index);

template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_setSamplerStateLOD(SerialiserType &ser, WrappedMTLSamplerState * sampler, float minimum, float maximum, NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(ComputeCommandEncoder, this);
  SERIALISE_ELEMENT(sampler);
  SERIALISE_ELEMENT(minimum);
  SERIALISE_ELEMENT(maximum);
  SERIALISE_ELEMENT(index);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!ComputeCommandEncoder) return false;
    if(index >= 16) return false;
    Unwrap(ComputeCommandEncoder)->setSamplerState(Unwrap(sampler), minimum, maximum, index);
    m_Device->m_ReplaySamplers[2][(uint32_t)index] = GetResID(sampler);
    m_Device->m_ComputeSamplerLOD[(uint32_t)index] = {minimum, maximum};
  }
  return true;
}
void WrappedMTLComputeCommandEncoder::setSamplerStateLOD(WrappedMTLSamplerState * sampler, float minimum, float maximum, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setSamplerState(Unwrap(sampler), minimum, maximum, index));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_setSamplerStateLOD);
    Serialise_setSamplerStateLOD(ser, sampler, minimum, maximum, index);
    auto record = GetRecord(m_CommandBuffer); record->AddChunk(scope.Get());
    record->MarkResourceFrameReferenced(GetResID(sampler), eFrameRef_Read);
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, setSamplerStateLOD, WrappedMTLSamplerState * sampler, float minimum, float maximum, NS::UInteger index);

template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_setThreadgroupMemoryLength(SerialiserType &ser, NS::UInteger length, NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(ComputeCommandEncoder, this);
  SERIALISE_ELEMENT(length);
  SERIALISE_ELEMENT(index);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!ComputeCommandEncoder) return false;
    if(index >= 31) return false;
    Unwrap(ComputeCommandEncoder)->setThreadgroupMemoryLength(length, index);
    m_Device->m_MetalState.threadgroupMemory.resize(RDCMAX(m_Device->m_MetalState.threadgroupMemory.size(), size_t(index + 1)));
    m_Device->m_MetalState.threadgroupMemory[index] = length;
  }
  return true;
}
void WrappedMTLComputeCommandEncoder::setThreadgroupMemoryLength(NS::UInteger length, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setThreadgroupMemoryLength(length, index));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_setThreadgroupMemoryLength);
    Serialise_setThreadgroupMemoryLength(ser, length, index);
    auto record = GetRecord(m_CommandBuffer); record->AddChunk(scope.Get());
    
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, setThreadgroupMemoryLength, NS::UInteger length, NS::UInteger index);

template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_dispatchThreadgroups(SerialiserType &ser, MTL::Size groups, MTL::Size threads)
{
  SERIALISE_ELEMENT_LOCAL(ComputeCommandEncoder, this);
  SERIALISE_ELEMENT(groups);
  SERIALISE_ELEMENT(threads);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!ComputeCommandEncoder) return false;
    Unwrap(ComputeCommandEncoder)->dispatchThreadgroups(groups, threads);
    m_Device->RecordDispatch(groups, threads, false);
  }
  return true;
}
void WrappedMTLComputeCommandEncoder::dispatchThreadgroups(MTL::Size groups, MTL::Size threads)
{
  SERIALISE_TIME_CALL(Unwrap(this)->dispatchThreadgroups(groups, threads));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_dispatchThreadgroups);
    Serialise_dispatchThreadgroups(ser, groups, threads);
    auto record = GetRecord(m_CommandBuffer); record->AddChunk(scope.Get());
    
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, dispatchThreadgroups, MTL::Size groups, MTL::Size threads);

template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_dispatchThreads(SerialiserType &ser, MTL::Size grid, MTL::Size threads)
{
  SERIALISE_ELEMENT_LOCAL(ComputeCommandEncoder, this);
  SERIALISE_ELEMENT(grid);
  SERIALISE_ELEMENT(threads);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!ComputeCommandEncoder) return false;
    Unwrap(ComputeCommandEncoder)->dispatchThreads(grid, threads);
    m_Device->RecordDispatch(grid, threads, true);
  }
  return true;
}
void WrappedMTLComputeCommandEncoder::dispatchThreads(MTL::Size grid, MTL::Size threads)
{
  SERIALISE_TIME_CALL(Unwrap(this)->dispatchThreads(grid, threads));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_dispatchThreads);
    Serialise_dispatchThreads(ser, grid, threads);
    auto record = GetRecord(m_CommandBuffer); record->AddChunk(scope.Get());
    
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, dispatchThreads, MTL::Size grid, MTL::Size threads);

template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_memoryBarrierWithScope(SerialiserType &ser, MTL::BarrierScope barriers)
{
  SERIALISE_ELEMENT_LOCAL(ComputeCommandEncoder, this);
  SERIALISE_ELEMENT_LOCAL(barrierFlags, (uint32_t)barriers);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!ComputeCommandEncoder) return false;
    Unwrap(ComputeCommandEncoder)->memoryBarrier((MTL::BarrierScope)barrierFlags);
  }
  return true;
}
void WrappedMTLComputeCommandEncoder::memoryBarrierWithScope(MTL::BarrierScope barriers)
{
  SERIALISE_TIME_CALL(Unwrap(this)->memoryBarrier(barriers));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_memoryBarrierWithScope);
    Serialise_memoryBarrierWithScope(ser, barriers);
    auto record = GetRecord(m_CommandBuffer); record->AddChunk(scope.Get());
    
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, memoryBarrierWithScope, MTL::BarrierScope barriers);

template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_setBytes(SerialiserType &ser, const void *bytes,
    NS::UInteger length, NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(ComputeCommandEncoder, this);
  SERIALISE_ELEMENT(index);
  bytebuf data;
  if(ser.IsWriting()) { data.resize(length); if(length) memcpy(data.data(), bytes, length); }
  SERIALISE_ELEMENT(data);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!ComputeCommandEncoder || index >= 31 || data.size() > 4096) return false;
    Unwrap(ComputeCommandEncoder)->setBytes(data.data(), data.size(), index);
    MetalPipe::BufferBinding binding; binding.slot = (uint32_t)index;
    binding.inlineData = data; m_Device->m_MetalBuffers[2][(uint32_t)index] = binding;
  }
  return true;
}
void WrappedMTLComputeCommandEncoder::setBytes(const void *bytes, NS::UInteger length, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setBytes(bytes, length, index));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER(); SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_setBytes);
    Serialise_setBytes(ser, bytes, length, index); GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, setBytes, const void *bytes, NS::UInteger length, NS::UInteger index);

// Arguments remain on the GPU: preceding dispatches may write them in this same encoder.
// The replay loader resolves UI dimensions with a prefix replay before this event.
template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_dispatchThreadgroupsIndirect(SerialiserType &ser,
    WrappedMTLBuffer *buffer, NS::UInteger offset, MTL::Size threads)
{
  SERIALISE_ELEMENT_LOCAL(ComputeCommandEncoder, this);
  SERIALISE_ELEMENT(buffer);
  SERIALISE_ELEMENT(offset);
  SERIALISE_ELEMENT(threads);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!ComputeCommandEncoder || !buffer || offset % 4 ||
        offset > Unwrap(buffer)->length() || Unwrap(buffer)->length() - offset < 12) return false;
    auto &args = m_Device->m_IndirectDispatches[m_Device->m_ReplayEvent];
    args.buffer = GetResID(buffer); args.offset = offset; args.threads = threads;
    Unwrap(ComputeCommandEncoder)->dispatchThreadgroups(Unwrap(buffer), offset, threads);
    m_Device->RecordDispatch(args.groups, threads, false);
    m_Device->m_MetalState.indirectBuffer = args.buffer;
    m_Device->m_MetalState.indirectOffset = offset;
    if(IsLoading(m_State))
    {
      auto &action = m_Device->m_ReplayActions.back();
      action.flags |= ActionFlags::Indirect;
      action.customName = "dispatchThreadgroups(indirect)";
    }
  }
  return true;
}
void WrappedMTLComputeCommandEncoder::dispatchThreadgroupsIndirect(WrappedMTLBuffer *buffer,
    NS::UInteger offset, MTL::Size threads)
{
  SERIALISE_TIME_CALL(Unwrap(this)->dispatchThreadgroups(Unwrap(buffer), offset, threads));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_dispatchThreadgroupsIndirect);
    Serialise_dispatchThreadgroupsIndirect(ser, buffer, offset, threads);
    auto record = GetRecord(m_CommandBuffer); record->AddChunk(scope.Get());
    record->MarkResourceFrameReferenced(GetResID(buffer), eFrameRef_Read);
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, dispatchThreadgroupsIndirect,
    WrappedMTLBuffer *buffer, NS::UInteger offset, MTL::Size threads);

template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_pushDebugGroup(SerialiserType &ser, NS::String *string)
{
  SERIALISE_ELEMENT_LOCAL(Encoder, this);
  SERIALISE_ELEMENT(string).Important();
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!Encoder) return false;
    ActionDescription action; action.customName = (string ? string->utf8String() : "Debug marker");
    action.flags = ActionFlags::PushMarker; AddAction(action);
  }
  return true;
}
void WrappedMTLComputeCommandEncoder::pushDebugGroup(NS::String *string)
{
  SERIALISE_TIME_CALL(Unwrap(this)->pushDebugGroup(string));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER(); SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_pushDebugGroup);
    Serialise_pushDebugGroup(ser, string); GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, pushDebugGroup, NS::String *string);

template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_popDebugGroup(SerialiserType &ser)
{
  SERIALISE_ELEMENT_LOCAL(Encoder, this);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!Encoder) return false;
    ActionDescription action; action.customName = "End debug group";
    action.flags = ActionFlags::PopMarker; AddAction(action);
  }
  return true;
}
void WrappedMTLComputeCommandEncoder::popDebugGroup()
{
  SERIALISE_TIME_CALL(Unwrap(this)->popDebugGroup());
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER(); SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_popDebugGroup);
    Serialise_popDebugGroup(ser); GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, popDebugGroup);

template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_insertDebugSignpost(SerialiserType &ser, NS::String *string)
{
  SERIALISE_ELEMENT_LOCAL(Encoder, this);
  SERIALISE_ELEMENT(string).Important();
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!Encoder) return false;
    ActionDescription action; action.customName = (string ? string->utf8String() : "Debug marker");
    action.flags = ActionFlags::SetMarker; AddAction(action);
  }
  return true;
}
void WrappedMTLComputeCommandEncoder::insertDebugSignpost(NS::String *string)
{
  SERIALISE_TIME_CALL(Unwrap(this)->insertDebugSignpost(string));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER(); SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_insertDebugSignpost);
    Serialise_insertDebugSignpost(ser, string); GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, insertDebugSignpost, NS::String *string);
