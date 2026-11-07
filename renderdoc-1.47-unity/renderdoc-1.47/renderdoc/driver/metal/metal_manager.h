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

#include "core/resource_manager.h"
#include "metal_resources.h"

struct MetalTextureSubresource
{
  uint32_t mip = 0, slice = 0, width = 0, height = 0, depth = 0, plane = 0;
  uint64_t offset = 0, rowPitch = 0, imagePitch = 0;
};
DECLARE_REFLECTION_STRUCT(MetalTextureSubresource);

struct MetalInitialContents
{
  MetalInitialContents() = default;

  MetalInitialContents(MetalResourceType t) : type(t) {}

  MetalInitialContents(MetalResourceType t, const bytebuf &data) : resourceContents(data), type(t)
  {
  }

  template <typename Configuration>
  void Free(ResourceManager<Configuration> *rm)
  {
    resourceContents.clear();
    textureSubresources.clear();
    type = eResUnknown;
  }
  bytebuf resourceContents;
  rdcarray<MetalTextureSubresource> textureSubresources;

  // for plain resources, we store the resource type
  MetalResourceType type = eResUnknown;
};

struct MetalResourceManagerConfiguration
{
  typedef WrappedMTLObject *WrappedResourceType;
  typedef void *RealResourceType;
  typedef MetalResourceRecord RecordType;
  typedef MetalInitialContents InitialContentData;
};

class MetalResourceManager : public ResourceManager<MetalResourceManagerConfiguration>
{
public:
  MetalResourceManager(CaptureState &state, WrappedMTLDevice *device)
      : ResourceManager(state), m_Device(device)
  {
  }
  void MarkResourceFrameReferenced(ResourceId id, FrameRefType refType) override;
  void MarkDirtyResource(ResourceId id) override;
  void SetState(CaptureState state) { m_State = state; }
  CaptureState GetState() { return m_State; }
  ~MetalResourceManager() {}
  void ClearWithoutReleasing()
  {
    // if any objects leaked past, it's no longer safe to delete them as we would
    // be calling Shutdown() after the device that owns them is destroyed. Instead
    // we just have to leak ourselves.
    RDCASSERT(m_InitialContents.empty());
    RDCASSERT(m_ResourceRecords.empty());
    RDCASSERT(m_ResourceMap.empty());
    RDCASSERT(m_WrapperMap.empty());

    m_InitialContents.clear();
    m_ResourceRecords.clear();
    m_ResourceMap.clear();
    m_WrapperMap.clear();
  }

  rdcarray<WrappedMTLObject *> LiveResources()
  {
    rdcarray<WrappedMTLObject *> ret;
    for(const auto &it : m_ResourceMap) ret.push_back(it.second);
    return ret;
  }
  // ResourceManager interface
  ResourceId GetID(WrappedMTLObject *res) override
  {
    if(res == NULL)
      return ResourceId();

    return res->m_ID;
  }
  // ResourceManager interface

  template <typename realtype>
  ResourceId WrapResource(ResourceId id, realtype obj,
                          typename UnwrapHelper<realtype>::Outer *&wrapped)
  {
    RDCASSERT(obj != NULL);
    RDCASSERT(m_Device != NULL);

    // on replay, we provide an ID for replayed versions of capture-time resources. For
    // replay-only/internal resources, we auto-gen a resource id.
    // during capture we should always be auto-gen'ing a resource id for obvious reasons.
    if(id == ResourceId())
      id = ResourceIDGen::GetNewUniqueID();
    else
      RDCASSERT(IsReplayMode(m_State));

    using WrappedType = typename UnwrapHelper<realtype>::Outer;
    wrapped = new WrappedType(obj, id, m_Device);
    wrapped->m_Real = obj;
    wrapped->m_Manager = this;
    wrapped->m_Type = (MetalResourceType)WrappedType::TypeEnum;
    AddResource(id, wrapped);

    // TODO: implement RD MTL replay
    //    if(IsReplayMode(m_State))
    //     AddWrapper(wrapMetalResourceManager(obj));
    return id;
  }

  template <typename wrappedtype>
  void ReleaseWrappedResource(wrappedtype *wrapped)
  {
    ResourceId id = GetResID(wrapped);

    // TODO: implement RD MTL replay

    if(HasResource(id) && GetResource(id) == wrapped)
      ResourceManager::ReleaseResource(id);
    MetalResourceRecord *record = GetRecord(wrapped);
    if(record)
    {
      record->Delete(this);
    }
    delete wrapped;
  }

  using ResourceManager::AddResourceRecord;

  template <typename wrappedtype>
  MetalResourceRecord *AddResourceRecord(wrappedtype *wrapped)
  {
    MetalResourceRecord *ret = wrapped->m_Record = ResourceManager::AddResourceRecord(wrapped->m_ID);

    ret->m_Resource = (WrappedMTLObject *)wrapped;
    ret->m_Type = (MetalResourceType)wrappedtype::TypeEnum;
    return ret;
  }

  // ResourceRecordHandler interface implemented in ResourceManager
  //  void MarkDirtyResource(ResourceId id);
  //  void RemoveResourceRecord(ResourceId id);
  //  void MarkResourceFrameReferenced(ResourceId id, FrameRefType refType);
  //  void DestroyResourceRecord(ResourceRecord *record);
  // ResourceRecordHandler interface

private:
  // ResourceManager interface
  bool ResourceTypeRelease(WrappedMTLObject *res) override;
  bool Prepare_InitialState(WrappedMTLObject *res) override;
  uint64_t GetSize_InitialState(ResourceId id, const MetalInitialContents &initial) override;
  bool Serialise_InitialState(WriteSerialiser &ser, ResourceId id, MetalResourceRecord *record,
                              const MetalInitialContents *initial) override;
  void Create_InitialState(ResourceId id, WrappedMTLObject *live, bool hasData) override;
  void Apply_InitialState(WrappedMTLObject *live, MetalInitialContents &initial) override;
  // ResourceManager interface

  WrappedMTLDevice *m_Device;
};
