#include "metal_replay.h"
#include "metal_device.h"
#include "maths/formatpacking.h"

// Read individual samples before a render pass's resolve. Buffer blits cannot read an MSAA
// texture, and using its resolve attachment would show a different resource/event/sample.
bool MetalReplay::ReadMultisampleTexture(MTL::Texture *texture, const Subresource &sub, bytebuf &data)
{
  ScopedMetalAutoreleasePool pool;
  data.clear();
  bool array = texture->textureType() == MTL::TextureType2DMultisampleArray;
  if((!array && texture->textureType() != MTL::TextureType2DMultisample) || sub.mip != 0 ||
     sub.slice >= texture->arrayLength() ||
     (sub.sample != ~0U && sub.sample >= texture->sampleCount())) return false;
  const ResourceFormat format = MakeResourceFormat(texture->pixelFormat());
  const bool combined = format.type == ResourceFormatType::D32S8 || format.type == ResourceFormatType::D24S8;
  const bool stencilOnly = format.type == ResourceFormatType::S8;
  const bool depth = !stencilOnly && (format.compType == CompType::Depth || combined);
  const bool uintType = format.compType == CompType::UInt || stencilOnly;
  const bool sintType = format.compType == CompType::SInt;
  const uint64_t pixels = texture->width() * texture->height();
  if(!pixels || pixels > SIZE_MAX / 16) return false;
  MTL::Device *device = Unwrap(m_pDriver);
  MTL::Texture *staging = NULL;
  MTL::Texture *source = texture;
  bool shaderReadable = texture->usage() == MTL::TextureUsageUnknown ||
                        (texture->usage() & MTL::TextureUsageShaderRead);
  bool viewable = texture->usage() == MTL::TextureUsageUnknown ||
                  (texture->usage() & MTL::TextureUsagePixelFormatView);
  if(!shaderReadable || (combined && !viewable))
  {
    // Do not enlarge placement-heap allocations to add inspection usage flags.
    // Copy into a temporary allocation with the original sample layout instead.
    MTL::TextureDescriptor *desc = MTL::TextureDescriptor::texture2DDescriptor(
        texture->pixelFormat(), texture->width(), texture->height(), false);
    desc->setTextureType(texture->textureType()); desc->setArrayLength(texture->arrayLength());
    desc->setSampleCount(texture->sampleCount()); desc->setStorageMode(MTL::StorageModePrivate);
    desc->setUsage((MTL::TextureUsage)(MTL::TextureUsageShaderRead | MTL::TextureUsageRenderTarget |
                                     MTL::TextureUsagePixelFormatView));
    staging = device->newTexture(desc);
    if(!staging) return false;
    MTL::CommandBuffer *commands = m_pDriver->m_mtlCommandQueue->commandBuffer();
    MTL::BlitCommandEncoder *blit = commands->blitCommandEncoder();
    blit->copyFromTexture(texture, 0, 0, staging, 0, 0, texture->arrayLength(), 1);
    blit->endEncoding(); commands->commit(); commands->waitUntilCompleted();
    if(commands->status() != MTL::CommandBufferStatusCompleted) { staging->release(); return false; }
    source = staging;
  }
  MTL::Texture *stencil = combined ? source->newTextureView(
      format.type == ResourceFormatType::D32S8 ? MTL::PixelFormatX32_Stencil8 : MTL::PixelFormatX24_Stencil8) : NULL;
  if(combined && !stencil) { if(staging) staging->release(); return false; }
  MTL::Buffer *values = device->newBuffer(pixels * 16, MTL::ResourceStorageModeShared);
  MTL::Buffer *stencilValues = combined ? device->newBuffer(pixels * 16, MTL::ResourceStorageModeShared) : NULL;
  auto read = [&](MTL::Texture *input, MTL::Buffer *output, bool readDepth, bool readUInt, bool readSInt) {
    if(!input || !output) return false;
    rdcstr scalar = readUInt ? "uint" : (readSInt ? "int" : "float");
    rdcstr textureType = readDepth ? "depth2d_ms" : "texture2d_ms";
    if(array) textureType += "_array";
    rdcstr textureArg = textureType + "<" + (readDepth ? "float" : scalar + ", access::read") + ">";
    rdcstr key = textureArg;
    MTL::ComputePipelineState *pipeline = NULL;
    auto found = m_TextureReadPipelines.find(key);
    if(found != m_TextureReadPipelines.end()) pipeline = found->second;
    else
    {
      rdcstr coord = array ? "p, args.y, s" : "p, s";
      rdcstr fetch = "t.read(" + coord + ")";
      if(readDepth) fetch = "float4(" + fetch + ", 0.0f, 0.0f, 1.0f)";
      rdcstr code = "#include <metal_stdlib>\nusing namespace metal;\nkernel void readSample(" +
          textureArg + " t [[texture(0)]], device " + scalar + "4 *out [[buffer(0)]], "
          "constant uint2 &args [[buffer(1)]], uint2 p [[thread_position_in_grid]]) {\n"
          "if(p.x >= t.get_width() || p.y >= t.get_height()) return;\n" + scalar +
          "4 v = 0; uint n = t.get_num_samples(); uint s = args.x < n ? args.x : 0;\n";
      if(!readUInt && !readSInt)
        code += "if(args.x == 0xffffffffu) { for(s = 0; s < n; ++s) v += " + fetch + "; v /= float(n); } else ";
      code += "v = " + fetch + "; out[p.y * t.get_width() + p.x] = v; }";
      NS::Error *error = NULL;
      MTL::Library *library = device->newLibrary(NS::String::string(code.c_str(), NS::UTF8StringEncoding), NULL, &error);
      if(!library) { RDCERR("Metal sample reader compilation failed: %s", error ? error->localizedDescription()->utf8String() : "unknown"); return false; }
      MTL::Function *function = library->newFunction(NS::String::string("readSample", NS::UTF8StringEncoding));
      pipeline = device->newComputePipelineState(function, &error);
      function->release(); library->release();
      if(!pipeline) { RDCERR("Metal sample reader pipeline creation failed"); return false; }
      m_TextureReadPipelines[key] = pipeline;
    }
    MTL::CommandBuffer *commands = m_pDriver->m_mtlCommandQueue->commandBuffer();
    MTL::ComputeCommandEncoder *encoder = commands->computeCommandEncoder();
    uint32_t args[] = {sub.sample, sub.slice};
    encoder->setComputePipelineState(pipeline); encoder->setTexture(input, 0);
    encoder->setBuffer(output, 0, 0); encoder->setBytes(args, sizeof(args), 1);
    encoder->dispatchThreads(MTL::Size(texture->width(), texture->height(), 1), MTL::Size(8, 8, 1));
    encoder->endEncoding(); commands->commit(); commands->waitUntilCompleted();
    return commands->status() == MTL::CommandBufferStatusCompleted;
  };
  bool success = read(source, values, depth, uintType, sintType) &&
                 (!combined || read(stencil, stencilValues, false, true, false));
  if(success)
  {
    size_t stride = GetByteSize(1, 1, 1, texture->pixelFormat(), 0);
    data.resize(pixels * stride);
    memset(data.data(), 0, data.size());
    for(size_t i = 0; i < pixels; i++)
    {
      const byte *value = (const byte *)values->contents() + i * 16;
      byte *dst = data.data() + i * stride;
      if(combined)
      {
        uint32_t stencilValue = ((const uint32_t *)stencilValues->contents())[i * 4];
        if(format.type == ResourceFormatType::D32S8) { memcpy(dst, value, 4); dst[4] = (byte)stencilValue; }
        else
        {
          uint32_t packed = uint32_t(*(const float *)value * 16777215.0f + 0.5f) | (stencilValue << 24);
          memcpy(dst, &packed, 4);
        }
      }
      else if(depth)
      {
        if(stride == 4) memcpy(dst, value, 4);
        else if(stride == 2) { uint16_t d = uint16_t(*(const float *)value * 65535.0f + 0.5f); memcpy(dst, &d, 2); }
        else { success = false; break; }
      }
      else if(stencilOnly) dst[0] = value[0];
      else if(uintType && format.type == ResourceFormatType::R10G10B10A2)
      {
        const uint32_t *v = (const uint32_t *)value;
        uint32_t packed = (v[0] & 1023) | ((v[1] & 1023) << 10) | ((v[2] & 1023) << 20) | ((v[3] & 3) << 30);
        memcpy(dst, &packed, 4);
      }
      else if(uintType || sintType)
      {
        for(uint32_t c = 0; c < format.compCount; c++) memcpy(dst + c * format.compByteWidth, value + c * 4, format.compByteWidth);
      }
      else
      {
        const float *v = (const float *)value;
        FloatVector pixel(v[0], v[1], v[2], v[3]);
        // The generic encoder handles packed BGRA formats, but regular 8-bit BGRA
        // encoding uses component order verbatim (the decoder does swizzle it).
        if(format.type == ResourceFormatType::Regular && format.BGRAOrder()) std::swap(pixel.x, pixel.z);
        EncodeFormattedComponents(format, pixel, dst);
      }
    }
  }
  if(values) values->release(); if(stencilValues) stencilValues->release();
  if(stencil) stencil->release(); if(staging) staging->release();
  if(!success) { data.clear(); RDCERR("Metal multisample texture readback failed"); }
  return success;
}
