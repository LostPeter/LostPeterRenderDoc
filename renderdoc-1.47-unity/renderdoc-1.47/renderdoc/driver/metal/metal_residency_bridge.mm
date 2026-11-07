#include "metal_types_bridge.h"
#include "metal_resources.h"

// Residency sets take native allocation objects. Passing a bridge object into the
// driver's private residency implementation corrupts its allocation bookkeeping.
static id<MTLAllocation> UnwrapAllocation(id<MTLAllocation> object)
{
  if(!object) return nil;
#define TRY_UNWRAP(TYPE) \
  if(object_getClass(object) == objc_lookUpClass("ObjCBridgeMTL" #TYPE)) \
    return (id<MTLAllocation>)((WrappedMTLObject *)object)->m_Real;
  METALCPP_WRAPPED_PROTOCOLS(TRY_UNWRAP)
#undef TRY_UNWRAP
  return object;
}

@interface RenderDocMetalResidencySet : NSObject<MTLResidencySet>
{
@public
  id<MTLResidencySet> real;
  id<MTLDevice> wrappedDevice;
}
@end
@implementation RenderDocMetalResidencySet
- (void)dealloc { [real release]; [wrappedDevice release]; [super dealloc]; }
- (id<MTLDevice>)device { return wrappedDevice; }
- (NSString *)label { return real.label; }
- (uint64_t)allocatedSize { return real.allocatedSize; }
- (NSUInteger)allocationCount { return real.allocationCount; }
- (void)requestResidency { [real requestResidency]; }
- (void)endResidency { [real endResidency]; }
- (void)commit { [real commit]; }
- (void)removeAllAllocations { [real removeAllAllocations]; }
- (void)addAllocation:(id<MTLAllocation>)allocation { [real addAllocation:UnwrapAllocation(allocation)]; }
- (void)removeAllocation:(id<MTLAllocation>)allocation { [real removeAllocation:UnwrapAllocation(allocation)]; }
- (BOOL)containsAllocation:(id<MTLAllocation>)allocation { return [real containsAllocation:UnwrapAllocation(allocation)]; }
- (void)addAllocations:(const id<MTLAllocation> [])allocations count:(NSUInteger)count
{
  rdcarray<id<MTLAllocation>> native; native.resize(count);
  for(NSUInteger i = 0; i < count; i++) native[i] = UnwrapAllocation(allocations[i]);
  [real addAllocations:native.data() count:count];
}
- (void)removeAllocations:(const id<MTLAllocation> [])allocations count:(NSUInteger)count
{
  rdcarray<id<MTLAllocation>> native; native.resize(count);
  for(NSUInteger i = 0; i < count; i++) native[i] = UnwrapAllocation(allocations[i]);
  [real removeAllocations:native.data() count:count];
}
- (NSArray<id<MTLAllocation>> *)allAllocations
{
  NSMutableArray *result = [NSMutableArray array];
  for(id<MTLAllocation> allocation in real.allAllocations)
  {
    void *wrapped = MetalGetWrappedObject((void *)allocation);
    [result addObject:wrapped ? (id)wrapped : allocation];
  }
  return result;
}
@end
id<MTLResidencySet> MetalWrapResidencySet(id<MTLResidencySet> real, id<MTLDevice> device)
{
  if(!real) return nil;
  RenderDocMetalResidencySet *set = [RenderDocMetalResidencySet new];
  set->real = real; // consume the +1 returned by newResidencySetWithDescriptor
  set->wrappedDevice = [device retain];
  return set;
}
id<MTLResidencySet> MetalUnwrapResidencySet(id<MTLResidencySet> set)
{
  return [set isKindOfClass:[RenderDocMetalResidencySet class]] ? ((RenderDocMetalResidencySet *)set)->real : set;
}

#if ENABLED(ENABLE_UNIT_TESTS)
#include "metal_device.h"
#include "catch/catch.hpp"
#include <atomic>
TEST_CASE("Metal residency sets unwrap allocations and preserve application identity", "[metal][gpu][.integration]")
{
  NSAutoreleasePool *pool = [NSAutoreleasePool new];
  MTL::Device *native = MTL::CreateSystemDefaultDevice(); REQUIRE(native != NULL);
  auto wrapped = new WrappedMTLDevice(native, ResourceIDGen::GetNewUniqueID(), false);
  id<MTLDevice> device = (id<MTLDevice>)wrapped;
  MTLResidencySetDescriptor *desc = [MTLResidencySetDescriptor new];
  desc.initialCapacity = 4;
  NSError *error = nil;
  id<MTLResidencySet> set = [device newResidencySetWithDescriptor:desc error:&error];
  REQUIRE(set != nil); REQUIRE(set.device == device);
  id<MTLBuffer> buffer = [device newBufferWithLength:4096 options:MTLResourceStorageModeShared];
  MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:8 height:8 mipmapped:NO];
  td.storageMode = MTLStorageModePrivate;
  id<MTLTexture> texture = [device newTextureWithDescriptor:td];
  REQUIRE(buffer != nil); REQUIRE(texture != nil);
  id<MTLAllocation> allocations[] = {(id<MTLAllocation>)buffer, (id<MTLAllocation>)texture};
  [set addAllocations:allocations count:2];
  REQUIRE(set.allocationCount == 2); REQUIRE([set containsAllocation:(id<MTLAllocation>)buffer]);
  REQUIRE([set.allAllocations containsObject:buffer]); REQUIRE([set.allAllocations containsObject:texture]);
  [set requestResidency]; [set commit];
  id<MTLCommandQueue> queue = [device newCommandQueue];
  [queue addResidencySet:set];
  id<MTLCommandBuffer> commands = [queue commandBuffer];
  std::atomic<uint32_t> callbackFlags{0}; auto *observed = &callbackFlags;
  [commands addScheduledHandler:^(id<MTLCommandBuffer> cb) { if(MetalInGPUCallback()) observed->fetch_or(1); }];
  [commands addCompletedHandler:^(id<MTLCommandBuffer> cb) { if(MetalInGPUCallback()) observed->fetch_or(2); }];
  [commands useResidencySet:set]; [commands commit]; [commands waitUntilCompleted];
  REQUIRE(callbackFlags.load() == 3);
  REQUIRE(uint32_t(commands.status) == uint32_t(MTLCommandBufferStatusCompleted));
  [queue removeResidencySet:set];
  [set removeAllocations:allocations count:2]; [set commit]; REQUIRE(set.allocationCount == 0);
  [set endResidency]; [set release]; [desc release]; [queue release];
  [texture release]; [buffer release]; [pool release];
}
#endif
