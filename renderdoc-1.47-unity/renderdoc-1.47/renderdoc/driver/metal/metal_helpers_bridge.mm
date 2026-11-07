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

#include "metal_types.h"
#import <Foundation/Foundation.h>

@interface ObjCTrackedCAMetalLayer : NSObject
@end

@implementation ObjCTrackedCAMetalLayer

// Silence compiler warning
// error: method possibly missing a [super dealloc] call [-Werror,-Wobjc-missing-super-calls]
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wobjc-missing-super-calls"
- (void)dealloc
{
  ((TrackedCAMetalLayer *)self)->StopTracking();
}
#pragma clang diagnostic pop
@end


@interface RenderDocMetalWrapperOwner : NSObject
{
@public
  void *wrapped;
  void (*cleanup)(void *);
}
@end
@implementation RenderDocMetalWrapperOwner
- (void)dealloc
{
  cleanup(wrapped);
  [super dealloc];
}
@end
static char wrappedObjectKey;
void *MetalGetWrappedObject(void *real)
{
  return [(NSValue *)objc_getAssociatedObject((id)real, &wrappedObjectKey) pointerValue];
}
void MetalAssociateWrapper(void *real, void *wrapper, void (*cleanup)(void *))
{
  RenderDocMetalWrapperOwner *owner = [RenderDocMetalWrapperOwner new];
  objc_setAssociatedObject((id)real, &wrappedObjectKey, [NSValue valueWithPointer:wrapper], OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  owner->wrapped = wrapper;
  owner->cleanup = cleanup;
  objc_setAssociatedObject((id)real, wrapper, owner, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  [owner release];
}

void MetalDisassociateWrapper(void *real, void *wrapper)
{
  if(MetalGetWrappedObject(real) == wrapper)
    objc_setAssociatedObject((id)real, &wrappedObjectKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  objc_setAssociatedObject((id)real, wrapper, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}


static thread_local uint32_t gpuCallbackDepth = 0;
bool MetalInGPUCallback() { return gpuCallbackDepth != 0; }
void MetalEnterGPUCallback() { gpuCallbackDepth++; }
void MetalLeaveGPUCallback() { gpuCallbackDepth--; }
