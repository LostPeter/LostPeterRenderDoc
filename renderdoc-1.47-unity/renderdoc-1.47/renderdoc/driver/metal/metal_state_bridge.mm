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
#include "metal_types_bridge.h"

@implementation ObjCBridgeMTLSamplerState
METAL_FORWARD_OWNERSHIP()
- (id<MTLSamplerState>)real { return (id<MTLSamplerState>)Unwrap(GetWrapped(self)); }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wobjc-missing-super-calls"
- (void)dealloc { DeallocateObjCBridge(GetWrapped(self)); }
#pragma clang diagnostic pop
- (NSMethodSignature *)methodSignatureForSelector:(SEL)selector
{ return [(id)self.real methodSignatureForSelector:selector]; }
- (void)forwardInvocation:(NSInvocation *)invocation
{ [invocation invokeWithTarget:self.real]; }
- (NSString *)label { return self.real.label; }
- (id<MTLDevice>)device { return (id<MTLDevice>)GetWrapped(self)->GetDevice(); }
- (MTLResourceID)gpuResourceID { return self.real.gpuResourceID; }
@end

@implementation ObjCBridgeMTLDepthStencilState
METAL_FORWARD_OWNERSHIP()
- (id<MTLDepthStencilState>)real { return (id<MTLDepthStencilState>)Unwrap(GetWrapped(self)); }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wobjc-missing-super-calls"
- (void)dealloc { DeallocateObjCBridge(GetWrapped(self)); }
#pragma clang diagnostic pop
- (NSMethodSignature *)methodSignatureForSelector:(SEL)selector
{ return [(id)self.real methodSignatureForSelector:selector]; }
- (void)forwardInvocation:(NSInvocation *)invocation
{ [invocation invokeWithTarget:self.real]; }
- (NSString *)label { return self.real.label; }
- (id<MTLDevice>)device { return (id<MTLDevice>)GetWrapped(self)->GetDevice(); }
- (MTLResourceID)gpuResourceID { return self.real.gpuResourceID; }
@end
