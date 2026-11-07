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

#include "metal_state.h"
#include "metal_device.h"

RDMTL::SamplerDescriptor::SamplerDescriptor(MTL::SamplerDescriptor *d)
{
  minFilter = (uint32_t)d->minFilter();
  magFilter = (uint32_t)d->magFilter();
  mipFilter = (uint32_t)d->mipFilter();
  maxAnisotropy = (uint32_t)d->maxAnisotropy();
  sAddressMode = (uint32_t)d->sAddressMode();
  tAddressMode = (uint32_t)d->tAddressMode();
  rAddressMode = (uint32_t)d->rAddressMode();
  compareFunction = (uint32_t)d->compareFunction();
  borderColor = (uint32_t)d->borderColor();
  normalizedCoordinates = d->normalizedCoordinates();
  lodAverage = d->lodAverage();
  supportArgumentBuffers = d->supportArgumentBuffers();
  lodMinClamp = d->lodMinClamp();
  lodMaxClamp = d->lodMaxClamp();
  if(d->label()) label = d->label()->utf8String();
  SEL sel = sel_registerName("lodBias");
  if(class_respondsToSelector(object_getClass((id)d), sel))
    lodBias = ((float (*)(id, SEL))objc_msgSend)((id)d, sel);
}
MTL::SamplerDescriptor *RDMTL::SamplerDescriptor::Make() const
{
  MTL::SamplerDescriptor *d = MTL::SamplerDescriptor::alloc()->init();
  d->setMinFilter((MTL::SamplerMinMagFilter)minFilter);
  d->setMagFilter((MTL::SamplerMinMagFilter)magFilter);
  d->setMipFilter((MTL::SamplerMipFilter)mipFilter);
  d->setMaxAnisotropy((NS::UInteger)maxAnisotropy);
  d->setSAddressMode((MTL::SamplerAddressMode)sAddressMode);
  d->setTAddressMode((MTL::SamplerAddressMode)tAddressMode);
  d->setRAddressMode((MTL::SamplerAddressMode)rAddressMode);
  d->setCompareFunction((MTL::CompareFunction)compareFunction);
  d->setBorderColor((MTL::SamplerBorderColor)borderColor);
  d->setNormalizedCoordinates((bool)normalizedCoordinates);
  d->setLodAverage((bool)lodAverage);
  d->setSupportArgumentBuffers((bool)supportArgumentBuffers);
  d->setLodMinClamp((float)lodMinClamp);
  d->setLodMaxClamp((float)lodMaxClamp);
  d->setLabel(NS::String::string(label.c_str(), NS::UTF8StringEncoding));
  SEL sel = sel_registerName("setLodBias:");
  if(class_respondsToSelector(object_getClass((id)d), sel))
    ((void (*)(id, SEL, float))objc_msgSend)((id)d, sel, lodBias);
  return d;
}
RDMTL::DepthStencilDescriptor::DepthStencilDescriptor(MTL::DepthStencilDescriptor *d)
{
  depthCompareFunction = (uint32_t)d->depthCompareFunction();
  depthWriteEnabled = d->depthWriteEnabled();
  if(d->label()) label = d->label()->utf8String();
  for(int i = 0; i < 2; i++)
  {
    MTL::StencilDescriptor *s = i == 0 ? d->frontFaceStencil() : d->backFaceStencil();
    if(!s) continue;
    StencilDescriptor &out = i == 0 ? front : back;
    out.compareFunction = (uint32_t)s->stencilCompareFunction();
    out.stencilFailure = (uint32_t)s->stencilFailureOperation();
    out.depthFailure = (uint32_t)s->depthFailureOperation();
    out.depthStencilPass = (uint32_t)s->depthStencilPassOperation();
    out.readMask = s->readMask();
    out.writeMask = s->writeMask();
  }
}
MTL::DepthStencilDescriptor *RDMTL::DepthStencilDescriptor::Make() const
{
  MTL::DepthStencilDescriptor *d = MTL::DepthStencilDescriptor::alloc()->init();
  d->setDepthCompareFunction((MTL::CompareFunction)depthCompareFunction);
  d->setDepthWriteEnabled(depthWriteEnabled);
  d->setLabel(NS::String::string(label.c_str(), NS::UTF8StringEncoding));
  for(int i = 0; i < 2; i++)
  {
    const StencilDescriptor &in = i == 0 ? front : back;
    MTL::StencilDescriptor *s = MTL::StencilDescriptor::alloc()->init();
    s->setStencilCompareFunction((MTL::CompareFunction)in.compareFunction);
    s->setStencilFailureOperation((MTL::StencilOperation)in.stencilFailure);
    s->setDepthFailureOperation((MTL::StencilOperation)in.depthFailure);
    s->setDepthStencilPassOperation((MTL::StencilOperation)in.depthStencilPass);
    s->setReadMask(in.readMask);
    s->setWriteMask(in.writeMask);
    if(i == 0) d->setFrontFaceStencil(s); else d->setBackFaceStencil(s);
    s->release();
  }
  return d;
}
template <typename SerialiserType> void DoSerialise(SerialiserType &ser, RDMTL::StencilDescriptor &el)
{
  SERIALISE_MEMBER(compareFunction);
  SERIALISE_MEMBER(stencilFailure);
  SERIALISE_MEMBER(depthFailure);
  SERIALISE_MEMBER(depthStencilPass);
  SERIALISE_MEMBER(readMask);
  SERIALISE_MEMBER(writeMask);
}
INSTANTIATE_SERIALISE_TYPE(RDMTL::StencilDescriptor);
template <typename SerialiserType> void DoSerialise(SerialiserType &ser, RDMTL::SamplerDescriptor &el)
{
  SERIALISE_MEMBER(minFilter);
  SERIALISE_MEMBER(magFilter);
  SERIALISE_MEMBER(mipFilter);
  SERIALISE_MEMBER(maxAnisotropy);
  SERIALISE_MEMBER(sAddressMode);
  SERIALISE_MEMBER(tAddressMode);
  SERIALISE_MEMBER(rAddressMode);
  SERIALISE_MEMBER(compareFunction);
  SERIALISE_MEMBER(borderColor);
  SERIALISE_MEMBER(normalizedCoordinates);
  SERIALISE_MEMBER(lodAverage);
  SERIALISE_MEMBER(supportArgumentBuffers);
  SERIALISE_MEMBER(lodMinClamp);
  SERIALISE_MEMBER(lodMaxClamp);
  SERIALISE_MEMBER(lodBias);
  SERIALISE_MEMBER(label);
}
INSTANTIATE_SERIALISE_TYPE(RDMTL::SamplerDescriptor);

WrappedMTLSamplerState::WrappedMTLSamplerState(MTL::SamplerState *real, ResourceId id,
                                          WrappedMTLDevice *device)
  : WrappedMTLObject(real, id, device, device->GetStateRef())
{
  if(real) AllocateObjCBridge(this);
}
template <typename SerialiserType>
bool WrappedMTLDevice::Serialise_newSamplerStateWithDescriptor(SerialiserType &ser,
    WrappedMTLSamplerState *state, RDMTL::SamplerDescriptor &descriptor)
{
  SERIALISE_ELEMENT_LOCAL(State, GetResID(state));
  SERIALISE_ELEMENT(descriptor);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    MTL::SamplerDescriptor *desc = descriptor.Make();
    MTL::SamplerState *real = Unwrap(this)->newSamplerState(desc);
    desc->release();
    if(!real) return false;
    WrappedMTLSamplerState *wrapped = NULL;
    GetResourceManager()->WrapResource(State, real, wrapped);
    wrapped->descriptor = descriptor;
    AddResource(State, ResourceType::StateObject, "Sampler State");
    DerivedResource(this, State);
  }
  return true;
}
WrappedMTLSamplerState *WrappedMTLDevice::newSamplerStateWithDescriptor(RDMTL::SamplerDescriptor &descriptor)
{
  MTL::SamplerDescriptor *desc = descriptor.Make();
  MTL::SamplerState *real = Unwrap(this)->newSamplerState(desc);
  desc->release();
  if(!real) return NULL;
  WrappedMTLSamplerState *state = NULL;
  GetResourceManager()->WrapResource(ResourceId(), real, state);
  state->descriptor = descriptor;
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLDevice_newSamplerStateWithDescriptor);
    Serialise_newSamplerStateWithDescriptor(ser, state, descriptor);
    MetalResourceRecord *record = GetResourceManager()->AddResourceRecord(state);
    record->AddChunk(scope.Get());
    record->AddParent(GetRecord(this));
  }
  return state;
}
INSTANTIATE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLDevice, WrappedMTLSamplerState *,
    newSamplerStateWithDescriptor, RDMTL::SamplerDescriptor &descriptor);
template <typename SerialiserType> void DoSerialise(SerialiserType &ser, RDMTL::DepthStencilDescriptor &el)
{
  SERIALISE_MEMBER(depthCompareFunction);
  SERIALISE_MEMBER(depthWriteEnabled);
  SERIALISE_MEMBER(front);
  SERIALISE_MEMBER(back);
  SERIALISE_MEMBER(label);
}
INSTANTIATE_SERIALISE_TYPE(RDMTL::DepthStencilDescriptor);

WrappedMTLDepthStencilState::WrappedMTLDepthStencilState(MTL::DepthStencilState *real, ResourceId id,
                                          WrappedMTLDevice *device)
  : WrappedMTLObject(real, id, device, device->GetStateRef())
{
  if(real) AllocateObjCBridge(this);
}
template <typename SerialiserType>
bool WrappedMTLDevice::Serialise_newDepthStencilStateWithDescriptor(SerialiserType &ser,
    WrappedMTLDepthStencilState *state, RDMTL::DepthStencilDescriptor &descriptor)
{
  SERIALISE_ELEMENT_LOCAL(State, GetResID(state));
  SERIALISE_ELEMENT(descriptor);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    MTL::DepthStencilDescriptor *desc = descriptor.Make();
    MTL::DepthStencilState *real = Unwrap(this)->newDepthStencilState(desc);
    desc->release();
    if(!real) return false;
    WrappedMTLDepthStencilState *wrapped = NULL;
    GetResourceManager()->WrapResource(State, real, wrapped);
    wrapped->descriptor = descriptor;
    AddResource(State, ResourceType::StateObject, "DepthStencil State");
    DerivedResource(this, State);
  }
  return true;
}
WrappedMTLDepthStencilState *WrappedMTLDevice::newDepthStencilStateWithDescriptor(RDMTL::DepthStencilDescriptor &descriptor)
{
  MTL::DepthStencilDescriptor *desc = descriptor.Make();
  MTL::DepthStencilState *real = Unwrap(this)->newDepthStencilState(desc);
  desc->release();
  if(!real) return NULL;
  WrappedMTLDepthStencilState *state = NULL;
  GetResourceManager()->WrapResource(ResourceId(), real, state);
  state->descriptor = descriptor;
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLDevice_newDepthStencilStateWithDescriptor);
    Serialise_newDepthStencilStateWithDescriptor(ser, state, descriptor);
    MetalResourceRecord *record = GetResourceManager()->AddResourceRecord(state);
    record->AddChunk(scope.Get());
    record->AddParent(GetRecord(this));
  }
  return state;
}
INSTANTIATE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLDevice, WrappedMTLDepthStencilState *,
    newDepthStencilStateWithDescriptor, RDMTL::DepthStencilDescriptor &descriptor);
