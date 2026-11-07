#include "metal_function_constants.h"
#import <Metal/Metal.h>
#import <objc/runtime.h>

// Metal exposes setters but no value getters. Record every mutation and copy so that a
// library specialisation is replayed with exactly the constants supplied by the caller.
@interface RenderDocFunctionConstants : NSObject
{
@public
  rdcarray<MetalFunctionConstant> entries;
}
@end
@implementation RenderDocFunctionConstants
@end

static char constantKey;
static IMP realIndex, realName, realRange, realReset, realCopy;

static size_t ConstantSize(MTLDataType type)
{
  switch(type)
  {
    case MTLDataTypeBool: case MTLDataTypeChar: case MTLDataTypeUChar: return 1;
    case MTLDataTypeHalf: case MTLDataTypeShort: case MTLDataTypeUShort: return 2;
    case MTLDataTypeFloat: case MTLDataTypeInt: case MTLDataTypeUInt: return 4;
    case MTLDataTypeLong: case MTLDataTypeULong: return 8;
    default: break;
  }
  return 0;
}

static RenderDocFunctionConstants *State(id object)
{
  RenderDocFunctionConstants *state = objc_getAssociatedObject(object, &constantKey);
  if(!state)
  {
    state = [RenderDocFunctionConstants new];
    objc_setAssociatedObject(object, &constantKey, state, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    [state release];
  }
  return state;
}

static void RecordConstant(id object, const void *value, MTLDataType type, NSUInteger index, NSString *name)
{
  MetalFunctionConstant constant;
  constant.type = type; constant.index = index; constant.byName = name != nil;
  if(name) constant.name = name.UTF8String;
  size_t size = ConstantSize(type);
  // The setter hook also observes unrelated native Metal clients (e.g. the GL
  // driver). Only reject unsupported data if it is used by a wrapped library.
  if(size) constant.data.assign((const byte *)value, size);
  RenderDocFunctionConstants *state = State(object);
  for(size_t i = 0; i < state->entries.size(); i++)
  {
    MetalFunctionConstant &old = state->entries[i];
    if(old.byName == constant.byName && (constant.byName ? old.name == constant.name : old.index == constant.index))
    { state->entries.erase(i); break; }
  }
  state->entries.push_back(constant);
}
static void SetIndex(id object, SEL sel, const void *value, MTLDataType type, NSUInteger index)
{
  @synchronized([MTLFunctionConstantValues class])
  {
    ((void (*)(id, SEL, const void *, MTLDataType, NSUInteger))realIndex)(object, sel, value, type, index);
    RecordConstant(object, value, type, index, nil);
  }
}
static void SetName(id object, SEL sel, const void *value, MTLDataType type, NSString *name)
{
  @synchronized([MTLFunctionConstantValues class])
  {
    ((void (*)(id, SEL, const void *, MTLDataType, NSString *))realName)(object, sel, value, type, name);
    RecordConstant(object, value, type, 0, name);
  }
}
static void SetRange(id object, SEL sel, const void *values, MTLDataType type, NSRange range)
{
  @synchronized([MTLFunctionConstantValues class])
  {
    ((void (*)(id, SEL, const void *, MTLDataType, NSRange))realRange)(object, sel, values, type, range);
    for(NSUInteger i = 0; i < range.length; i++)
      RecordConstant(object, (const byte *)values + i * ConstantSize(type), type, range.location + i, nil);
  }
}
static void Reset(id object, SEL sel)
{
  @synchronized([MTLFunctionConstantValues class])
  {
    ((void (*)(id, SEL))realReset)(object, sel);
    State(object)->entries.clear();
  }
}
static id Copy(id object, SEL sel, NSZone *zone)
{
  @synchronized([MTLFunctionConstantValues class])
  {
    id result = ((id (*)(id, SEL, NSZone *))realCopy)(object, sel, zone);
    State(result)->entries = State(object)->entries;
    return result;
  }
}
static IMP Hook(Class cls, SEL sel, IMP replacement)
{
  Method method = class_getInstanceMethod(cls, sel);
  if(!method) RDCFATAL("Missing Metal function constant selector %s", sel_getName(sel));
  IMP original = method_getImplementation(method);
  // Do not replace an inherited NSObject method for all Objective-C objects.
  if(!class_addMethod(cls, sel, replacement, method_getTypeEncoding(method)))
    method_setImplementation(class_getInstanceMethod(cls, sel), replacement);
  return original;
}
void MetalHookFunctionConstants()
{
  @synchronized([MTLFunctionConstantValues class])
  {
    if(realIndex) return;
    MTLFunctionConstantValues *probe = [MTLFunctionConstantValues new];
    Class cls = object_getClass(probe);
    realIndex = Hook(cls, @selector(setConstantValue:type:atIndex:), (IMP)SetIndex);
    realName = Hook(cls, @selector(setConstantValue:type:withName:), (IMP)SetName);
    realRange = Hook(cls, @selector(setConstantValues:type:withRange:), (IMP)SetRange);
    realReset = Hook(cls, @selector(reset), (IMP)Reset);
    realCopy = Hook(cls, @selector(copyWithZone:), (IMP)Copy);
    [probe release];
  }
}
rdcarray<MetalFunctionConstant> MetalGetFunctionConstants(MTL::FunctionConstantValues *values)
{
  @synchronized([MTLFunctionConstantValues class])
  {
    RenderDocFunctionConstants *state = objc_getAssociatedObject((id)values, &constantKey);
    return state ? state->entries : rdcarray<MetalFunctionConstant>();
  }
}
MTL::FunctionConstantValues *MetalMakeFunctionConstants(const rdcarray<MetalFunctionConstant> &constants)
{
  MTL::FunctionConstantValues *values = MTL::FunctionConstantValues::alloc()->init();
  for(const MetalFunctionConstant &constant : constants)
  {
    if(!ConstantSize((MTLDataType)constant.type) || constant.data.size() != ConstantSize((MTLDataType)constant.type))
    { values->release(); return NULL; }
    if(constant.byName)
      values->setConstantValue(constant.data.data(), (MTL::DataType)constant.type,
          NS::String::string(constant.name.c_str(), NS::UTF8StringEncoding));
    else
      values->setConstantValue(constant.data.data(), (MTL::DataType)constant.type, constant.index);
  }
  return values;
}
