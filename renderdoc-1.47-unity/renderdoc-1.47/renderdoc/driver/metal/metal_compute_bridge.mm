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
#include "metal_state.h"
#include "metal_types_bridge.h"

@implementation ObjCBridgeMTLComputePipelineState
METAL_FORWARD_OWNERSHIP()
- (id<MTLComputePipelineState>)real { return id<MTLComputePipelineState>(Unwrap(GetWrapped(self))); }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wobjc-missing-super-calls"
- (void)dealloc { DeallocateObjCBridge(GetWrapped(self)); }
#pragma clang diagnostic pop
- (NSMethodSignature *)methodSignatureForSelector:(SEL)selector { id real = self.real; return [real methodSignatureForSelector:selector]; }
- (void)forwardInvocation:(NSInvocation *)invocation { [invocation invokeWithTarget:self.real]; }
- (id<MTLDevice>)device { return id<MTLDevice>(GetWrapped(self)->GetDevice()); }
- (NSString *)label { return self.real.label; }
- (NSUInteger)maxTotalThreadsPerThreadgroup { return self.real.maxTotalThreadsPerThreadgroup; }
- (NSUInteger)threadExecutionWidth { return self.real.threadExecutionWidth; }
- (NSUInteger)staticThreadgroupMemoryLength { return self.real.staticThreadgroupMemoryLength; }
- (BOOL)supportIndirectCommandBuffers { return self.real.supportIndirectCommandBuffers; }

// Explicitly reject unsupported entry points; never forward wrapped resource arguments.
- (nullable id<MTLFunctionHandle>)functionHandleWithName:(NSString*)name API_AVAILABLE(macos(26.0), ios(26.0))
{ METAL_NOT_HOOKED(); return {}; }
- (nullable id<MTLFunctionHandle>)functionHandleWithBinaryFunction:(id<MTL4BinaryFunction>)function API_AVAILABLE(macos(26.0), ios(26.0))
{ METAL_NOT_HOOKED(); return {}; }
- (nullable id<MTLComputePipelineState>)newComputePipelineStateWithBinaryFunctions:(NSArray<id<MTL4BinaryFunction>>*)additionalBinaryFunctions
                                                                             error:(NSError**)error API_AVAILABLE(macos(26.0), ios(26.0))
{ METAL_NOT_HOOKED(); return {}; }
- (NSUInteger)imageblockMemoryLengthForDimensions:(MTLSize)imageblockDimensions API_AVAILABLE(ios(11.0), macos(11.0), macCatalyst(14.0), tvos(14.5))
{ return [self.real imageblockMemoryLengthForDimensions:imageblockDimensions]; }
- (nullable id<MTLFunctionHandle>)functionHandleWithFunction:(id<MTLFunction>)function API_AVAILABLE(macos(11.0), ios(14.0), tvos(16.0))
{ METAL_NOT_HOOKED(); return {}; }
- (nullable id <MTLComputePipelineState>)newComputePipelineStateWithAdditionalBinaryFunctions:(nonnull NSArray<id<MTLFunction>> *)functions error:(__autoreleasing NSError **)error API_AVAILABLE(macos(11.0), ios(14.0), tvos(16.0))
{ METAL_NOT_HOOKED(); return {}; }
- (nullable id<MTLVisibleFunctionTable>)newVisibleFunctionTableWithDescriptor:(MTLVisibleFunctionTableDescriptor * __nonnull)descriptor API_AVAILABLE(macos(11.0), ios(14.0), tvos(16.0))
{ METAL_NOT_HOOKED(); return {}; }
- (nullable id <MTLIntersectionFunctionTable>)newIntersectionFunctionTableWithDescriptor:(MTLIntersectionFunctionTableDescriptor * _Nonnull)descriptor API_AVAILABLE(macos(11.0), ios(14.0), tvos(16.0))
{ METAL_NOT_HOOKED(); return {}; }
- (NSUInteger)recommendedPersistentThreadgroupsPerGridForThreadsPerThreadgroup:(MTLSize)threadsPerThreadgroup API_AVAILABLE(macos(27.0), ios(27.0))
{ return [self.real recommendedPersistentThreadgroupsPerGridForThreadsPerThreadgroup:threadsPerThreadgroup]; }
- (MTLComputePipelineReflection *)reflection API_AVAILABLE(macos(26.0), ios(26.0)) { return self.real.reflection; }
- (MTLResourceID)gpuResourceID API_AVAILABLE(macos(13.0), ios(16.0)) { return self.real.gpuResourceID; }
- (MTLShaderValidation)shaderValidation API_AVAILABLE(macos(15.0), ios(18.0)) { return self.real.shaderValidation; }
- (MTLSize)requiredThreadsPerThreadgroup API_AVAILABLE(macos(26.0), ios(26.0)) { return self.real.requiredThreadsPerThreadgroup; }
- (MTLForwardProgressUsage)forwardProgressUsage API_AVAILABLE(macos(27.0), ios(27.0)) { return self.real.forwardProgressUsage; }
- (NSUInteger)allocatedSize API_AVAILABLE(macos(15.0), ios(18.0)) { return self.real.allocatedSize; }
@end

@implementation ObjCBridgeMTLComputeCommandEncoder
METAL_FORWARD_OWNERSHIP()
- (id<MTLComputeCommandEncoder>)real { return id<MTLComputeCommandEncoder>(Unwrap(GetWrapped(self))); }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wobjc-missing-super-calls"
- (void)dealloc { DeallocateObjCBridge(GetWrapped(self)); }
#pragma clang diagnostic pop
- (NSMethodSignature *)methodSignatureForSelector:(SEL)selector { id real = self.real; return [real methodSignatureForSelector:selector]; }
- (void)forwardInvocation:(NSInvocation *)invocation
{
  RDCFATAL("Metal Compute command %s is not captured", sel_getName(invocation.selector));
}
- (id<MTLDevice>)device { return id<MTLDevice>(GetWrapped(self)->GetDevice()); }
- (NSString *)label { return self.real.label; }
- (void)setLabel:(NSString *)label { self.real.label = label; }
- (MTLDispatchType)dispatchType { return self.real.dispatchType; }
- (void)endEncoding { GetWrapped(self)->endEncoding(); }
// Debug annotations have no GPU side effects and carry no wrapped resources.
- (void)insertDebugSignpost:(NSString *)string { GetWrapped(self)->insertDebugSignpost((NS::String *)string); }
- (void)pushDebugGroup:(NSString *)string { GetWrapped(self)->pushDebugGroup((NS::String *)string); }
- (void)popDebugGroup { GetWrapped(self)->popDebugGroup(); }
- (void)setComputePipelineState:(id<MTLComputePipelineState>)pipeline { GetWrapped(self)->setComputePipelineState(GetWrapped(pipeline)); }
- (void)setBytes:(const void *)bytes length:(NSUInteger)length atIndex:(NSUInteger)index { GetWrapped(self)->setBytes(bytes, length, index); }
- (void)setBuffer:(id<MTLBuffer>)buffer offset:(NSUInteger)offset atIndex:(NSUInteger)index { GetWrapped(self)->setBuffer(GetWrapped(buffer), offset, index); }
- (void)setBufferOffset:(NSUInteger)offset atIndex:(NSUInteger)index { GetWrapped(self)->setBufferOffset(offset, index); }
- (void)setBuffers:(const id<MTLBuffer> [])buffers offsets:(const NSUInteger [])offsets withRange:(NSRange)range
{ for(NSUInteger i=0;i<range.length;i++) GetWrapped(self)->setBuffer(GetWrapped(buffers[i]), offsets[i], range.location+i); }
- (void)setTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index { GetWrapped(self)->setTexture(GetWrapped(texture), index); }
- (void)setTextures:(const id<MTLTexture> [])textures withRange:(NSRange)range
{ for(NSUInteger i=0;i<range.length;i++) GetWrapped(self)->setTexture(GetWrapped(textures[i]), range.location+i); }
- (void)setSamplerState:(id<MTLSamplerState>)sampler atIndex:(NSUInteger)index { GetWrapped(self)->setSamplerState(GetWrapped(sampler), index); }
- (void)setSamplerStates:(const id<MTLSamplerState> [])samplers withRange:(NSRange)range
{ for(NSUInteger i=0;i<range.length;i++) GetWrapped(self)->setSamplerState(GetWrapped(samplers[i]), range.location+i); }
- (void)setSamplerState:(id<MTLSamplerState>)sampler lodMinClamp:(float)minimum lodMaxClamp:(float)maximum atIndex:(NSUInteger)index
{ GetWrapped(self)->setSamplerStateLOD(GetWrapped(sampler), minimum, maximum, index); }
- (void)setSamplerStates:(const id<MTLSamplerState> [])samplers lodMinClamps:(const float [])minimum lodMaxClamps:(const float [])maximum withRange:(NSRange)range
{ for(NSUInteger i=0;i<range.length;i++) GetWrapped(self)->setSamplerStateLOD(GetWrapped(samplers[i]), minimum[i], maximum[i], range.location+i); }
- (void)setThreadgroupMemoryLength:(NSUInteger)length atIndex:(NSUInteger)index { GetWrapped(self)->setThreadgroupMemoryLength(length, index); }
- (void)dispatchThreadgroups:(MTLSize)groups threadsPerThreadgroup:(MTLSize)threads
{ GetWrapped(self)->dispatchThreadgroups(*(MTL::Size *)&groups, *(MTL::Size *)&threads); }
- (void)dispatchThreads:(MTLSize)grid threadsPerThreadgroup:(MTLSize)threads
{ GetWrapped(self)->dispatchThreads(*(MTL::Size *)&grid, *(MTL::Size *)&threads); }
- (void)memoryBarrierWithScope:(MTLBarrierScope)scope { GetWrapped(self)->memoryBarrierWithScope((MTL::BarrierScope)scope); }

// Explicitly reject unsupported entry points; never forward wrapped resource arguments.
- (void) setBuffer:(id<MTLBuffer>)buffer
            offset:(NSUInteger)offset
   attributeStride:(NSUInteger)stride
           atIndex:(NSUInteger)index
API_AVAILABLE(macos(14.0), ios(17.0))
{ METAL_NOT_HOOKED(); }
- (void) setBuffers:(const id<MTLBuffer> __nullable [__nonnull])buffers
            offsets:(const NSUInteger [__nonnull])offsets
   attributeStrides:(const NSUInteger [__nonnull])strides
          withRange:(NSRange)range
API_AVAILABLE(macos(14.0), ios(17.0))
{ METAL_NOT_HOOKED(); }
- (void) setBufferOffset:(NSUInteger)offset
         attributeStride:(NSUInteger)stride
                 atIndex:(NSUInteger)index
API_AVAILABLE(macos(14.0), ios(17.0))
{ METAL_NOT_HOOKED(); }
- (void)setBytes:(void const *)bytes
          length:(NSUInteger)length
 attributeStride:(NSUInteger)stride
         atIndex:(NSUInteger)index
API_AVAILABLE(macos(14.0), ios(17.0))
{ METAL_NOT_HOOKED(); }
- (void)setVisibleFunctionTable:(nullable id <MTLVisibleFunctionTable>)visibleFunctionTable atBufferIndex:(NSUInteger)bufferIndex API_AVAILABLE(macos(11.0), ios(14.0), tvos(16.0))
{ METAL_NOT_HOOKED(); }
- (void)setVisibleFunctionTables:(const id <MTLVisibleFunctionTable> __nullable [__nonnull])visibleFunctionTables withBufferRange:(NSRange)range API_AVAILABLE(macos(11.0), ios(14.0), tvos(16.0))
{ METAL_NOT_HOOKED(); }
- (void)setIntersectionFunctionTable:(nullable id <MTLIntersectionFunctionTable>)intersectionFunctionTable atBufferIndex:(NSUInteger)bufferIndex API_AVAILABLE(macos(11.0), ios(14.0), tvos(16.0))
{ METAL_NOT_HOOKED(); }
- (void)setIntersectionFunctionTables:(const id <MTLIntersectionFunctionTable> __nullable [__nonnull])intersectionFunctionTables withBufferRange:(NSRange)range API_AVAILABLE(macos(11.0), ios(14.0), tvos(16.0))
{ METAL_NOT_HOOKED(); }
- (void)setAccelerationStructure:(nullable id <MTLAccelerationStructure>)accelerationStructure atBufferIndex:(NSUInteger)bufferIndex API_AVAILABLE(macos(11.0), ios(14.0), tvos(16.0))
{ METAL_NOT_HOOKED(); }
- (void)setImageblockWidth:(NSUInteger)width height:(NSUInteger)height API_AVAILABLE(ios(11.0), macos(11.0), macCatalyst(14.0), tvos(14.5))
{ METAL_NOT_HOOKED(); }
- (void)setStageInRegion:(MTLRegion)region API_AVAILABLE(macos(10.12), ios(10.0))
{ METAL_NOT_HOOKED(); }
- (void)setStageInRegionWithIndirectBuffer:(id <MTLBuffer>)indirectBuffer indirectBufferOffset:(NSUInteger)indirectBufferOffset API_AVAILABLE(macos(10.14), ios(12.0))
{ METAL_NOT_HOOKED(); }
- (void)dispatchThreadgroupsWithIndirectBuffer:(id <MTLBuffer>)indirectBuffer indirectBufferOffset:(NSUInteger)indirectBufferOffset threadsPerThreadgroup:(MTLSize)threadsPerThreadgroup API_AVAILABLE(macos(10.11), ios(9.0))
{ GetWrapped(self)->dispatchThreadgroupsIndirect(GetWrapped(indirectBuffer), indirectBufferOffset, MTL::Size(threadsPerThreadgroup.width, threadsPerThreadgroup.height, threadsPerThreadgroup.depth)); }
- (void)updateFence:(id <MTLFence>)fence API_AVAILABLE(macos(10.13), ios(10.0))
{ METAL_NOT_HOOKED(); }
- (void)waitForFence:(id <MTLFence>)fence API_AVAILABLE(macos(10.13), ios(10.0))
{ METAL_NOT_HOOKED(); }
- (void)useResource:(id <MTLResource>)resource usage:(MTLResourceUsage)usage API_AVAILABLE(macos(10.13), ios(11.0))
{ METAL_NOT_HOOKED(); }
- (void)useResources:(const id <MTLResource> __nonnull[__nonnull])resources count:(NSUInteger)count usage:(MTLResourceUsage)usage API_AVAILABLE(macos(10.13), ios(11.0))
{ METAL_NOT_HOOKED(); }
- (void)useHeap:(id <MTLHeap>)heap API_AVAILABLE(macos(10.13), ios(11.0))
{ METAL_NOT_HOOKED(); }
- (void)useHeaps:(const id <MTLHeap> __nonnull[__nonnull])heaps count:(NSUInteger)count API_AVAILABLE(macos(10.13), ios(11.0))
{ METAL_NOT_HOOKED(); }
- (void)executeCommandsInBuffer:(id<MTLIndirectCommandBuffer>)indirectCommandBuffer withRange:(NSRange)executionRange API_AVAILABLE(macos(11.0), macCatalyst(14.0), ios(13.0))
{ METAL_NOT_HOOKED(); }
- (void)executeCommandsInBuffer:(id<MTLIndirectCommandBuffer>)indirectCommandbuffer indirectBuffer:(id<MTLBuffer>)indirectRangeBuffer indirectBufferOffset:(NSUInteger)indirectBufferOffset API_AVAILABLE(macos(11.0), macCatalyst(14.0), ios(13.0))
{ METAL_NOT_HOOKED(); }
- (void)memoryBarrierWithResources:(const id<MTLResource> __nonnull [__nonnull])resources count:(NSUInteger)count API_AVAILABLE(macos(10.14), ios(12.0))
{ METAL_NOT_HOOKED(); }
-(void)sampleCountersInBuffer:(id<MTLCounterSampleBuffer>)sampleBuffer
                atSampleIndex:(NSUInteger)sampleIndex
                  withBarrier:(BOOL)barrier API_AVAILABLE(macos(10.15), ios(14.0))
{ METAL_NOT_HOOKED(); }
- (void)barrierAfterQueueStages:(MTLStages)afterQueueStages beforeStages:(MTLStages)beforeStages API_AVAILABLE(macos(26.0), ios(26.0))
{ METAL_NOT_HOOKED(); }
@end
