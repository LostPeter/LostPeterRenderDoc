// Native Metal capture bridge. Metal command replay is provided by Xcode, not an RDC replayer.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <objc/runtime.h>
#include <mach-o/dyld.h>
#include <map>
#include <mutex>
#include <string>
#include "core/core.h"
#include "hooks/hooks.h"
#include "serialise/rdcfile.h"

extern void AppleRegisterRealSymbol(const char *functionName, void *address);

namespace
{
thread_local bool insideNativeMetal = false;
struct NativeGuard
{
  NativeGuard() { insideNativeMetal = true; }
  ~NativeGuard() { insideNativeMetal = false; }
};

// MoltenVK must continue using the Vulkan capture layer and its RDC replay driver.
bool NativeTarget()
{
  if(insideNativeMetal || RenderDoc::Inst().IsReplayApp())
    return false;
  for(uint32_t i = 0; i < _dyld_image_count(); i++)
  {
    const char *image = _dyld_get_image_name(i);
    if(image && (strstr(image, "libMoltenVK") || strstr(image, "MoltenVK.framework")))
      return false;
  }
  return true;
}

class NativeMetalCapture : public IFrameCapturer
{
public:
  id<MTLDevice> device;
  id<MTLCommandBuffer> lastPresented = nil;
  void *window = NULL;
  uint32_t frame = 0;
  bool boundary = false, pending = false, recording = false;
  NSString *traceDirectory = nil;
  NSString *tracePath = nil;
  std::recursive_mutex lock;

  NativeMetalCapture(id<MTLDevice> dev) : device([dev retain]) {}
  RDCDriver GetFrameCaptureDriver() override { return RDCDriver::Metal; }
  void StartFrameCapture(DeviceOwnedWindow) override
  {
    std::lock_guard<std::recursive_mutex> guard(lock);
    if(pending)
      return;
    pending = true;
    @autoreleasepool
    {
      traceDirectory = [[NSTemporaryDirectory() stringByAppendingPathComponent:
          [@"renderdoc-metal-" stringByAppendingString:[[NSUUID UUID] UUIDString]]] copy];
      [[NSFileManager defaultManager] createDirectoryAtPath:traceDirectory
           withIntermediateDirectories:YES attributes:nil error:nil];
      tracePath = [[traceDirectory stringByAppendingPathComponent:
          [NSString stringWithFormat:@"frame%u.gputrace", frame + 1]] copy];
      MTLCaptureDescriptor *desc = [[MTLCaptureDescriptor alloc] init];
      desc.captureObject = device;
      desc.destination = MTLCaptureDestinationGPUTraceDocument;
      desc.outputURL = [NSURL fileURLWithPath:tracePath];
      NSError *error = nil;
      recording = [[MTLCaptureManager sharedCaptureManager] startCaptureWithDescriptor:desc error:&error];
      if(!recording)
        RDCERR("Native Metal capture failed: %s", [[error localizedDescription] UTF8String]);
      else
        RDCLOG("Native Metal capture started: %s", [tracePath UTF8String]);
      [desc release];
    }
  }

  bool EndFrameCapture(DeviceOwnedWindow) override { return Complete(false); }
  bool DiscardFrameCapture(DeviceOwnedWindow) override { return Complete(true); }
  uint32_t SetObjectAnnotation(void *, const char *, RENDERDOC_AnnotationType, uint32_t,
                               const RENDERDOC_AnnotationValue *) override { return 0; }
  uint32_t SetCommandAnnotation(void *, const char *, RENDERDOC_AnnotationType, uint32_t,
                                const RENDERDOC_AnnotationValue *) override { return 0; }

  bool Complete(bool discard)
  {
    std::lock_guard<std::recursive_mutex> guard(lock);
    if(!pending)
      return false;
    bool removeTrace = discard;
    @autoreleasepool
    {
      if(recording)
      {
        [[MTLCaptureManager sharedCaptureManager] stopCapture];
        if(!discard)
        {
          NSError *error = nil;
          NSFileWrapper *wrapper = [[NSFileWrapper alloc] initWithURL:[NSURL fileURLWithPath:tracePath]
                                                options:NSFileWrapperReadingImmediate error:&error];
          NSData *payload = [wrapper serializedRepresentation];
          if(payload)
          {
            RenderDoc::FramePixels pixels;
            RDCFile *rdc = RenderDoc::Inst().CreateRDC(RDCDriver::Metal, frame, pixels);
            if(rdc)
            {
              // RDC containers require a FrameCapture section first. This identifies the
              // native format; it is deliberately not a RenderDoc Metal replay stream.
              SectionProperties header;
              header.type = SectionType::FrameCapture;
              header.version = 1;
              StreamWriter *headerWriter = rdc->WriteSection(header);
              const char marker[] = "RDOC_NATIVE_METAL_TRACE_V1";
              headerWriter->Write(marker, sizeof(marker));
              bool headerOK = headerWriter->Finish() && !headerWriter->IsErrored();
              delete headerWriter;
              SectionProperties section;
              section.name = "metal/native-gputrace-filewrapper";
              section.version = 1;
              section.flags = SectionFlags::LZ4Compressed;
              StreamWriter *writer = rdc->WriteSection(section);
              writer->Write([payload bytes], [payload length]);
              bool success = writer->Finish() && !writer->IsErrored() && headerOK;
              delete writer;
              if(success)
              {
                RDCLOG("Native Metal GPU trace saved (frame %u, %llu bytes); open with Xcode",
                       frame, (unsigned long long)[payload length]);
                RenderDoc::Inst().FinishCaptureWriting(rdc, frame);
                rdc = NULL; // FinishCaptureWriting takes ownership.
                removeTrace = true;
              }
              else
                RDCERR("Failed to write native Metal capture container");
              delete rdc;
            }
          }
          else
            RDCERR("Could not read Metal trace: %s", [[error localizedDescription] UTF8String]);
          [wrapper release];
        }
      }
      if(removeTrace)
        [[NSFileManager defaultManager] removeItemAtPath:traceDirectory error:nil];
      else
        RDCLOG("Native Metal trace retained for recovery: %s", [tracePath UTF8String]);
      [tracePath release];
      [traceDirectory release];
      tracePath = traceDirectory = nil;
      pending = recording = false;
    }
    // Balance the core's active-capture count, including failed native start attempts.
    return true;
  }

  void BeforeCommandBuffer()
  {
    std::lock_guard<std::recursive_mutex> guard(lock);
    if(!boundary || !window)
      return;
    if(lastPresented && [lastPresented status] < MTLCommandBufferStatusCommitted)
      return;
    boundary = false;
    if(recording && lastPresented)
      [lastPresented waitUntilCompleted];
    DeviceOwnedWindow devWnd(this, window);
    if(pending)
      RenderDoc::Inst().EndFrameCapture(devWnd);
    RenderDoc::Inst().Tick();
    if(RenderDoc::Inst().ShouldTriggerCapture(frame))
      RenderDoc::Inst().StartFrameCapture(devWnd);
  }

  void Presented(id<MTLCommandBuffer> buffer, id<MTLDrawable> drawable)
  {
    std::lock_guard<std::recursive_mutex> guard(lock);
    if([drawable respondsToSelector:@selector(layer)])
    {
      void *layer = (void *)[(id<CAMetalDrawable>)drawable layer];
      if(layer != window && layer)
      {
        if(window)
          RenderDoc::Inst().RemoveFrameCapturer(DeviceOwnedWindow(this, window));
        window = layer;
        RenderDoc::Inst().AddFrameCapturer(DeviceOwnedWindow(this, window), this);
        RDCLOG("Native Metal presentation detected: %s (Xcode GPU trace capture)",
               [[device name] UTF8String]);
      }
      [lastPresented release];
      lastPresented = [buffer retain];
      frame++;
      boundary = true;
      RenderDoc::Inst().AddActiveDriver(RDCDriver::Metal, true);
    }
  }
};

std::recursive_mutex hookLock;
std::map<id, NativeMetalCapture *> devices;
std::map<std::pair<Class, SEL>, IMP> originalMethods;

IMP Original(id object, SEL selector)
{
  std::lock_guard<std::recursive_mutex> guard(hookLock);
  for(Class cls = object_getClass(object); cls; cls = class_getSuperclass(cls))
  {
    auto it = originalMethods.find(std::make_pair(cls, selector));
    if(it != originalMethods.end())
      return it->second;
  }
  return NULL;
}

void Install(id object, SEL selector, IMP replacement)
{
  Class cls = object_getClass(object);
  std::lock_guard<std::recursive_mutex> guard(hookLock);
  Method method = class_getInstanceMethod(cls, selector);
  if(!method || method_getImplementation(method) == replacement)
    return;
  originalMethods[std::make_pair(cls, selector)] = method_getImplementation(method);
  class_replaceMethod(cls, selector, replacement, method_getTypeEncoding(method));
}

NativeMetalCapture *State(id<MTLDevice> device)
{
  std::lock_guard<std::recursive_mutex> guard(hookLock);
  auto it = devices.find(device);
  return it == devices.end() ? NULL : it->second;
}

void Present(id object, SEL sel, id<MTLDrawable> drawable)
{
  if(NativeTarget())
  {
    NativeGuard guard;
    NativeMetalCapture *state = State([(id<MTLCommandBuffer>)object device]);
    if(state) state->Presented(object, drawable);
  }
  ((void (*)(id, SEL, id))Original(object, sel))(object, sel, drawable);
}
void PresentTimed(id object, SEL sel, id<MTLDrawable> drawable, double time)
{
  if(NativeTarget())
  {
    NativeGuard guard;
    NativeMetalCapture *state = State([(id<MTLCommandBuffer>)object device]);
    if(state) state->Presented(object, drawable);
  }
  ((void (*)(id, SEL, id, double))Original(object, sel))(object, sel, drawable, time);
}

id CommandBuffer(id object, SEL sel)
{
  if(!NativeTarget())
    return ((id (*)(id, SEL))Original(object, sel))(object, sel);
  NativeGuard guard;
  NativeMetalCapture *state = State([(id<MTLCommandQueue>)object device]);
  if(state) state->BeforeCommandBuffer();
  id buffer = ((id (*)(id, SEL))Original(object, sel))(object, sel);
  if(buffer)
  {
    Install(buffer, @selector(presentDrawable:), (IMP)&Present);
    Install(buffer, @selector(presentDrawable:atTime:), (IMP)&PresentTimed);
    Install(buffer, @selector(presentDrawable:afterMinimumDuration:), (IMP)&PresentTimed);
  }
  return buffer;
}

id CommandQueue(id object, SEL sel)
{
  id queue = ((id (*)(id, SEL))Original(object, sel))(object, sel);
  if(queue && NativeTarget())
  {
    NativeGuard guard;
    Install(queue, @selector(commandBuffer), (IMP)&CommandBuffer);
    Install(queue, @selector(commandBufferWithUnretainedReferences), (IMP)&CommandBuffer);
  }
  return queue;
}

void Instrument(id<MTLDevice> device)
{
  if(!device || !NativeTarget()) return;
  NativeGuard guard;
  if(![[MTLCaptureManager sharedCaptureManager] supportsDestination:MTLCaptureDestinationGPUTraceDocument])
  {
    RDCWARN("Metal GPU trace capture unavailable; launch with MTL_CAPTURE_ENABLED=1");
    return;
  }
  std::lock_guard<std::recursive_mutex> lock(hookLock);
  if(devices.find(device) == devices.end())
  {
    NativeMetalCapture *state = new NativeMetalCapture(device);
    devices[device] = state;
    RenderDoc::Inst().AddDeviceFrameCapturer(state, state);
    Install(device, @selector(newCommandQueue), (IMP)&CommandQueue);
  }
}

// dyld interposition also affects Metal clients in a replay process, where RegisterHooks
// is intentionally skipped. Initialise the passthrough pointers for that case as well.
id<MTLDevice> (*realCreateDevice)() = &MTLCreateSystemDefaultDevice;
NSArray<id<MTLDevice>> *(*realCopyDevices)() = &MTLCopyAllDevices;
id<MTLDevice> NativeCreateDevice()
{
  id<MTLDevice> device = realCreateDevice();
  Instrument(device);
  return device;
}
NSArray<id<MTLDevice>> *NativeCopyDevices()
{
  NSArray<id<MTLDevice>> *available = realCopyDevices();
  for(id<MTLDevice> device in available) Instrument(device);
  return available;
}

class NativeMetalHook : public LibraryHook
{
  void RegisterHooks() override
  {
    LibraryHooks::RegisterLibraryHook(
        "/System/Library/Frameworks/Metal.framework/Versions/Current/Metal", NULL);
    AppleRegisterRealSymbol("MTLCreateSystemDefaultDevice", (void *)&MTLCreateSystemDefaultDevice);
    AppleRegisterRealSymbol("MTLCopyAllDevices", (void *)&MTLCopyAllDevices);
    LibraryHooks::RegisterFunctionHook("Metal", FunctionHook("MTLCreateSystemDefaultDevice",
        (void **)&realCreateDevice, (void *)&NativeCreateDevice));
    LibraryHooks::RegisterFunctionHook("Metal", FunctionHook("MTLCopyAllDevices",
        (void **)&realCopyDevices, (void *)&NativeCopyDevices));
    RDCLOG("Native Metal GPU trace capture hooks registered (Xcode replay)");
  }
} nativeMetalHook;

__attribute__((used)) static const struct { const void *replacement; const void *original; }
interposeNativeMetal[] __attribute__((section("__DATA,__interpose"))) = {
    {(const void *)&NativeCreateDevice, (const void *)&MTLCreateSystemDefaultDevice},
    {(const void *)&NativeCopyDevices, (const void *)&MTLCopyAllDevices},
};
}
