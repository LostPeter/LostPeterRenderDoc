#import <Cocoa/Cocoa.h>
#include <QuartzCore/CAMetalLayer.h>
#include <string>

static bool safeMetalTraceName(NSString *name)
{
  return [name length] > 0 && ![name isEqualToString:@"."] && ![name isEqualToString:@".."] &&
         [name rangeOfString:@"/"].location == NSNotFound &&
         [name rangeOfString:@"\\"].location == NSNotFound;
}

// Apple deduplicates trace resources using relative links to regular sibling files.
// Allow only those links; reject paths that could escape the extraction directory.
static bool validateMetalTraceWrapper(NSFileWrapper *wrapper, unsigned depth, unsigned &count)
{
  if(!wrapper || depth > 64 || ++count > 100000 || [wrapper isSymbolicLink])
    return false;
  if([wrapper isDirectory])
  {
    NSDictionary<NSString *, NSFileWrapper *> *files = [wrapper fileWrappers];
    for(NSString *name in files)
    {
      NSFileWrapper *child = files[name];
      if(!safeMetalTraceName(name) ||
         ([child preferredFilename] && !safeMetalTraceName([child preferredFilename])))
        return false;
      if([child isSymbolicLink])
      {
        NSString *target = [[child symbolicLinkDestinationURL] relativePath];
        if(!safeMetalTraceName(target) || ![files[target] isRegularFile])
          return false;
      }
      else if(!validateMetalTraceWrapper(child, depth + 1, count))
        return false;
    }
  }
  else if(![wrapper isRegularFile])
    return false;
  return true;
}

bool extractNativeMetalTrace(const void *bytes, size_t length, std::string &path,
                            std::string &errorMessage)
{
  @autoreleasepool
  {
    NSData *data = [NSData dataWithBytes:bytes length:length];
    NSFileWrapper *wrapper = [[NSFileWrapper alloc] initWithSerializedRepresentation:data];
    unsigned count = 0;
    if(!validateMetalTraceWrapper(wrapper, 0, count))
    {
      [wrapper release];
      errorMessage = "Invalid native Metal GPU trace package";
      return false;
    }
    NSString *directory = [NSTemporaryDirectory() stringByAppendingPathComponent:
        [@"renderdoc-metal-open-" stringByAppendingString:[[NSUUID UUID] UUIDString]]];
    NSError *error = nil;
    bool success = [[NSFileManager defaultManager] createDirectoryAtPath:directory
        withIntermediateDirectories:YES attributes:nil error:&error];
    NSString *trace = [directory stringByAppendingPathComponent:@"capture.gputrace"];
    if(success)
      success = [wrapper writeToURL:[NSURL fileURLWithPath:trace]
          options:NSFileWrapperWritingAtomic originalContentsURL:nil error:&error];
    if(success)
      path = [trace UTF8String];
    else
      errorMessage = [[error localizedDescription] UTF8String];
    [wrapper release];
    return success;
  }
}

// taken from Arseny's comment explaining how to make Qt widgets metal compatible:
// https://github.com/KhronosGroup/MoltenVK/issues/78#issuecomment-369838674
extern "C" void *makeNSViewMetalCompatible(void *handle)
{
  NSView *view = (NSView *)handle;
  assert([view isKindOfClass:[NSView class]]);

  if(![view.layer isKindOfClass:[CAMetalLayer class]])
  {
    [view setLayer:[CAMetalLayer layer]];
    [view setWantsLayer:YES];
  }

  return view.layer;
}
