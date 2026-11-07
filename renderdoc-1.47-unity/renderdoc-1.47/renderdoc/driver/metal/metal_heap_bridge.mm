#include "metal_heap.h"
#include "metal_device.h"
#include "metal_types_bridge.h"

@implementation ObjCBridgeMTLHeap
METAL_FORWARD_OWNERSHIP()
- (id<MTLHeap>)real { return (id<MTLHeap>)Unwrap(GetWrapped(self)); }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wobjc-missing-super-calls"
- (void)dealloc { DeallocateObjCBridge(GetWrapped(self)); }
#pragma clang diagnostic pop
- (NSMethodSignature *)methodSignatureForSelector:(SEL)selector
{ return [(id)self.real methodSignatureForSelector:selector]; }
- (void)forwardInvocation:(NSInvocation *)invocation
{
  RDCFATAL("Metal Heap selector %s is not implemented", sel_getName(invocation.selector));
}
- (NSString *)label { return self.real.label; }
- (void)setLabel:(NSString *)label { self.real.label = label; }
- (id<MTLDevice>)device { return (id<MTLDevice>)GetWrapped(self)->GetDevice(); }
- (MTLStorageMode)storageMode { return self.real.storageMode; }
- (MTLCPUCacheMode)cpuCacheMode { return self.real.cpuCacheMode; }
- (MTLHazardTrackingMode)hazardTrackingMode { return self.real.hazardTrackingMode; }
- (MTLResourceOptions)resourceOptions { return self.real.resourceOptions; }
- (MTLHeapType)type { return self.real.type; }
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= __MAC_27_0
- (NSUInteger)allocatedSize { return self.real.allocatedSize; }
#endif
- (id<MTLAccelerationStructure>)newAccelerationStructureWithSize:(NSUInteger)size
{ METAL_NOT_HOOKED(); return nil; }
- (id<MTLAccelerationStructure>)newAccelerationStructureWithDescriptor:(MTLAccelerationStructureDescriptor *)descriptor
{ METAL_NOT_HOOKED(); return nil; }
- (id<MTLAccelerationStructure>)newAccelerationStructureWithSize:(NSUInteger)size offset:(NSUInteger)offset
{ METAL_NOT_HOOKED(); return nil; }
- (id<MTLAccelerationStructure>)newAccelerationStructureWithDescriptor:(MTLAccelerationStructureDescriptor *)descriptor offset:(NSUInteger)offset
{ METAL_NOT_HOOKED(); return nil; }
- (NSUInteger)size { return self.real.size; }
- (NSUInteger)usedSize { return self.real.usedSize; }
- (NSUInteger)currentAllocatedSize { return self.real.currentAllocatedSize; }
- (NSUInteger)maxAvailableSizeWithAlignment:(NSUInteger)alignment
{ return [self.real maxAvailableSizeWithAlignment:alignment]; }
- (id<MTLBuffer>)newBufferWithLength:(NSUInteger)length options:(MTLResourceOptions)options
{
  WrappedMTLHeap *heap = GetWrapped(self);
  return (id<MTLBuffer>)heap->m_Device->NewHeapBuffer(heap, length, options, false, 0);
}
- (id<MTLBuffer>)newBufferWithLength:(NSUInteger)length options:(MTLResourceOptions)options offset:(NSUInteger)offset
{
  WrappedMTLHeap *heap = GetWrapped(self);
  return (id<MTLBuffer>)heap->m_Device->NewHeapBuffer(heap, length, options, true, offset);
}
- (id<MTLTexture>)newTextureWithDescriptor:(MTLTextureDescriptor *)descriptor
{
  WrappedMTLHeap *heap = GetWrapped(self);
  RDMTL::TextureDescriptor desc((MTL::TextureDescriptor *)descriptor);
  return (id<MTLTexture>)heap->m_Device->NewHeapTexture(heap, desc, false, 0);
}
- (id<MTLTexture>)newTextureWithDescriptor:(MTLTextureDescriptor *)descriptor offset:(NSUInteger)offset
{
  WrappedMTLHeap *heap = GetWrapped(self);
  RDMTL::TextureDescriptor desc((MTL::TextureDescriptor *)descriptor);
  return (id<MTLTexture>)heap->m_Device->NewHeapTexture(heap, desc, true, offset);
}
- (MTLPurgeableState)setPurgeableState:(MTLPurgeableState)state
{
  METAL_NOT_HOOKED();
  return MTLPurgeableStateKeepCurrent;
}
@end
