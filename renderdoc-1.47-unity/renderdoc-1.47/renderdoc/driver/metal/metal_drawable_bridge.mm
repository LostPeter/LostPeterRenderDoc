#include "metal_device.h"
#include "metal_texture.h"
#include "metal_types_bridge.h"
#import <QuartzCore/CAMetalLayer.h>
#include <map>

struct DrawablePresentHooks { IMP present = NULL, timed = NULL, duration = NULL; };
static std::map<Class, DrawablePresentHooks> drawableHooks;

static IMP OriginalDrawablePresent(id object, uint32_t kind)
{
  @synchronized([CAMetalLayer class])
  {
    for(Class cls = object_getClass(object); cls; cls = class_getSuperclass(cls))
    {
      auto found = drawableHooks.find(cls);
      if(found == drawableHooks.end()) continue;
      IMP imp = kind == 0 ? found->second.present : (kind == 1 ? found->second.timed : found->second.duration);
      if(imp) return imp;
    }
  }
  RDCFATAL("Missing original Metal drawable presentation method");
  return NULL;
}
static void NotifyDrawablePresent(id<CAMetalDrawable> drawable)
{
  id<MTLDevice> device = drawable.layer.device;
  if(object_getClass(device) == objc_lookUpClass("ObjCBridgeMTLDevice"))
    ((WrappedMTLDevice *)device)->OnDrawablePresent((MTL::Drawable *)drawable);
}
static void Present(id object, SEL sel)
{
  ScopedMetalGPUCallback callback;
  [object retain];
  ((void (*)(id, SEL))OriginalDrawablePresent(object, 0))(object, sel);
  NotifyDrawablePresent(object);
  [object release];
}
static void PresentAtTime(id object, SEL sel, CFTimeInterval time)
{
  ScopedMetalGPUCallback callback;
  [object retain];
  ((void (*)(id, SEL, CFTimeInterval))OriginalDrawablePresent(object, 1))(object, sel, time);
  NotifyDrawablePresent(object);
  [object release];
}
static void PresentAfterDuration(id object, SEL sel, CFTimeInterval duration)
{
  ScopedMetalGPUCallback callback;
  [object retain];
  ((void (*)(id, SEL, CFTimeInterval))OriginalDrawablePresent(object, 2))(object, sel, duration);
  NotifyDrawablePresent(object);
  [object release];
}
static IMP InstallDrawableMethod(Class cls, SEL sel, IMP replacement)
{
  Method method = class_getInstanceMethod(cls, sel);
  if(!method) return NULL;
  IMP original = method_getImplementation(method);
  if(original == replacement) return NULL; // an ancestor is already hooked
  if(!class_addMethod(cls, sel, replacement, method_getTypeEncoding(method)))
    method_setImplementation(class_getInstanceMethod(cls, sel), replacement);
  return original;
}
void MetalHookDrawablePresent(void *drawable)
{
  @synchronized([CAMetalLayer class])
  {
    Class cls = object_getClass((id)drawable);
    if(drawableHooks.find(cls) != drawableHooks.end()) return;
    DrawablePresentHooks hooks;
    hooks.present = InstallDrawableMethod(cls, @selector(present), (IMP)Present);
    hooks.timed = InstallDrawableMethod(cls, @selector(presentAtTime:), (IMP)PresentAtTime);
    hooks.duration = InstallDrawableMethod(cls, @selector(presentAfterMinimumDuration:), (IMP)PresentAfterDuration);
    drawableHooks[cls] = hooks;
  }
}


extern "C" __attribute__((visibility("default"))) uint32_t RENDERDOC_Metal_SetCaptureOutputTexture(void *texture)
{
  if(!texture) return 0;
  void *wrapped = texture;
  if(object_getClass((id)wrapped) != objc_lookUpClass("ObjCBridgeMTLTexture"))
    wrapped = MetalGetWrappedObject(texture);
  if(!wrapped || object_getClass((id)wrapped) != objc_lookUpClass("ObjCBridgeMTLTexture")) return 0;
  auto object = (WrappedMTLTexture *)wrapped;
  return object->m_Device->SetCaptureOutputTexture(object) ? 1 : 0;
}
