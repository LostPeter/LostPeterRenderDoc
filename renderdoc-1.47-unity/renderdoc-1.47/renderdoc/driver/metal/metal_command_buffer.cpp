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
#include "metal_command_buffer.h"
#include "metal_blit_command_encoder.h"
#include "metal_device.h"
#include "metal_render_command_encoder.h"
#include "metal_resources.h"
#include "metal_texture.h"

WrappedMTLCommandBuffer::WrappedMTLCommandBuffer(MTL::CommandBuffer *realMTLCommandBuffer,
                                                 ResourceId objId, WrappedMTLDevice *wrappedMTLDevice)
    : WrappedMTLObject(realMTLCommandBuffer, objId, wrappedMTLDevice, wrappedMTLDevice->GetStateRef())
{
  if(realMTLCommandBuffer && objId != ResourceId())
    AllocateObjCBridge(this);
}

template <typename SerialiserType>
bool WrappedMTLCommandBuffer::Serialise_blitCommandEncoder(SerialiserType &ser,
                                                           WrappedMTLBlitCommandEncoder *encoder)
{
  SERIALISE_ELEMENT_LOCAL(CommandBuffer, this);
  SERIALISE_ELEMENT_LOCAL(BlitCommandEncoder, GetResID(encoder))
      .TypedAs("MTLBlitCommandEncoder"_lit);

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading())
  {
    if(!CommandBuffer) return false;
    CommandBuffer->m_ReplayHasEncoder = true;
    MTL::BlitCommandEncoder *real = Unwrap(CommandBuffer)->blitCommandEncoder();
    if(!real) return false;
    real->retain();
    WrappedMTLBlitCommandEncoder *wrapped = NULL;
    GetResourceManager()->WrapResource(BlitCommandEncoder, real, wrapped);
    wrapped->SetCommandBuffer(CommandBuffer);
    m_Device->TrackReplayTransient(wrapped);
    m_Device->m_ReplayOpenEncoders.insert(wrapped);
    m_Device->m_ReplayPipelineObject = NULL; m_Device->m_ReplayComputePipeline = NULL;
    m_Device->m_MetalState = MetalPipe::State();
    if(IsLoading(m_State)) m_Device->m_ReplayPass++;

  }
  return true;
}

WrappedMTLBlitCommandEncoder *WrappedMTLCommandBuffer::blitCommandEncoder()
{
  MTL::BlitCommandEncoder *realMTLBlitCommandEncoder;
  SERIALISE_TIME_CALL(realMTLBlitCommandEncoder = Unwrap(this)->blitCommandEncoder());
  WrappedMTLBlitCommandEncoder *wrappedMTLBlitCommandEncoder;
  ResourceId id = GetResourceManager()->WrapResource(ResourceId(), realMTLBlitCommandEncoder,
                                                     wrappedMTLBlitCommandEncoder);
  wrappedMTLBlitCommandEncoder->SetCommandBuffer(this);
  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLCommandBuffer_blitCommandEncoder);
      Serialise_blitCommandEncoder(ser, wrappedMTLBlitCommandEncoder);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(this);
    bufferRecord->AddChunk(chunk);

    MetalResourceRecord *encoderRecord =
        GetResourceManager()->AddResourceRecord(wrappedMTLBlitCommandEncoder);
  }
  else
  {
    // TODO: implement RD MTL replay
    //     GetResourceManager()->AddLiveResource(id, *wrappedMTLLibrary);
  }
  return wrappedMTLBlitCommandEncoder;
}

template <typename SerialiserType>
bool WrappedMTLCommandBuffer::Serialise_renderCommandEncoderWithDescriptor(
    SerialiserType &ser, WrappedMTLRenderCommandEncoder *encoder,
    RDMTL::RenderPassDescriptor &descriptor)
{
  SERIALISE_ELEMENT_LOCAL(CommandBuffer, this);
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, GetResID(encoder))
      .TypedAs("MTLRenderCommandEncoder"_lit);
  SERIALISE_ELEMENT(descriptor).Important();

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading())
  {
    if(!CommandBuffer) return false;
    CommandBuffer->m_ReplayHasEncoder = true;
    MTL::RenderPassDescriptor *desc(descriptor);
    // Inspection ends passes at arbitrary events. Preserve their attachments in replay only;
    // captured load/store policy remains unchanged in the pipeline state.
    auto finishUnknown = [](MTL::RenderPassAttachmentDescriptor *attachment) {
      if(!attachment->texture()) return;
      MTL::StoreAction store = attachment->storeAction();
      if(store != MTL::StoreActionUnknown && store != MTL::StoreActionDontCare &&
         store != MTL::StoreActionMultisampleResolve) return;
      bool resolve = store == MTL::StoreActionMultisampleResolve ||
                     (store == MTL::StoreActionUnknown && attachment->resolveTexture());
      if(attachment->texture()->storageMode() == MTL::StorageModeMemoryless)
        attachment->setStoreAction(resolve ? MTL::StoreActionMultisampleResolve : MTL::StoreActionDontCare);
      else
        attachment->setStoreAction(resolve ? MTL::StoreActionStoreAndMultisampleResolve : MTL::StoreActionStore);
    };
    for(uint32_t i = 0; i < MAX_RENDER_PASS_COLOR_ATTACHMENTS; i++) finishUnknown(desc->colorAttachments()->object(i));
    finishUnknown(desc->depthAttachment()); finishUnknown(desc->stencilAttachment());
    MTL::RenderCommandEncoder *real = Unwrap(CommandBuffer)->renderCommandEncoder(desc);
    desc->release();
    if(!real) return false;
    real->retain();
    WrappedMTLRenderCommandEncoder *wrapped = NULL;
    GetResourceManager()->WrapResource(RenderCommandEncoder, real, wrapped);
    wrapped->SetCommandBuffer(CommandBuffer);
    m_Device->TrackReplayTransient(wrapped);
    m_Device->ReplayRenderPass(wrapped, descriptor);

  }
  return true;
}

WrappedMTLRenderCommandEncoder *WrappedMTLCommandBuffer::renderCommandEncoderWithDescriptor(
    RDMTL::RenderPassDescriptor &descriptor)
{
  MTL::RenderCommandEncoder *realMTLRenderCommandEncoder;
  MTL::RenderPassDescriptor *mtlDescriptor(descriptor);
  SERIALISE_TIME_CALL(realMTLRenderCommandEncoder =
                          Unwrap(this)->renderCommandEncoder(mtlDescriptor));
  mtlDescriptor->release();
  WrappedMTLRenderCommandEncoder *wrappedMTLRenderCommandEncoder;
  ResourceId id = GetResourceManager()->WrapResource(ResourceId(), realMTLRenderCommandEncoder,
                                                     wrappedMTLRenderCommandEncoder);
  wrappedMTLRenderCommandEncoder->SetCommandBuffer(this);
  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLCommandBuffer_renderCommandEncoderWithDescriptor);
      Serialise_renderCommandEncoderWithDescriptor(ser, wrappedMTLRenderCommandEncoder, descriptor);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(this);
    bufferRecord->AddChunk(chunk);

    MetalResourceRecord *encoderRecord =
        GetResourceManager()->AddResourceRecord(wrappedMTLRenderCommandEncoder);

    auto dirty = [&](WrappedMTLTexture *texture) { if(texture) GetResourceManager()->MarkDirtyResource(GetResID(texture)); };
    dirty(descriptor.depthAttachment.texture); dirty(descriptor.depthAttachment.resolveTexture);
    dirty(descriptor.stencilAttachment.texture); dirty(descriptor.stencilAttachment.resolveTexture);
    bufferRecord->MarkResourceFrameReferenced(GetResID(descriptor.depthAttachment.resolveTexture), eFrameRef_PartialWrite);
    bufferRecord->MarkResourceFrameReferenced(GetResID(descriptor.stencilAttachment.resolveTexture), eFrameRef_PartialWrite);
    bufferRecord->MarkResourceFrameReferenced(GetResID(descriptor.depthAttachment.texture), eFrameRef_ReadBeforeWrite);
    bufferRecord->MarkResourceFrameReferenced(GetResID(descriptor.stencilAttachment.texture), eFrameRef_ReadBeforeWrite);
    for(int i = 0; i < descriptor.colorAttachments.count(); ++i)
    {
      dirty(descriptor.colorAttachments[i].texture); dirty(descriptor.colorAttachments[i].resolveTexture);
      bufferRecord->MarkResourceFrameReferenced(GetResID(descriptor.colorAttachments[i].resolveTexture), eFrameRef_PartialWrite);
      WrappedMTLTexture *texture = descriptor.colorAttachments[i].texture;
      if(texture != NULL)
      {
        bufferRecord->MarkResourceFrameReferenced(GetResID(texture), eFrameRef_ReadBeforeWrite);
      }
    }
  }
  else
  {
    // TODO: implement RD MTL replay
    //     GetResourceManager()->AddLiveResource(id, *wrappedMTLLibrary);
  }
  return wrappedMTLRenderCommandEncoder;
}

template <typename SerialiserType>
bool WrappedMTLCommandBuffer::Serialise_presentDrawable(SerialiserType &ser,
                                                        WrappedMTLTexture *presentedImage)
{
  SERIALISE_ELEMENT_LOCAL(CommandBuffer, this);
  SERIALISE_ELEMENT(presentedImage).Important();

  SERIALISE_CHECK_READ_ERRORS();

  // TODO: implement RD MTL replay
  if(IsReplayingAndReading())
  {
    if(IsLoading(m_State))
    {
      AddEvent();

      ActionDescription action;
      ResourceId presentedImageId = GetResID(presentedImage);
      action.customName = StringFormat::Fmt("presentDrawable(%s)", ToStr(presentedImageId).c_str());
      action.flags |= ActionFlags::Present;
      action.copyDestination = presentedImageId;
      m_Device->SetLastPresentedIamge(presentedImageId);
      AddAction(action);
    }
  }
  return true;
}

void WrappedMTLCommandBuffer::presentDrawable(MTL::Drawable *drawable)
{
  // Consume tracking before the native call: the driver may invoke drawable.present
  // immediately or later. The drawable hook must not count this submission twice.
  MetalDrawableInfo info = {};
  if(IsCaptureMode(m_State)) info = m_Device->UnregisterDrawableInfo(drawable);
  SERIALISE_TIME_CALL(Unwrap(this)->presentDrawable(drawable));
  if(IsCaptureMode(m_State))
  {
    WrappedMTLTexture *presentedImage = info.texture;
    if(presentedImage)
    {
      Chunk *chunk = NULL;
      {
        CACHE_THREAD_SERIALISER();
        SCOPED_SERIALISE_CHUNK(MetalChunk::MTLCommandBuffer_presentDrawable);
        Serialise_presentDrawable(ser, presentedImage);
        chunk = scope.Get();
      }
      MetalResourceRecord *bufferRecord = GetRecord(this);
      bufferRecord->AddChunk(chunk);
      bufferRecord->cmdInfo->presented = true;
      bufferRecord->cmdInfo->outputLayer = info.mtlLayer;
      bufferRecord->cmdInfo->backBuffer = presentedImage;
    }
    else
    {
      RDCERR("Ignoring presentDrawable on untracked MTLDrawable");
    }
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

template <typename SerialiserType>
bool WrappedMTLCommandBuffer::Serialise_commit(SerialiserType &ser)
{
  SERIALISE_ELEMENT_LOCAL(CommandBuffer, this);

  SERIALISE_CHECK_READ_ERRORS();

  // TODO: implement RD MTL replay
  if(IsReplayingAndReading())
  {
    if(!CommandBuffer) return false;
    MTL::CommandBuffer *real = Unwrap(CommandBuffer);
    real->commit();
    real->waitUntilCompleted();
    if(real->status() == MTL::CommandBufferStatusError) return false;
  }
  return true;
}

void WrappedMTLCommandBuffer::commit()
{
  MTL::CommandBuffer *mtlCommandBuffer = Unwrap(this);
  bool isCapture = IsCaptureMode(m_State);
  // During capture keep the real resource alive
  // It will be released when it is no longer required to be tracked
  if(isCapture)
    mtlCommandBuffer->retain();
  SERIALISE_TIME_CALL(mtlCommandBuffer->commit());
  if(isCapture)
  {
    MetalResourceRecord *bufferRecord = GetRecord(this);
    m_Device->CaptureCmdBufCommit(bufferRecord);
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

template <typename SerialiserType>
bool WrappedMTLCommandBuffer::Serialise_enqueue(SerialiserType &ser)
{
  SERIALISE_ELEMENT_LOCAL(CommandBuffer, this);

  SERIALISE_CHECK_READ_ERRORS();

  // TODO: implement RD MTL replay
  if(IsReplayingAndReading())
  {
    if(!CommandBuffer) return false;
    Unwrap(CommandBuffer)->enqueue();
  }
  return true;
}

void WrappedMTLCommandBuffer::enqueue()
{
  SERIALISE_TIME_CALL(Unwrap(this)->enqueue());
  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLCommandBuffer_enqueue);
      Serialise_enqueue(ser);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(this);
    bufferRecord->AddChunk(chunk);
    m_Device->CaptureCmdBufEnqueue(bufferRecord);
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

template <typename SerialiserType>
bool WrappedMTLCommandBuffer::Serialise_waitUntilCompleted(SerialiserType &ser)
{
  SERIALISE_ELEMENT_LOCAL(CommandBuffer, this);

  SERIALISE_CHECK_READ_ERRORS();

  // TODO: implement RD MTL replay
  if(IsReplayingAndReading())
  {
    if(!CommandBuffer) return false;
    Unwrap(CommandBuffer)->waitUntilCompleted();
  }
  return true;
}

void WrappedMTLCommandBuffer::waitUntilCompleted()
{
  SERIALISE_TIME_CALL(Unwrap(this)->waitUntilCompleted());
  if(IsCaptureMode(m_State))
  {
    if(IsActiveCapturing(m_State))
    {
      Chunk *chunk = NULL;
      {
        CACHE_THREAD_SERIALISER();
        SCOPED_SERIALISE_CHUNK(MetalChunk::MTLCommandBuffer_waitUntilCompleted);
        Serialise_waitUntilCompleted(ser);
        chunk = scope.Get();
      }
      MetalResourceRecord *bufferRecord = GetRecord(this);
      bufferRecord->AddChunk(chunk);
    }
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

INSTANTIATE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLCommandBuffer,
                                            WrappedMTLBlitCommandEncoder *encoder,
                                            blitCommandEncoder);
INSTANTIATE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLCommandBuffer,
                                            WrappedMTLRenderCommandEncoder *encoder,
                                            renderCommandEncoderWithDescriptor,
                                            RDMTL::RenderPassDescriptor &descriptor);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLCommandBuffer, void, presentDrawable,
                                WrappedMTLTexture *presentedImage);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLCommandBuffer, void, commit);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLCommandBuffer, void, enqueue);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLCommandBuffer, void, waitUntilCompleted);

template <typename SerialiserType>
bool WrappedMTLCommandBuffer::Serialise_computeCommandEncoderWithDescriptor(SerialiserType &ser,
    WrappedMTLComputeCommandEncoder *encoder, RDMTL::ComputePassDescriptor &descriptor)
{
  SERIALISE_ELEMENT_LOCAL(CommandBuffer, this);
  SERIALISE_ELEMENT_LOCAL(ComputeCommandEncoder, GetResID(encoder)).TypedAs("MTLComputeCommandEncoder"_lit);
  SERIALISE_ELEMENT(descriptor);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    if(!CommandBuffer) return false;
    CommandBuffer->m_ReplayHasEncoder = true;
    MTL::ComputePassDescriptor *desc(descriptor);
    auto real = Unwrap(CommandBuffer)->computeCommandEncoder(desc); desc->release();
    if(!real) return false;
    real->retain(); WrappedMTLComputeCommandEncoder *wrapped = NULL;
    GetResourceManager()->WrapResource(ComputeCommandEncoder, real, wrapped);
    wrapped->SetCommandBuffer(CommandBuffer); m_Device->TrackReplayTransient(wrapped);
    m_Device->ReplayComputePass(wrapped, descriptor);
  }
  return true;
}
WrappedMTLComputeCommandEncoder *WrappedMTLCommandBuffer::computeCommandEncoderWithDescriptor(RDMTL::ComputePassDescriptor &descriptor)
{
  MTL::ComputePassDescriptor *desc(descriptor); MTL::ComputeCommandEncoder *real = NULL;
  SERIALISE_TIME_CALL(real = Unwrap(this)->computeCommandEncoder(desc)); desc->release();
  if(!real) return NULL;
  WrappedMTLComputeCommandEncoder *wrapped = NULL;
  GetResourceManager()->WrapResource(ResourceId(), real, wrapped); wrapped->SetCommandBuffer(this);
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER(); SCOPED_SERIALISE_CHUNK(MetalChunk::MTLCommandBuffer_computeCommandEncoderWithDescriptor);
    Serialise_computeCommandEncoderWithDescriptor(ser, wrapped, descriptor);
    GetRecord(this)->AddChunk(scope.Get()); GetResourceManager()->AddResourceRecord(wrapped);
  }
  return wrapped;
}
INSTANTIATE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLCommandBuffer, WrappedMTLComputeCommandEncoder *, computeCommandEncoderWithDescriptor, RDMTL::ComputePassDescriptor &descriptor);

template <typename SerialiserType>
bool WrappedMTLCommandBuffer::Serialise_pushDebugGroup(SerialiserType &ser, NS::String *string)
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
void WrappedMTLCommandBuffer::pushDebugGroup(NS::String *string)
{
  SERIALISE_TIME_CALL(Unwrap(this)->pushDebugGroup(string));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER(); SCOPED_SERIALISE_CHUNK(MetalChunk::MTLCommandBuffer_pushDebugGroup);
    Serialise_pushDebugGroup(ser, string); GetRecord(this)->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLCommandBuffer, void, pushDebugGroup, NS::String *string);

template <typename SerialiserType>
bool WrappedMTLCommandBuffer::Serialise_popDebugGroup(SerialiserType &ser)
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
void WrappedMTLCommandBuffer::popDebugGroup()
{
  SERIALISE_TIME_CALL(Unwrap(this)->popDebugGroup());
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER(); SCOPED_SERIALISE_CHUNK(MetalChunk::MTLCommandBuffer_popDebugGroup);
    Serialise_popDebugGroup(ser); GetRecord(this)->AddChunk(scope.Get());
  }
}
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLCommandBuffer, void, popDebugGroup);
