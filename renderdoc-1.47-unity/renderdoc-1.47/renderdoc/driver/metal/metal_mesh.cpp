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

#include <dispatch/dispatch.h>
#include "metal_replay.h"
#include "metal_debug.h"
#include "metal_device.h"
#include "metal_buffer.h"
#include "metal_texture.h"
#include "metal_function.h"
#include "metal_library.h"
#include "metal_state.h"
#include "metal_render_pipeline_state.h"
#include "maths/matrix.h"
#include "serialise/rdcfile.h"
#include "os/os_specific.h"

namespace
{
ResourceFormat VertexFormat(MTL::VertexFormat value)
{
  ResourceFormat f; f.type = ResourceFormatType::Regular;
  uint32_t v = uint32_t(value);
  if(v >= 1 && v <= 27)
  {
    uint32_t group = (v-1)/3; f.compCount = 2+(v-1)%3;
    f.compByteWidth = group < 4 ? 1 : 2;
    const CompType types[] = {CompType::UInt,CompType::SInt,CompType::UNorm,CompType::SNorm,
                             CompType::UInt,CompType::SInt,CompType::UNorm,CompType::SNorm,CompType::Float};
    f.compType = types[group];
  }
  else if(v >= 28 && v <= 39)
  { f.compCount = 1+(v-28)%4; f.compByteWidth = 4;
    f.compType = v<32 ? CompType::Float : v<36 ? CompType::SInt : CompType::UInt; }
  else if(v == 40 || v == 41)
  { f.type = ResourceFormatType::R10G10B10A2; f.compCount=4; f.compByteWidth=4;
    f.compType = v == 40 ? CompType::SNorm : CompType::UNorm; }
  else if(v == 42)
  { f.compCount=4; f.compByteWidth=1; f.compType=CompType::UNorm; f.SetBGRAOrder(true); }
  else if(v >= 45 && v <= 53)
  { f.compCount=1; f.compByteWidth=v<49 ? 1:2;
    const CompType types[] = {CompType::UInt,CompType::SInt,CompType::UNorm,CompType::SNorm,
                             CompType::UInt,CompType::SInt,CompType::UNorm,CompType::SNorm,CompType::Float};
    f.compType=types[v-45]; }
  else if(v == 54 || v == 55)
  { f.type=v==54 ? ResourceFormatType::R11G11B10 : ResourceFormatType::R9G9B9E5;
    f.compCount=3; f.compByteWidth=4; f.compType=CompType::Float; }
  return f;
}
const ActionDescription *FindDraw(const rdcarray<ActionDescription> &actions, uint32_t event)
{
  for(const auto &a : actions)
  {
    if(a.eventId == event) return &a;
    if(const auto *found = FindDraw(a.children,event)) return found;
  }
  return NULL;
}
}
MetalDebugProgram *MetalReplay::GetVertexProgram(ResourceId shader)
{
  auto it = m_VertexPrograms.find(shader);
  if(it != m_VertexPrograms.end()) return it->second;
  auto object = Find(shader);
  auto function = object && object->m_Type == eResFunction ? (WrappedMTLFunction *)object : NULL;
  auto parent = function ? Find(function->libraryId) : NULL;
  MetalDebugProgram *program = NULL;
  if(parent && parent->m_Type == eResLibrary)
  {
    auto lib = (WrappedMTLLibrary *)parent;
    program = MetalPrepareVertexCapture(lib->capturedBinary,lib->capturedSource,
                                        Unwrap(function)->name()->utf8String(),shader);
  }
  if(!program) { program = new MetalDebugProgram; program->error = "Vertex AIR is unavailable"; }
  m_VertexPrograms[shader] = program;
  return program;
}
void MetalReplay::SetMeshPipelineState(PipeState &state)
{
  rdcarray<VertexInputAttribute> attributes;
  auto pipeline = m_pDriver->m_ReplayPipelineObject;
  if(!pipeline) { state.SetMetalVertexState(attributes,NULL); return; }
  auto shader = GetVertexProgram(GetResID(pipeline->descriptor.vertexFunction));
  const auto &desc = pipeline->descriptor.vertexDescriptor;
  for(uint32_t i=0; i<desc.attributes.size(); i++)
  {
    const auto &a = desc.attributes[i];
    if(a.format == MTL::VertexFormatInvalid || a.bufferIndex >= desc.layouts.size()) continue;
    const auto &l = desc.layouts[a.bufferIndex];
    VertexInputAttribute attr = {};
    attr.name=StringFormat::Fmt("attribute%u",i); attr.vertexBuffer=(int)a.bufferIndex;
    attr.byteOffset=(uint32_t)a.offset; attr.format=VertexFormat(a.format);
    attr.perInstance=l.stepFunction == MTL::VertexStepFunctionPerInstance;
    attr.instanceRate=attr.perInstance ? (int)RDCMAX(NS::UInteger(1),l.stepRate) : 1;
    attr.used = shader->reflection.inputSignature.empty();
    for(const auto &sig : shader->reflection.inputSignature)
      if(sig.regIndex == i) { attr.name=sig.varName; attr.used=true; }
    attributes.push_back(attr);
  }
  auto debug=GetDebugProgram(GetResID(pipeline->descriptor.vertexFunction));
  if(debug)
  { debug->reflection.inputSignature=shader->reflection.inputSignature;
    debug->reflection.outputSignature=shader->reflection.outputSignature; }
  state.SetMetalVertexState(attributes,debug ? &debug->reflection : &shader->reflection);
}
ResourceId MetalReplay::SyncMeshBuffer(ResourceId id)
{
  if(id == ResourceId() || !EnsureProxy()) return ResourceId();
  bytebuf bytes; GetBufferData(id,0,0,bytes);
  if(bytes.empty()) return ResourceId();
  auto &proxy = m_ProxyMeshBuffers[id];
  if(proxy == ResourceId())
  { auto desc=GetBuffer(id); proxy=m_Proxy->CreateProxyBuffer(desc); }
  if(proxy != ResourceId()) m_Proxy->SetProxyBufferData(proxy,bytes.data(),bytes.size());
  return proxy;
}
MeshDisplay MetalReplay::ProxyMeshDisplay(const MeshDisplay &cfg)
{
  auto copy=cfg;
  copy.position.vertexResourceId=SyncMeshBuffer(cfg.position.vertexResourceId);
  copy.position.indexResourceId=SyncMeshBuffer(cfg.position.indexResourceId);
  copy.second.vertexResourceId=SyncMeshBuffer(cfg.second.vertexResourceId);
  copy.second.indexResourceId=SyncMeshBuffer(cfg.second.indexResourceId);
  return copy;
}
void MetalReplay::RenderMesh(uint32_t eventId, const rdcarray<MeshFormat> &secondaryDraws,
                              const MeshDisplay &cfg)
{
  if(!EnsureProxy()) return;
  rdcarray<MeshFormat> draws=secondaryDraws;
  for(auto &mesh : draws)
  { mesh.vertexResourceId=SyncMeshBuffer(mesh.vertexResourceId); mesh.indexResourceId=SyncMeshBuffer(mesh.indexResourceId); }
  auto copy=ProxyMeshDisplay(cfg);
  m_Proxy->RenderMesh(eventId,draws,copy);
}
void MetalReplay::InitPostVSBuffers(const rdcarray<uint32_t> &events)
{
  for(uint32_t event : events) InitPostVSBuffers(event);
}
void MetalReplay::InitPostVSBuffers(uint32_t eventId)
{
  if(m_PostVS.count(eventId)) return;
  ScopedMetalAutoreleasePool pool;
  auto &result=m_PostVS[eventId];
  auto fail=[&](const rdcstr &message) { result.mesh.status=message; RDCWARN("Metal VSOut EID %u: %s",eventId,message.c_str()); };
  const auto *action=FindDraw(m_Frame.actionList,eventId);
  if(!action || !(action->flags & ActionFlags::Drawcall)) { fail("Select a draw call"); return; }
  if(!action->numIndices || !action->numInstances) { fail("Draw has no vertices or instances"); return; }
  // WithoutDraw also imports CPU uploads up to the original command-buffer submission (v6).
  // Preserve the original draw state afterwards, including writable attachments.
  ReplayLog(eventId,eReplay_WithoutDraw);
  auto capture=[&]() {
    auto pipeline=m_pDriver->m_ReplayPipelineObject;
    if(!pipeline || !pipeline->descriptor.vertexFunction) { fail("No vertex shader bound"); return; }
    auto fn=pipeline->descriptor.vertexFunction;
    auto program=GetVertexProgram(GetResID(fn));
    if(!program->error.empty() || !MetalCompileDebugShader(*program)) { fail(program->error); return; }
    const rdcstr dump=Process::GetEnvVariable("RENDERDOC_METAL_MESH_DUMP");
    if(!dump.empty()) FileIO::WriteAll(dump,program->instrumentedIR);
    const auto state=GetMetalPipelineState();
    if(uint64_t(action->vertexOffset)+action->numIndices>INT32_MAX)
    { fail("Vertex range outside supported bounds"); return; }
    uint32_t first=action->vertexOffset, last=first+action->numIndices-1;
    bytebuf indices; uint32_t stride=0;
    ResourceId indexBuffer;
    const bool indexed=bool(action->flags & ActionFlags::Indexed);
    {
      // Metal binds the index buffer on the draw, not in a preceding state command.
      // WithoutDraw intentionally skips it; decode that command without executing it.
      ReadSerialiser scan(new StreamReader(m_CaptureBytes.data(),m_CaptureBytes.size()),Ownership::Stream);
      scan.SetUserData(m_pDriver->GetResourceManager()); scan.SetVersion(m_CaptureVersion);
      scan.GetReader()->SetOffset(m_FrameOffset);
      for(uint32_t event=1; event<=eventId && !scan.GetReader()->AtEnd(); event++)
      {
        MetalChunk chunk=scan.ReadChunk<MetalChunk>();
        if(event==eventId && (chunk==MetalChunk::MTLRenderCommandEncoder_drawIndexedPrimitives_instanced_base ||
                              chunk==MetalChunk::MTLRenderCommandEncoder_drawPrimitives_instanced))
        {
          ResourceId encoder; MTL::PrimitiveType primitive; NS::UInteger count; MTL::IndexType type;
          scan.Serialise("RenderCommandEncoder"_lit,encoder); scan.Serialise("primitiveType"_lit,primitive);
          if(indexed)
          {
            scan.Serialise("indexCount"_lit,count); scan.Serialise("indexType"_lit,type);
            scan.Serialise("indexBuffer"_lit,indexBuffer);
            stride=type==MTL::IndexTypeUInt16 ? 2:4;
          }
          m_pDriver->m_ReplayTopology=primitive;
        }
        scan.SkipCurrentChunk(); scan.EndChunk();
      }
      if(scan.IsErrored()) { fail("Cannot decode indexed draw for vertex capture"); return; }
    }
    const bool strip=m_pDriver->m_ReplayTopology==MTL::PrimitiveTypeTriangleStrip || m_pDriver->m_ReplayTopology==MTL::PrimitiveTypeLineStrip;
    if(indexed)
    {
      if(stride != 2 && stride != 4) { fail("Unsupported index width"); return; }
      GetBufferData(indexBuffer,uint64_t(action->indexOffset)*stride,uint64_t(action->numIndices)*stride,indices);
      if(indices.size()!=uint64_t(action->numIndices)*stride) { fail("Index data truncated"); return; }
      first=UINT32_MAX; last=0;
      for(uint32_t i=0;i<action->numIndices;i++)
      {
        uint32_t index=0; memcpy(&index,indices.data()+size_t(i)*stride,stride);
        if(strip && index==(stride==2 ? 0xffffU : 0xffffffffU)) continue;
        int64_t vertex=int64_t(index)+action->baseVertex;
        if(vertex<0 || vertex>INT32_MAX) { fail("Vertex index outside supported range"); return; }
        first=RDCMIN(first,(uint32_t)vertex); last=RDCMAX(last,(uint32_t)vertex);
      }
      if(first==UINT32_MAX) { fail("Draw contains only restart indices"); return; }
    }
    uint64_t count=uint64_t(last)-first+1, instanceStride=count*program->vertexStride;
    if(!program->vertexStride || count>UINT32_MAX || action->numInstances>(256ULL*1024*1024-16)/instanceStride)
    { fail("Vertex output exceeds the 256 MiB inspection limit"); return; }
    auto device=Unwrap(m_pDriver); NS::Error *error=NULL;
    auto binary=dispatch_data_create(program->library.data(),program->library.size(),NULL,DISPATCH_DATA_DESTRUCTOR_DEFAULT);
    auto library=device->newLibrary(binary,&error); dispatch_release(binary);
    if(!library) { fail("Vertex capture library: " + rdcstr(error ? error->localizedDescription()->utf8String() : "load failed")); return; }
    auto name=Unwrap(fn)->name();
    MTL::Function *function=NULL;
    if(fn->specialised)
    { auto constants=MetalMakeFunctionConstants(fn->constants); function=library->newFunction(name,constants,&error); constants->release(); }
    else function=library->newFunction(name);
    library->release();
    if(!function) { fail("Vertex capture function: " + rdcstr(error ? error->localizedDescription()->utf8String() : "create failed") + (fn->specialised ? " (specialised)" : " (plain)")); return; }
    auto desc=MTL::RenderPipelineDescriptor::alloc()->init();
    desc->setVertexFunction(function); function->release();
    pipeline->descriptor.vertexDescriptor.CopyTo(desc->vertexDescriptor());
    // The injected buffer must not overlap a vertex-fetch layout slot either.
    for(const auto &a : pipeline->descriptor.vertexDescriptor.attributes)
      if(a.format!=MTL::VertexFormatInvalid && a.bufferIndex==program->traceSlot)
      { desc->release(); fail("Capture output slot overlaps vertex attribute buffer"); return; }
    desc->setRasterizationEnabled(false);
    auto capturePipeline=device->newRenderPipelineState(desc,&error); desc->release();
    if(!capturePipeline) { fail("Vertex capture pipeline: " + rdcstr(error ? error->localizedDescription()->utf8String() : "create failed")); return; }
    const uint64_t byteSize=16+instanceStride*action->numInstances;
    auto buffer=device->newBuffer(byteSize,MTL::ResourceStorageModeShared);
    if(!buffer) { capturePipeline->release(); fail("Cannot allocate vertex output buffer"); return; }
    memset(buffer->contents(),0,byteSize); auto header=(uint32_t *)buffer->contents();
    header[0]=first; header[1]=action->instanceOffset; header[2]=(uint32_t)count; header[3]=action->numInstances;
    auto pass=MTL::RenderPassDescriptor::renderPassDescriptor(); pass->setRenderTargetWidth(1); pass->setRenderTargetHeight(1); pass->setDefaultRasterSampleCount(1);
    auto command=m_pDriver->m_mtlCommandQueue->commandBuffer(); auto encoder=command->renderCommandEncoder(pass);
    encoder->setRenderPipelineState(capturePipeline);
    for(const auto &b : state.vertex.buffers)
    {
      if(!b.inlineData.empty()) encoder->setVertexBytes(b.inlineData.data(),b.inlineData.size(),b.slot);
      else { auto o=Find(b.buffer.resourceId); if(o) encoder->setVertexBuffer(Unwrap((WrappedMTLBuffer *)o),b.buffer.byteOffset,b.slot); }
    }
    for(const auto &b : state.vertex.textures)
    { auto o=Find(b.resource); if(o) encoder->setVertexTexture(Unwrap((WrappedMTLTexture *)o),b.slot); }
    for(const auto &b : state.vertex.samplers)
    { auto o=Find(b.descriptor.object); if(o) encoder->setVertexSamplerState(Unwrap((WrappedMTLSamplerState *)o),b.descriptor.minLOD,b.descriptor.maxLOD,b.slot); }
    encoder->setVertexBuffer(buffer,0,program->traceSlot);
    if(indexed)
    {
      auto ib=(WrappedMTLBuffer *)Find(indexBuffer);
      encoder->drawIndexedPrimitives(m_pDriver->m_ReplayTopology,action->numIndices,stride==2 ? MTL::IndexTypeUInt16 : MTL::IndexTypeUInt32,
                                     Unwrap(ib),uint64_t(action->indexOffset)*stride,action->numInstances,action->baseVertex,action->instanceOffset);
    }
    else encoder->drawPrimitives(m_pDriver->m_ReplayTopology,action->vertexOffset,action->numIndices,action->numInstances,action->instanceOffset);
    encoder->endEncoding(); command->commit(); command->waitUntilCompleted(); capturePipeline->release();
    if(command->status()!=MTL::CommandBufferStatusCompleted)
    { fail("Vertex capture GPU execution: "+rdcstr(command->error() ? command->error()->localizedDescription()->utf8String() : "failed")); buffer->release(); return; }
    result.mesh.vertexResourceId=ResourceIDGen::GetNewUniqueID();
    m_MeshData[result.mesh.vertexResourceId].assign((const byte *)buffer->contents()+16,(size_t)byteSize-16);
    buffer->release();
    if(indexed)
    { result.mesh.indexResourceId=ResourceIDGen::GetNewUniqueID(); m_MeshData[result.mesh.indexResourceId]=indices;
      result.mesh.indexByteStride=stride; result.mesh.indexByteSize=indices.size(); result.mesh.baseVertex=action->baseVertex-(int32_t)first;
      result.mesh.allowRestart=strip; result.mesh.restartIndex=stride==2 ? 0xffffU : 0xffffffffU; }
    result.mesh.numIndices=action->numIndices; result.mesh.vertexByteStride=program->vertexStride;
    result.mesh.vertexByteSize=instanceStride; result.mesh.topology=Topology::TriangleList;
    switch(m_pDriver->m_ReplayTopology)
    { case MTL::PrimitiveTypePoint: result.mesh.topology=Topology::PointList; break;
      case MTL::PrimitiveTypeLine: result.mesh.topology=Topology::LineList; break;
      case MTL::PrimitiveTypeLineStrip: result.mesh.topology=Topology::LineStrip; break;
      case MTL::PrimitiveTypeTriangleStrip: result.mesh.topology=Topology::TriangleStrip; break;
      default: break; }
    result.mesh.format.type=ResourceFormatType::Regular; result.mesh.format.compType=CompType::Float;
    result.mesh.format.compCount=4; result.mesh.format.compByteWidth=4; result.mesh.unproject=true;
    result.instances=action->numInstances; result.instanceStride=instanceStride;
    const auto &data=m_MeshData[result.mesh.vertexResourceId];
    Vec4f origin; memcpy(&origin,data.data(),16); bool found=false;
    result.mesh.nearPlane=0.1f; result.mesh.farPlane=100.0f;
    for(uint32_t i=1;i<count && !found;i++)
    { Vec4f point; memcpy(&point,data.data()+i*program->vertexStride,16);
      DeriveNearFar(point,origin,result.mesh.nearPlane,result.mesh.farPlane,found); }
    if(!found && origin.z>0 && origin.w>origin.z) { result.mesh.nearPlane=origin.z; result.mesh.farPlane=FLT_MAX; }
  };
  capture();
  ReplayLog(eventId,eReplay_Full);
}
MeshFormat MetalReplay::GetPostVSBuffers(uint32_t eventId,uint32_t instance,uint32_t view,MeshDataStage stage)
{
  MeshFormat mesh;
  if(stage!=MeshDataStage::VSOut && stage!=MeshDataStage::Count) { mesh.status="Metal has no geometry shader output"; return mesh; }
  if(view) { mesh.status="Metal vertex amplification views are not implemented"; return mesh; }
  InitPostVSBuffers(eventId);
  const auto &data=m_PostVS[eventId]; mesh=data.mesh;
  if(!mesh.status.empty()) return mesh;
  if(instance>=data.instances) { mesh.status="Instance is outside this draw"; mesh.vertexResourceId=ResourceId(); return mesh; }
  mesh.vertexByteOffset=data.instanceStride*instance;
  return mesh;
}
