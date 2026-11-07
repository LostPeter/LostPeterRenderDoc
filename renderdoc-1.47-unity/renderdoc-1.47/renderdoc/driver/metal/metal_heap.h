#pragma once

#include "metal_resources.h"

// Heap objects and their children must keep their identity across the Objective-C bridge.
// Resource records retain the heap creation dependency, including placement offsets.
class WrappedMTLHeap : public WrappedMTLObject
{
public:
  WrappedMTLHeap(MTL::Heap *real, ResourceId id, WrappedMTLDevice *device);
  enum { TypeEnum = eResHeap };
};
