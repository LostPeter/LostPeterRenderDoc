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

#include "metal_render_command_encoder.h"
#include "metal_buffer.h"
#include "metal_command_buffer.h"
#include "metal_manager.h"
#include "metal_render_pipeline_state.h"
#include "metal_texture.h"
#include "metal_state.h"
#include "metal_function.h"

WrappedMTLRenderCommandEncoder::WrappedMTLRenderCommandEncoder(
    MTL::RenderCommandEncoder *realMTLRenderCommandEncoder, ResourceId objId,
    WrappedMTLDevice *wrappedMTLDevice)
    : WrappedMTLObject(realMTLRenderCommandEncoder, objId, wrappedMTLDevice,
                       wrappedMTLDevice->GetStateRef())
{
  if(realMTLRenderCommandEncoder && objId != ResourceId())
    AllocateObjCBridge(this);
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setRenderPipelineState(
    SerialiserType &ser, WrappedMTLRenderPipelineState *pipelineState)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(pipelineState).Important();

  SERIALISE_CHECK_READ_ERRORS();

  // TODO: implement RD MTL replay
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setRenderPipelineState(Unwrap(pipelineState));
    m_Device->m_ReplayPipeline = GetResID(pipelineState);
    m_Device->m_ReplayPipelineObject = pipelineState;
    if(pipelineState && pipelineState->descriptor.vertexFunction)
      m_Device->RecordState("Vertex function", Unwrap(pipelineState->descriptor.vertexFunction)->name()->utf8String());
    if(pipelineState && pipelineState->descriptor.fragmentFunction)
      m_Device->RecordState("Fragment function", Unwrap(pipelineState->descriptor.fragmentFunction)->name()->utf8String());
    m_Device->RecordState("Pipeline", ToStr(GetResID(pipelineState)));
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setRenderPipelineState(WrappedMTLRenderPipelineState *pipelineState)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setRenderPipelineState(Unwrap(pipelineState)));

  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setRenderPipelineState);
      Serialise_setRenderPipelineState(ser, pipelineState);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(m_CommandBuffer);
    bufferRecord->AddChunk(chunk);
    bufferRecord->MarkResourceFrameReferenced(GetResID(pipelineState), eFrameRef_Read);
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setVertexBuffer(SerialiserType &ser,
                                                               WrappedMTLBuffer *buffer,
                                                               NS::UInteger offset,
                                                               NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(buffer).Important();
  SERIALISE_ELEMENT(offset);
  SERIALISE_ELEMENT(index).Important();

  SERIALISE_CHECK_READ_ERRORS();

  // TODO: implement RD MTL replay
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    if(index >= 31) return false;
    Unwrap(RenderCommandEncoder)->setVertexBuffer(Unwrap(buffer), offset, index);
    MetalPipe::BufferBinding binding; binding.slot = (uint32_t)index;
    binding.buffer.resourceId = GetResID(buffer); binding.buffer.byteOffset = offset;
    binding.buffer.byteSize = buffer && offset <= Unwrap(buffer)->length() ? Unwrap(buffer)->length() - offset : 0;
    m_Device->m_MetalBuffers[0][(uint32_t)index] = binding;
    m_Device->m_ReplayVBuffers.resize(RDCMAX(m_Device->m_ReplayVBuffers.size(), size_t(index + 1)));
    m_Device->m_ReplayVBuffers[index].resourceId = GetResID(buffer);
    m_Device->m_ReplayVBuffers[index].byteOffset = offset;
    m_Device->m_ReplayVBuffers[index].byteSize = buffer ? Unwrap(buffer)->length() - offset : 0;
    m_Device->RecordState("setVertexBuffer " + ToStr(index), ToStr(GetResID(buffer)) + " offset " + ToStr(offset));
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setVertexBuffer(WrappedMTLBuffer *buffer, NS::UInteger offset,
                                                     NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setVertexBuffer(Unwrap(buffer), offset, index));

  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setVertexBuffer);
      Serialise_setVertexBuffer(ser, buffer, offset, index);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(m_CommandBuffer);
    bufferRecord->AddChunk(chunk);
    bufferRecord->MarkResourceFrameReferenced(GetResID(buffer), eFrameRef_Read);
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setFragmentBuffer(SerialiserType &ser,
                                                                 WrappedMTLBuffer *buffer,
                                                                 NS::UInteger offset,
                                                                 NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(buffer).Important();
  SERIALISE_ELEMENT(offset);
  SERIALISE_ELEMENT(index).Important();

  SERIALISE_CHECK_READ_ERRORS();

  // TODO: implement RD MTL replay
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setFragmentBuffer(Unwrap(buffer), offset, index);
    MetalPipe::BufferBinding binding; binding.slot = (uint32_t)index;
    binding.buffer.resourceId = GetResID(buffer); binding.buffer.byteOffset = offset;
    binding.buffer.byteSize = buffer && offset <= Unwrap(buffer)->length() ? Unwrap(buffer)->length() - offset : 0;
    m_Device->m_MetalBuffers[1][(uint32_t)index] = binding;
    m_Device->RecordState("setFragmentBuffer " + ToStr(index), ToStr(GetResID(buffer)) + " offset " + ToStr(offset));
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setFragmentBuffer(WrappedMTLBuffer *buffer,
                                                       NS::UInteger offset, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setFragmentBuffer(Unwrap(buffer), offset, index));

  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setFragmentBuffer);
      Serialise_setFragmentBuffer(ser, buffer, offset, index);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(m_CommandBuffer);
    bufferRecord->AddChunk(chunk);
    bufferRecord->MarkResourceFrameReferenced(GetResID(buffer), eFrameRef_Read);
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setFragmentTexture(SerialiserType &ser,
                                                                  WrappedMTLTexture *texture,
                                                                  NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(texture).Important();
  SERIALISE_ELEMENT(index).Important();

  SERIALISE_CHECK_READ_ERRORS();

  // TODO: implement RD MTL replay
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setFragmentTexture(Unwrap(texture), index);
    m_Device->m_ReplayTextures[1][(uint32_t)index] = GetResID(texture);
    m_Device->RecordState("setFragmentTexture " + ToStr(index), ToStr(GetResID(texture)));
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setFragmentTexture(WrappedMTLTexture *texture, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setFragmentTexture(Unwrap(texture), index));

  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setFragmentTexture);
      Serialise_setFragmentTexture(ser, texture, index);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(m_CommandBuffer);
    bufferRecord->AddChunk(chunk);
    bufferRecord->MarkResourceFrameReferenced(GetResID(texture), eFrameRef_Read);
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setViewport(SerialiserType &ser,
                                                           MTL::Viewport &viewport)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(viewport).Important();

  SERIALISE_CHECK_READ_ERRORS();

  // TODO: implement RD MTL replay
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setViewport(viewport);
    m_Device->m_MetalState.rasterizer.viewport = Viewport((float)viewport.originX, (float)viewport.originY, (float)viewport.width, (float)viewport.height, (float)viewport.znear, (float)viewport.zfar);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setViewport(MTL::Viewport &viewport)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setViewport(viewport));

  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setViewport);
      Serialise_setViewport(ser, viewport);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(m_CommandBuffer);
    bufferRecord->AddChunk(chunk);
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_drawPrimitives(
    SerialiserType &ser, MTL::PrimitiveType primitiveType, NS::UInteger vertexStart,
    NS::UInteger vertexCount, NS::UInteger instanceCount, NS::UInteger baseInstance)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(primitiveType);
  SERIALISE_ELEMENT(vertexStart);
  SERIALISE_ELEMENT(vertexCount).Important();
  SERIALISE_ELEMENT(instanceCount);
  SERIALISE_ELEMENT(baseInstance);

  SERIALISE_CHECK_READ_ERRORS();

  // TODO: implement RD MTL replay
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    m_Device->m_ReplayTopology = primitiveType;
    m_Device->m_ReplayIBuffer = BoundVBuffer();
    m_Device->ApplyShaderTrace(Unwrap(RenderCommandEncoder));
    Unwrap(RenderCommandEncoder)->drawPrimitives(primitiveType, vertexStart, vertexCount, instanceCount, baseInstance);
    m_Device->RecordDraw(vertexCount, instanceCount, vertexStart, 0, baseInstance, false, 0);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::drawPrimitives(MTL::PrimitiveType primitiveType,
                                                    NS::UInteger vertexStart,
                                                    NS::UInteger vertexCount,
                                                    NS::UInteger instanceCount,
                                                    NS::UInteger baseInstance)
{
  SERIALISE_TIME_CALL(Unwrap(this)->drawPrimitives(primitiveType, vertexStart, vertexCount,
                                                   instanceCount, baseInstance));

  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_drawPrimitives_instanced);
      Serialise_drawPrimitives(ser, primitiveType, vertexStart, vertexCount, instanceCount,
                               baseInstance);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(m_CommandBuffer);
    bufferRecord->AddChunk(chunk);
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

void WrappedMTLRenderCommandEncoder::drawPrimitives(MTL::PrimitiveType primitiveType,
                                                    NS::UInteger vertexStart,
                                                    NS::UInteger vertexCount)
{
  drawPrimitives(primitiveType, vertexStart, vertexCount, 1, 0);
}

void WrappedMTLRenderCommandEncoder::drawPrimitives(MTL::PrimitiveType primitiveType,
                                                    NS::UInteger vertexStart,
                                                    NS::UInteger vertexCount,
                                                    NS::UInteger instanceCount)
{
  drawPrimitives(primitiveType, vertexStart, vertexCount, instanceCount, 0);
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_endEncoding(SerialiserType &ser)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);

  SERIALISE_CHECK_READ_ERRORS();

  // TODO: implement RD MTL replay
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->endEncoding();
    m_Device->EndReplayEncoder(RenderCommandEncoder);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::endEncoding()
{
  SERIALISE_TIME_CALL(Unwrap(this)->endEncoding());

  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_endEncoding);
      Serialise_endEncoding(ser);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(m_CommandBuffer);
    bufferRecord->AddChunk(chunk);
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, endEncoding);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setRenderPipelineState,
                                WrappedMTLRenderPipelineState *pipelineState);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setVertexBuffer,
                                WrappedMTLBuffer *buffer, NS::UInteger offset, NS::UInteger index);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setFragmentBuffer,
                                WrappedMTLBuffer *buffer, NS::UInteger offset, NS::UInteger index);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setFragmentTexture,
                                WrappedMTLTexture *texture, NS::UInteger index);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setViewport,
                                MTL::Viewport &viewport);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, drawPrimitives,
                                MTL::PrimitiveType primitiveType, NS::UInteger vertexStart,
                                NS::UInteger vertexCount, NS::UInteger instanceCount,
                                NS::UInteger baseInstance);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setVertexTexture(SerialiserType &ser, WrappedMTLTexture * texture, NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(texture);
  SERIALISE_ELEMENT(index);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setVertexTexture(Unwrap(texture), index);
    m_Device->m_ReplayTextures[0][(uint32_t)index] = GetResID(texture);
    m_Device->RecordState("setVertexTexture " + ToStr(index), ToStr(GetResID(texture)));
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setVertexTexture(WrappedMTLTexture * texture, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setVertexTexture(Unwrap(texture), index));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setVertexTexture);
    Serialise_setVertexTexture(ser, texture, index);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
    record->MarkResourceFrameReferenced(GetResID(texture), eFrameRef_Read);
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setVertexTexture, WrappedMTLTexture * texture, NS::UInteger index);
template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setVertexSamplerState(SerialiserType &ser, WrappedMTLSamplerState * sampler, NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(sampler);
  SERIALISE_ELEMENT(index);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setVertexSamplerState(Unwrap(sampler), index);
    m_Device->m_ReplaySamplers[0][(uint32_t)index] = GetResID(sampler);
    m_Device->RecordState("setVertexSamplerState " + ToStr(index), ToStr(GetResID(sampler)));
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setVertexSamplerState(WrappedMTLSamplerState * sampler, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setVertexSamplerState(Unwrap(sampler), index));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setVertexSamplerState);
    Serialise_setVertexSamplerState(ser, sampler, index);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
    record->MarkResourceFrameReferenced(GetResID(sampler), eFrameRef_Read);
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setVertexSamplerState, WrappedMTLSamplerState * sampler, NS::UInteger index);
template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setVertexBufferOffset(SerialiserType &ser, NS::UInteger offset, NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(offset);
  SERIALISE_ELEMENT(index);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    if(index >= m_Device->m_ReplayVBuffers.size()) return false;
    Unwrap(RenderCommandEncoder)->setVertexBufferOffset(offset, index);
    auto &binding = m_Device->m_MetalBuffers[0][(uint32_t)index];
    uint64_t length = binding.buffer.byteOffset + binding.buffer.byteSize;
    binding.buffer.byteOffset = offset; binding.buffer.byteSize = offset <= length ? length - offset : 0;
    m_Device->m_ReplayVBuffers[index].byteOffset = offset;
    m_Device->RecordState("setVertexBufferOffset " + ToStr(index), ToStr(offset));
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setVertexBufferOffset(NS::UInteger offset, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setVertexBufferOffset(offset, index));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setVertexBufferOffset);
    Serialise_setVertexBufferOffset(ser, offset, index);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setVertexBufferOffset, NS::UInteger offset, NS::UInteger index);
template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setFragmentSamplerState(SerialiserType &ser, WrappedMTLSamplerState * sampler, NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(sampler);
  SERIALISE_ELEMENT(index);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setFragmentSamplerState(Unwrap(sampler), index);
    m_Device->m_ReplaySamplers[1][(uint32_t)index] = GetResID(sampler);
    m_Device->RecordState("setFragmentSamplerState " + ToStr(index), ToStr(GetResID(sampler)));
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setFragmentSamplerState(WrappedMTLSamplerState * sampler, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setFragmentSamplerState(Unwrap(sampler), index));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setFragmentSamplerState);
    Serialise_setFragmentSamplerState(ser, sampler, index);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
    record->MarkResourceFrameReferenced(GetResID(sampler), eFrameRef_Read);
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setFragmentSamplerState, WrappedMTLSamplerState * sampler, NS::UInteger index);
template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setFragmentBufferOffset(SerialiserType &ser, NS::UInteger offset, NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(offset);
  SERIALISE_ELEMENT(index);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setFragmentBufferOffset(offset, index);
    auto &binding = m_Device->m_MetalBuffers[1][(uint32_t)index];
    uint64_t length = binding.buffer.byteOffset + binding.buffer.byteSize;
    binding.buffer.byteOffset = offset; binding.buffer.byteSize = offset <= length ? length - offset : 0;
    m_Device->RecordState("setFragmentBufferOffset " + ToStr(index), ToStr(offset));
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setFragmentBufferOffset(NS::UInteger offset, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setFragmentBufferOffset(offset, index));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setFragmentBufferOffset);
    Serialise_setFragmentBufferOffset(ser, offset, index);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setFragmentBufferOffset, NS::UInteger offset, NS::UInteger index);
template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setDepthStencilState(SerialiserType &ser, WrappedMTLDepthStencilState * state)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(state);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setDepthStencilState(Unwrap(state));
    m_Device->m_MetalDepthState = GetResID(state);
    m_Device->RecordState("setDepthStencilState", ToStr(GetResID(state)));
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setDepthStencilState(WrappedMTLDepthStencilState * state)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setDepthStencilState(Unwrap(state)));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setDepthStencilState);
    Serialise_setDepthStencilState(ser, state);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
    record->MarkResourceFrameReferenced(GetResID(state), eFrameRef_Read);
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setDepthStencilState, WrappedMTLDepthStencilState * state);
template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setCullMode(SerialiserType &ser, MTL::CullMode value)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(value);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setCullMode(value);
    m_Device->m_MetalState.rasterizer.cullMode = ToStr(value);
    m_Device->RecordState("setCullMode", ToStr(value));
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setCullMode(MTL::CullMode value)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setCullMode(value));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setCullMode);
    Serialise_setCullMode(ser, value);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setCullMode, MTL::CullMode value);
template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setFrontFacingWinding(SerialiserType &ser, MTL::Winding value)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(value);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setFrontFacingWinding(value);
    m_Device->m_MetalState.rasterizer.winding = ToStr(value);
    m_Device->RecordState("setFrontFacingWinding", ToStr(value));
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setFrontFacingWinding(MTL::Winding value)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setFrontFacingWinding(value));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setFrontFacingWinding);
    Serialise_setFrontFacingWinding(ser, value);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setFrontFacingWinding, MTL::Winding value);
template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setDepthClipMode(SerialiserType &ser, MTL::DepthClipMode value)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(value);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setDepthClipMode(value);
    m_Device->m_MetalState.rasterizer.depthClipMode = ToStr(value);
    m_Device->RecordState("setDepthClipMode", ToStr(value));
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setDepthClipMode(MTL::DepthClipMode value)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setDepthClipMode(value));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setDepthClipMode);
    Serialise_setDepthClipMode(ser, value);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setDepthClipMode, MTL::DepthClipMode value);
template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setTriangleFillMode(SerialiserType &ser, MTL::TriangleFillMode value)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(value);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setTriangleFillMode(value);
    m_Device->m_MetalState.rasterizer.fillMode = ToStr(value);
    m_Device->RecordState("setTriangleFillMode", ToStr(value));
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setTriangleFillMode(MTL::TriangleFillMode value)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setTriangleFillMode(value));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setTriangleFillMode);
    Serialise_setTriangleFillMode(ser, value);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setTriangleFillMode, MTL::TriangleFillMode value);
template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setScissorRect(SerialiserType &ser, MTL::ScissorRect rect)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(rect);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setScissorRect(rect);
    m_Device->m_MetalState.rasterizer.scissor = Scissor((int)rect.x, (int)rect.y, (int)rect.width, (int)rect.height);
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setScissorRect(MTL::ScissorRect rect)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setScissorRect(rect));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setScissorRect);
    Serialise_setScissorRect(ser, rect);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setScissorRect, MTL::ScissorRect rect);
template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setDepthBias(SerialiserType &ser, float depthBias, float slopeScale, float clamp)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(depthBias);
  SERIALISE_ELEMENT(slopeScale);
  SERIALISE_ELEMENT(clamp);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setDepthBias(depthBias, slopeScale, clamp);
    m_Device->m_MetalState.rasterizer.depthBias = depthBias;
    m_Device->m_MetalState.rasterizer.slopeScale = slopeScale;
    m_Device->m_MetalState.rasterizer.depthBiasClamp = clamp;
    m_Device->RecordState("setDepthBias", ToStr(depthBias));
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setDepthBias(float depthBias, float slopeScale, float clamp)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setDepthBias(depthBias, slopeScale, clamp));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setDepthBias);
    Serialise_setDepthBias(ser, depthBias, slopeScale, clamp);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setDepthBias, float depthBias, float slopeScale, float clamp);
template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setBlendColor(SerialiserType &ser, float red, float green, float blue, float alpha)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(red);
  SERIALISE_ELEMENT(green);
  SERIALISE_ELEMENT(blue);
  SERIALISE_ELEMENT(alpha);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setBlendColor(red, green, blue, alpha);
    m_Device->m_MetalState.blendColor = FloatVector(red, green, blue, alpha);
    m_Device->RecordState("setBlendColor", ToStr(red));
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setBlendColor(float red, float green, float blue, float alpha)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setBlendColor(red, green, blue, alpha));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setBlendColor);
    Serialise_setBlendColor(ser, red, green, blue, alpha);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setBlendColor, float red, float green, float blue, float alpha);
template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setStencilReferenceValue(SerialiserType &ser, uint32_t value)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(value);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setStencilReferenceValue(value);
    m_Device->m_MetalState.depthStencil.front.reference = value;
    m_Device->m_MetalState.depthStencil.back.reference = value;
    m_Device->RecordState("setStencilReferenceValue", ToStr(value));
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setStencilReferenceValue(uint32_t value)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setStencilReferenceValue(value));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setStencilReferenceValue);
    Serialise_setStencilReferenceValue(ser, value);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setStencilReferenceValue, uint32_t value);
template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setStencilFrontBackReferenceValue(SerialiserType &ser, uint32_t front, uint32_t back)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(front);
  SERIALISE_ELEMENT(back);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setStencilReferenceValues(front, back);
    m_Device->m_MetalState.depthStencil.front.reference = front;
    m_Device->m_MetalState.depthStencil.back.reference = back;
    m_Device->RecordState("setStencilFrontBackReferenceValue", ToStr(front));
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setStencilFrontBackReferenceValue(uint32_t front, uint32_t back)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setStencilReferenceValues(front, back));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setStencilFrontReferenceValue);
    Serialise_setStencilFrontBackReferenceValue(ser, front, back);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setStencilFrontBackReferenceValue, uint32_t front, uint32_t back);
template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_drawIndexedPrimitives(SerialiserType &ser, MTL::PrimitiveType primitiveType, NS::UInteger indexCount, MTL::IndexType indexType, WrappedMTLBuffer * indexBuffer, NS::UInteger indexBufferOffset, NS::UInteger instanceCount, NS::Integer baseVertex, NS::UInteger baseInstance)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(primitiveType);
  SERIALISE_ELEMENT(indexCount);
  SERIALISE_ELEMENT(indexType);
  SERIALISE_ELEMENT(indexBuffer);
  SERIALISE_ELEMENT(indexBufferOffset);
  SERIALISE_ELEMENT(instanceCount);
  SERIALISE_ELEMENT(baseVertex);
  SERIALISE_ELEMENT(baseInstance);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    uint64_t stride = indexType == MTL::IndexTypeUInt16 ? 2 : 4;
    if(!indexBuffer || indexBufferOffset > Unwrap(indexBuffer)->length() ||
       indexCount > (Unwrap(indexBuffer)->length() - indexBufferOffset) / stride) return false;
    m_Device->m_ReplayTopology = primitiveType;
    m_Device->m_ReplayIBuffer.resourceId = GetResID(indexBuffer);
    m_Device->m_ReplayIBuffer.byteOffset = 0;
    m_Device->m_ReplayIBuffer.byteStride = (uint32_t)stride;
    m_Device->m_ReplayIBuffer.byteSize = Unwrap(indexBuffer)->length();
    m_Device->RecordState("Index buffer", ToStr(GetResID(indexBuffer)) + " offset " + ToStr(indexBufferOffset));
    m_Device->ApplyShaderTrace(Unwrap(RenderCommandEncoder));
    Unwrap(RenderCommandEncoder)->drawIndexedPrimitives(primitiveType, indexCount, indexType, Unwrap(indexBuffer), indexBufferOffset, instanceCount, baseVertex, baseInstance);
    m_Device->RecordDraw(indexCount, instanceCount, indexBufferOffset / stride, baseVertex, baseInstance, true, (uint32_t)stride);
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::drawIndexedPrimitives(MTL::PrimitiveType primitiveType, NS::UInteger indexCount, MTL::IndexType indexType, WrappedMTLBuffer * indexBuffer, NS::UInteger indexBufferOffset, NS::UInteger instanceCount, NS::Integer baseVertex, NS::UInteger baseInstance)
{
  SERIALISE_TIME_CALL(Unwrap(this)->drawIndexedPrimitives(primitiveType, indexCount, indexType, Unwrap(indexBuffer), indexBufferOffset, instanceCount, baseVertex, baseInstance));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    ser.SetActionChunk();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_drawIndexedPrimitives_instanced_base);
    Serialise_drawIndexedPrimitives(ser, primitiveType, indexCount, indexType, indexBuffer, indexBufferOffset, instanceCount, baseVertex, baseInstance);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
    record->MarkResourceFrameReferenced(GetResID(indexBuffer), eFrameRef_Read);
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, drawIndexedPrimitives, MTL::PrimitiveType primitiveType, NS::UInteger indexCount, MTL::IndexType indexType, WrappedMTLBuffer * indexBuffer, NS::UInteger indexBufferOffset, NS::UInteger instanceCount, NS::Integer baseVertex, NS::UInteger baseInstance);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setVertexBytes(SerialiserType &ser, const void *bytes, NS::UInteger length, NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(index);
  bytebuf data;
  if(ser.IsWriting()) data.assign((const byte *)bytes, length);
  SERIALISE_ELEMENT(data);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder || data.size() > 4096) return false;
    Unwrap(RenderCommandEncoder)->setVertexBytes(data.data(), data.size(), index);
    MetalPipe::BufferBinding binding; binding.slot = (uint32_t)index; binding.inlineData = data;
    m_Device->m_MetalBuffers[0][(uint32_t)index] = binding;
    m_Device->m_ReplayVBuffers.resize(RDCMAX(m_Device->m_ReplayVBuffers.size(), size_t(index + 1)));
    m_Device->m_ReplayVBuffers[index] = BoundVBuffer();
    m_Device->RecordState("setVertexBytes " + ToStr(index), ToStr(data.size()) + " inline bytes");
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setVertexBytes(const void *bytes, NS::UInteger length, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setVertexBytes(bytes, length, index));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setVertexBytes);
    Serialise_setVertexBytes(ser, bytes, length, index);
    GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setVertexBytes, const void *bytes, NS::UInteger length, NS::UInteger index);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setFragmentBytes(SerialiserType &ser, const void *bytes, NS::UInteger length, NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(index);
  bytebuf data;
  if(ser.IsWriting()) data.assign((const byte *)bytes, length);
  SERIALISE_ELEMENT(data);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder || data.size() > 4096) return false;
    Unwrap(RenderCommandEncoder)->setFragmentBytes(data.data(), data.size(), index);
    MetalPipe::BufferBinding binding; binding.slot = (uint32_t)index; binding.inlineData = data;
    m_Device->m_MetalBuffers[1][(uint32_t)index] = binding;
    m_Device->RecordState("setFragmentBytes " + ToStr(index), ToStr(data.size()) + " inline bytes");
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setFragmentBytes(const void *bytes, NS::UInteger length, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setFragmentBytes(bytes, length, index));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setFragmentBytes);
    Serialise_setFragmentBytes(ser, bytes, length, index);
    GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setFragmentBytes, const void *bytes, NS::UInteger length, NS::UInteger index);

static MTL::StoreAction InspectionStoreAction(MTL::StoreAction action)
{
  if(action == MTL::StoreActionDontCare || action == MTL::StoreActionUnknown)
    return MTL::StoreActionStore;
  if(action == MTL::StoreActionMultisampleResolve)
    return MTL::StoreActionStoreAndMultisampleResolve;
  return action;
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setColorStoreAction(SerialiserType &ser, MTL::StoreAction value, NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(value);
  SERIALISE_ELEMENT(index);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    if(index >= MAX_RENDER_PASS_COLOR_ATTACHMENTS) return false;
    Unwrap(RenderCommandEncoder)->setColorStoreAction(InspectionStoreAction(value), index);
    if(index < m_Device->m_MetalRenderPass.colorAttachments.size()) m_Device->m_MetalRenderPass.colorAttachments[index].storeAction = value;
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setColorStoreAction(MTL::StoreAction value, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setColorStoreAction(value, index));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER(); SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setColorStoreAction);
    Serialise_setColorStoreAction(ser, value, index); GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setColorStoreAction, MTL::StoreAction value, NS::UInteger index);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setDepthStoreAction(SerialiserType &ser, MTL::StoreAction value)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(value);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setDepthStoreAction(InspectionStoreAction(value));
    m_Device->m_MetalRenderPass.depthAttachment.storeAction = value;
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setDepthStoreAction(MTL::StoreAction value)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setDepthStoreAction(value));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER(); SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setDepthStoreAction);
    Serialise_setDepthStoreAction(ser, value); GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setDepthStoreAction, MTL::StoreAction value);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setStencilStoreAction(SerialiserType &ser, MTL::StoreAction value)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(value);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setStencilStoreAction(InspectionStoreAction(value));
    m_Device->m_MetalRenderPass.stencilAttachment.storeAction = value;
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setStencilStoreAction(MTL::StoreAction value)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setStencilStoreAction(value));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER(); SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setStencilStoreAction);
    Serialise_setStencilStoreAction(ser, value); GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setStencilStoreAction, MTL::StoreAction value);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setColorStoreActionOptions(SerialiserType &ser, MTL::StoreActionOptions value, NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(value);
  SERIALISE_ELEMENT(index);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    if(index >= MAX_RENDER_PASS_COLOR_ATTACHMENTS) return false;
    Unwrap(RenderCommandEncoder)->setColorStoreActionOptions(value, index);
    if(index < m_Device->m_MetalRenderPass.colorAttachments.size()) m_Device->m_MetalRenderPass.colorAttachments[index].storeActionOptions = value;
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setColorStoreActionOptions(MTL::StoreActionOptions value, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setColorStoreActionOptions(value, index));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER(); SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setColorStoreActionOptions);
    Serialise_setColorStoreActionOptions(ser, value, index); GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setColorStoreActionOptions, MTL::StoreActionOptions value, NS::UInteger index);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setDepthStoreActionOptions(SerialiserType &ser, MTL::StoreActionOptions value)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(value);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setDepthStoreActionOptions(value);
    m_Device->m_MetalRenderPass.depthAttachment.storeActionOptions = value;
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setDepthStoreActionOptions(MTL::StoreActionOptions value)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setDepthStoreActionOptions(value));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER(); SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setDepthStoreActionOptions);
    Serialise_setDepthStoreActionOptions(ser, value); GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setDepthStoreActionOptions, MTL::StoreActionOptions value);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setStencilStoreActionOptions(SerialiserType &ser, MTL::StoreActionOptions value)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(value);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!RenderCommandEncoder) return false;
    Unwrap(RenderCommandEncoder)->setStencilStoreActionOptions(value);
    m_Device->m_MetalRenderPass.stencilAttachment.storeActionOptions = value;
  }
  return true;
}
void WrappedMTLRenderCommandEncoder::setStencilStoreActionOptions(MTL::StoreActionOptions value)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setStencilStoreActionOptions(value));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER(); SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setStencilStoreActionOptions);
    Serialise_setStencilStoreActionOptions(ser, value); GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setStencilStoreActionOptions, MTL::StoreActionOptions value);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_pushDebugGroup(SerialiserType &ser, NS::String *string)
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
void WrappedMTLRenderCommandEncoder::pushDebugGroup(NS::String *string)
{
  SERIALISE_TIME_CALL(Unwrap(this)->pushDebugGroup(string));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER(); SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_pushDebugGroup);
    Serialise_pushDebugGroup(ser, string); GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, pushDebugGroup, NS::String *string);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_popDebugGroup(SerialiserType &ser)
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
void WrappedMTLRenderCommandEncoder::popDebugGroup()
{
  SERIALISE_TIME_CALL(Unwrap(this)->popDebugGroup());
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER(); SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_popDebugGroup);
    Serialise_popDebugGroup(ser); GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, popDebugGroup);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_insertDebugSignpost(SerialiserType &ser, NS::String *string)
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
void WrappedMTLRenderCommandEncoder::insertDebugSignpost(NS::String *string)
{
  SERIALISE_TIME_CALL(Unwrap(this)->insertDebugSignpost(string));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER(); SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_insertDebugSignpost);
    Serialise_insertDebugSignpost(ser, string); GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, insertDebugSignpost, NS::String *string);

// Only the selected replay draw receives the instrumentation. All original encoder state,
// render attachments, indexing, instances and rasterisation remain in the replay path.
void WrappedMTLDevice::ApplyShaderTrace(MTL::RenderCommandEncoder *encoder)
{
  if(!m_ShaderTracePipeline || m_ReplayEvent != m_ShaderTraceEvent) return;
  encoder->setRenderPipelineState(m_ShaderTracePipeline);
  if(m_ShaderTraceStage == ShaderStage::Vertex)
    encoder->setVertexBuffer(m_ShaderTraceBuffer,0,m_ShaderTraceSlot);
  else encoder->setFragmentBuffer(m_ShaderTraceBuffer,0,m_ShaderTraceSlot);
}
