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

#include "metal_debug.h"
#include "metal_device.h"
#include "metal_texture.h"
#include "metal_buffer.h"
#include "metal_function.h"
#include "metal_library.h"
#include "metal_replay.h"
#include "metal_render_pipeline_state.h"
#include "maths/formatpacking.h"
#include "os/os_specific.h"
#if ENABLED(ENABLE_UNIT_TESTS)
#include "catch/catch.hpp"
#include <fstream>
#include <dispatch/dispatch.h>
TEST_CASE("Metal vertex output instrumentation preserves real shader outputs", "[metal][gpu][.integration]")
{
  auto program=MetalPrepareVertexCapture({},R"metal(
#include <metal_stdlib>
using namespace metal;
struct In { float3 pos [[attribute(0)]]; float2 uv [[attribute(1)]]; };
struct Out { float2 uv; float4 pos [[position]]; half3 normal; uint index; };
vertex Out meshVS(In v [[stage_in]],uint vid [[vertex_id]],uint iid [[instance_id]],constant float4 &t [[buffer(2)]])
{ return {v.uv,float4(v.pos+t.xyz*float(iid),1),half3(0,1,0),vid}; }
)metal","meshVS",ResourceIDGen::GetNewUniqueID());
  INFO(program->error); REQUIRE(program->error.empty());
  REQUIRE(program->reflection.inputSignature.size()==2);
  REQUIRE(program->reflection.outputSignature.size()==4);
  REQUIRE(program->reflection.outputSignature[0].systemValue==ShaderBuiltin::Position);
  REQUIRE(program->vertexStride==40);
  std::ofstream("/tmp/metal-mesh-v8-instrumented.ll") << program->instrumentedIR.c_str();
  REQUIRE(MetalCompileDebugShader(*program));
  auto pool=NS::AutoreleasePool::alloc()->init(); auto device=MTL::CreateSystemDefaultDevice(); REQUIRE(device);
  NS::Error *error=NULL;
  auto binary=dispatch_data_create(program->library.data(),program->library.size(),NULL,DISPATCH_DATA_DESTRUCTOR_DEFAULT);
  auto lib=device->newLibrary(binary,&error); dispatch_release(binary); REQUIRE(lib);
  auto fn=lib->newFunction(NS::String::string("meshVS",NS::UTF8StringEncoding)); REQUIRE(fn);
  auto desc=MTL::RenderPipelineDescriptor::alloc()->init(); desc->setVertexFunction(fn); desc->setRasterizationEnabled(false);
  for(uint32_t i=0;i<2;i++) { auto a=desc->vertexDescriptor()->attributes()->object(i); a->setFormat(i ? MTL::VertexFormatFloat2 : MTL::VertexFormatFloat3); a->setOffset(i ? 12:0); a->setBufferIndex(0); }
  desc->vertexDescriptor()->layouts()->object(0)->setStride(20);
  auto pipeline=device->newRenderPipelineState(desc,&error); INFO((error ? error->localizedDescription()->utf8String():"")); REQUIRE(pipeline);
  pipeline->release(); desc->release(); fn->release(); lib->release(); device->release(); pool->release();
  delete program;
}

TEST_CASE("Metal Mesh Viewer reads indexed and instanced vertex outputs and draws wireframes", "[metal][gpu][.integration]")
{
  const bool indexed=GENERATE(false,true);
  const uint32_t width=GENERATE(2U,4U);
  auto pool=NS::AutoreleasePool::alloc()->init();
  auto real=MTL::CreateSystemDefaultDevice(); REQUIRE(real);
  auto capture=new WrappedMTLDevice(real,ResourceIDGen::GetNewUniqueID(),false);
  auto device=(MTL::Device *)capture;
  NS::Error *error=NULL;
  auto library=device->newLibrary(NS::String::string(R"metal(
#include <metal_stdlib>
using namespace metal;
struct In { float3 pos [[attribute(0)]]; float2 uv [[attribute(1)]]; };
struct Out { float2 uv; float4 pos [[position]]; half3 normal; uint index; };
vertex Out meshVS(In v [[stage_in]],uint vid [[vertex_id]],uint iid [[instance_id]],constant float4 &t [[buffer(2)]])
{ float a=0; for(uint j=0;j<(vid&3);j++) a+=t.w;
  return {v.uv,float4(v.pos+t.xyz*float(iid)+float3(a,0,0),1),half3(0,1,0),vid}; }
fragment float4 meshFS(Out v [[stage_in]]) { return float4(v.uv,0.5,1); }
)metal",NS::UTF8StringEncoding),NULL,&error);
  INFO((error ? error->localizedDescription()->utf8String() : "")); REQUIRE(library);
  auto vs=library->newFunction(NS::String::string("meshVS",NS::UTF8StringEncoding));
  auto fs=library->newFunction(NS::String::string("meshFS",NS::UTF8StringEncoding));
  auto desc=MTL::RenderPipelineDescriptor::alloc()->init(); desc->setVertexFunction(vs); desc->setFragmentFunction(fs);
  desc->colorAttachments()->object(0)->setPixelFormat(MTL::PixelFormatRGBA8Unorm);
  for(uint32_t i=0;i<2;i++) { auto a=desc->vertexDescriptor()->attributes()->object(i); a->setFormat(i ? MTL::VertexFormatFloat2 : MTL::VertexFormatFloat3); a->setOffset(i ? 12:0); a->setBufferIndex(0); }
  desc->vertexDescriptor()->layouts()->object(0)->setStride(20);
  auto pipeline=device->newRenderPipelineState(desc,&error); REQUIRE(pipeline); desc->release();
  const float vertices[]={-.6f,-.6f,.5f,0,0, .6f,-.6f,.5f,1,0, 0,.6f,.5f,.5f,1, -.6f,-.6f,.5f,0,0};
  auto vb=device->newBuffer(vertices,sizeof(vertices),MTL::ResourceStorageModeShared);
  byte indexData[32]={};
  for(uint32_t i=0;i<3;i++) { uint32_t index=i+1; memcpy(indexData+(i+2)*width,&index,width); }
  auto ib=device->newBuffer(indexData,sizeof(indexData),MTL::ResourceStorageModeShared);
  float offset[4]={0,0,0,0}; auto ub=device->newBuffer(offset,16,MTL::ResourceStorageModeShared);
  auto td=MTL::TextureDescriptor::texture2DDescriptor(MTL::PixelFormatRGBA8Unorm,32,32,false);
  td->setStorageMode(MTL::StorageModeShared); td->setUsage(MTL::TextureUsageRenderTarget);
  auto texture=device->newTexture(td); REQUIRE(texture);
  auto queue=device->newCommandQueue();
  RenderDoc::Inst().SetCaptureFileTemplate("/tmp/metal-mesh-v8");
  capture->StartFrameCapture(DeviceOwnedWindow(capture,NULL));
  auto command=queue->commandBuffer(); auto pass=MTL::RenderPassDescriptor::renderPassDescriptor();
  pass->colorAttachments()->object(0)->setTexture(texture); pass->colorAttachments()->object(0)->setLoadAction(MTL::LoadActionClear);
  pass->colorAttachments()->object(0)->setStoreAction(MTL::StoreActionStore);
  auto enc=command->renderCommandEncoder(pass); enc->setRenderPipelineState(pipeline);
  enc->setVertexBuffer(vb,0,0); enc->setVertexBuffer(ub,0,2);
  if(indexed) enc->drawIndexedPrimitives(MTL::PrimitiveTypeTriangle,3,width==2 ? MTL::IndexTypeUInt16:MTL::IndexTypeUInt32,ib,2*width,2,-1,2);
  else enc->drawPrimitives(MTL::PrimitiveTypeTriangle,1,3,2,2);
  // A future draw in the same render pass must not appear when showing the first draw's pass.
  enc->drawPrimitives(MTL::PrimitiveTypeTriangle,1,3,2,9);
  enc->endEncoding(); offset[0]=.05f; offset[1]=.025f; memcpy(ub->contents(),offset,16);
  command->commit(); command->waitUntilCompleted(); REQUIRE(uint32_t(command->status())==uint32_t(MTL::CommandBufferStatusCompleted));
  capture->SetLastPresentedIamge(GetResID(GetWrapped(texture)));
  REQUIRE(capture->EndFrameCapture(DeviceOwnedWindow(capture,NULL)));
  auto file=RENDERDOC_OpenCaptureFile(); REQUIRE(file->OpenFile(RenderDoc::Inst().GetCaptures().back().path,"",NULL).OK());
  auto opened=file->OpenCapture(ReplayOptions(),NULL); REQUIRE(opened.first.OK()); auto c=opened.second;
  uint32_t eid=0; for(const auto &a:c->GetRootActions()) if(!eid && (a.flags & ActionFlags::Drawcall)) eid=a.eventId;
  REQUIRE(eid); c->SetFrameEvent(eid,true);
  auto before=c->GetTextureData(GetResID(GetWrapped(texture)),Subresource()); REQUIRE(!before.empty());
  const auto &state=c->GetPipelineState(); auto attrs=state.GetVertexInputs(); REQUIRE(attrs.size()==2);
  REQUIRE(attrs[0].format.compCount==3); REQUIRE(attrs[0].used); REQUIRE(attrs[1].byteOffset==12);
  auto reflection=state.GetShaderReflection(ShaderStage::Vertex); REQUIRE(reflection); REQUIRE(reflection->outputSignature.size()==4);
  // Real GPU instruction traces must select one invocation and restore the original frame.
  for(bool pixel:{false,true,false})
  {
    auto refl=state.GetShaderReflection(pixel ? ShaderStage::Pixel:ShaderStage::Vertex);
    REQUIRE(refl); INFO(refl->debugInfo.debugStatus); REQUIRE(refl->debugInfo.debuggable);
    REQUIRE(refl->debugInfo.encoding==ShaderEncoding::MSL); REQUIRE(!refl->debugInfo.files.empty());
    REQUIRE(refl->debugInfo.sourceDebugInformation);
    auto trace=pixel ? c->DebugPixel(16,16,DebugPixelInputs()) : c->DebugVertex(0,1,0,0);
    for(const auto &message:c->GetDebugMessages()) INFO(message.description);
    REQUIRE(trace); REQUIRE(trace->debugger); REQUIRE(!trace->instInfo.empty());
    size_t steps=0,changes=0;
    while(true) {auto batch=c->ContinueDebug(trace->debugger);if(batch.empty())break;for(const auto &step:batch) {steps++;changes+=step.changes.size();}}
    REQUIRE(steps>2); REQUIRE(changes>0);
    REQUIRE(trace->inputs[0].value.u32v[0]==(pixel ? 16U:indexed ? 0U:1U));
    REQUIRE(trace->inputs[0].value.u32v[1]==(pixel ? 16U:3U));
    c->FreeTrace(trace);
    REQUIRE(c->GetTextureData(GetResID(GetWrapped(texture)),Subresource())==before);
  }
  MeshFormat mesh;
  for(uint32_t instance:{0U,1U,0U})
  {
    mesh=c->GetPostVSData(instance,0,MeshDataStage::VSOut); INFO(mesh.status);
    REQUIRE(mesh.status.empty()); REQUIRE(mesh.vertexResourceId!=ResourceId()); REQUIRE(mesh.numIndices==3); REQUIRE(mesh.vertexByteStride==40);
    auto bytes=c->GetBufferData(mesh.vertexResourceId,mesh.vertexByteOffset,mesh.vertexByteSize); REQUIRE(bytes.size()==120);
    for(uint32_t i=0;i<3;i++)
    {
      uint32_t vertex=indexed ? i:i+1; float fields[9]; memcpy(fields,bytes.data()+40*i,36);
      REQUIRE(fields[0]==Approx(vertices[vertex*5]+.05f*(instance+2)));
      REQUIRE(fields[1]==Approx(vertices[vertex*5+1]+.025f*(instance+2)));
      REQUIRE(fields[2]==Approx(.5f)); REQUIRE(fields[3]==Approx(1));
      REQUIRE(fields[4]==Approx(vertices[vertex*5+3])); REQUIRE(fields[5]==Approx(vertices[vertex*5+4]));
      REQUIRE(fields[6]==Approx(0)); REQUIRE(fields[7]==Approx(1)); REQUIRE(fields[8]==Approx(0));
      uint32_t id; memcpy(&id,bytes.data()+40*i+36,4); REQUIRE(id==vertex);
    }
    REQUIRE(c->GetTextureData(GetResID(GetWrapped(texture)),Subresource())==before);
  }
  auto output=c->CreateOutput(CreateHeadlessWindowingData(128,128),ReplayOutputType::Mesh);
  MeshDisplay display; display.type=MeshDataStage::VSOut; display.position=mesh;
  display.position.unproject=false; display.position.meshColor=FloatVector(1,1,1,1);
  display.visualisationMode=Visualisation::NoSolid;
  output->SetMeshDisplay(display); output->Display();
  auto pixels=output->ReadbackOutputTexture(); REQUIRE(pixels.size()==128*128*3);
  display.showWholePass=true; output->SetMeshDisplay(display); output->Display();
  REQUIRE(output->ReadbackOutputTexture()==pixels);
  display.showWholePass=false;
  size_t lit=0; for(size_t i=0;i<pixels.size();i+=3) if(pixels[i]>200 && pixels[i+1]>200 && pixels[i+2]>200) lit++;
  REQUIRE(lit>30);
  display.position.topology=Topology::PointList;
  output->SetMeshDisplay(display); output->Display(); auto points=output->ReadbackOutputTexture();
  size_t difference=0; for(size_t i=0;i<pixels.size();i+=3)
    if(memcmp(pixels.data()+i,points.data()+i,3)) difference++;
  REQUIRE(difference>30);
  // VS In follows the original draw's vertex/index offset and layout, through the same GL renderer.
  display.type=MeshDataStage::VSIn; display.position=MeshFormat();
  display.position.vertexResourceId=GetResID(GetWrapped(vb)); display.position.vertexByteStride=20;
  display.position.vertexByteOffset=indexed ? 0:20; display.position.numIndices=3;
  display.position.format=attrs[0].format; display.position.topology=Topology::TriangleList;
  if(indexed) { display.position.indexResourceId=GetResID(GetWrapped(ib)); display.position.indexByteOffset=2*width;
    display.position.indexByteStride=width; display.position.baseVertex=-1; }
  output->SetMeshDisplay(display); output->Display(); auto inputLines=output->ReadbackOutputTexture();
  display.position.topology=Topology::PointList;
  output->SetMeshDisplay(display); output->Display(); auto inputPoints=output->ReadbackOutputTexture();
  difference=0; for(size_t i=0;i<inputLines.size();i+=3)
    if(memcmp(inputLines.data()+i,inputPoints.data()+i,3)) difference++;
  REQUIRE(difference>30);
  REQUIRE(c->GetTextureData(GetResID(GetWrapped(texture)),Subresource())==before);
  output->Shutdown(); c->Shutdown(); file->Shutdown(); pool->release();
}
TEST_CASE("Metal native vertex buffer writes compile without rasterization", "[metal][gpu][.integration]")
{
  auto pool=NS::AutoreleasePool::alloc()->init(); auto device=MTL::CreateSystemDefaultDevice(); REQUIRE(device);
  NS::Error *error=NULL;
  const rdcstr source=R"metal(
#include <metal_stdlib>
using namespace metal;
struct In { float3 p [[attribute(0)]]; float2 uv [[attribute(1)]]; };
vertex void nativeVS(In v [[stage_in]], uint vid [[vertex_id]], device uint *out [[buffer(30)]])
{ out[vid]=as_type<uint>(v.p.x); }
)metal";
  auto lib=device->newLibrary(NS::String::string(source.c_str(),NS::UTF8StringEncoding),NULL,&error); REQUIRE(lib);
  auto fn=lib->newFunction(NS::String::string("nativeVS",NS::UTF8StringEncoding)); REQUIRE(fn);
  auto desc=MTL::RenderPipelineDescriptor::alloc()->init(); desc->setVertexFunction(fn); desc->setRasterizationEnabled(false);
  desc->vertexDescriptor()->attributes()->object(0)->setFormat(MTL::VertexFormatFloat3);
  desc->vertexDescriptor()->attributes()->object(1)->setFormat(MTL::VertexFormatFloat2);
  desc->vertexDescriptor()->attributes()->object(1)->setOffset(12);
  desc->vertexDescriptor()->layouts()->object(0)->setStride(20);
  auto pipeline=device->newRenderPipelineState(desc,&error); INFO((error ? error->localizedDescription()->utf8String():"")); REQUIRE(pipeline);
  pipeline->release();
  auto program=MetalPrepareVertexCapture({},source,"nativeVS",ResourceIDGen::GetNewUniqueID());
  REQUIRE(!program->disassembly.empty());
  program->instrumentedIR=program->disassembly; program->vertexStride=4;
  REQUIRE(MetalCompileDebugShader(*program));
  auto binary=dispatch_data_create(program->library.data(),program->library.size(),NULL,DISPATCH_DATA_DESTRUCTOR_DEFAULT);
  auto roundtrip=device->newLibrary(binary,&error); dispatch_release(binary); REQUIRE(roundtrip);
  auto roundfn=roundtrip->newFunction(NS::String::string("nativeVS",NS::UTF8StringEncoding)); REQUIRE(roundfn);
  desc->setVertexFunction(roundfn); error=NULL;
  auto roundpipe=device->newRenderPipelineState(desc,&error); INFO((error ? error->localizedDescription()->utf8String():"")); REQUIRE(roundpipe);
  roundpipe->release(); roundfn->release(); roundtrip->release(); delete program;
  desc->release(); fn->release(); lib->release(); device->release(); pool->release();
}
TEST_CASE("Metal shader viewing selects embedded MSL or AIR without debug source", "[metal][.integration]")
{
  const bool debug=GENERATE(false,true);
  rdcstr source=R"metal(#include <metal_stdlib>
using namespace metal;
// Commas and unmatched punctuation inside strings must remain intact: , ( [ {
vertex float4 sourceVS(uint id [[vertex_id]])
{ return float4(float(id)*0.25, 0, 0, 1); }
fragment float4 sourceFS(float4 pos [[position]])
{ return float4(pos.xy*0.1, 0.5, 1); }
)metal";
  auto probe=MetalPrepareDebugShader({},source,"sourceVS",ResourceIDGen::GetNewUniqueID(),ShaderStage::Vertex);
  INFO(probe->error);REQUIRE(probe->reflection.debugInfo.debuggable);
  const rdcstr dir=FileIO::GetTempFolderFilename()+"/rdc-metal-v9-source-"+ToStr(Process::GetCurrentPID());
  FileIO::CreateParentDirectory(dir+"/source.metal");
  FileIO::WriteAll(dir+"/source.metal",source);
  Process::ProcessResult result={};
  rdcstr flags=debug ? "-gline-tables-only -frecord-sources ":"";
  rdcstr args="-c -O1 "+flags+"\""+dir+"/source.metal\" -o \""+dir+"/source.air\"";
  Process::LaunchProcess(probe->compiler,"",args,true,&result);INFO(result.strStderror);REQUIRE(result.retCode==0);
  auto linker=probe->compiler.substr(0,probe->compiler.find_last_of("/"))+"/metallib";
  Process::LaunchProcess(linker,"","\""+dir+"/source.air\" -o \""+dir+"/source.metallib\"",true,&result);
  INFO(result.strStderror);REQUIRE(result.retCode==0);
  bytebuf binary;REQUIRE(FileIO::ReadAll(dir+"/source.metallib",binary));
  for(ShaderStage stage:{ShaderStage::Vertex,ShaderStage::Pixel})
  {
    auto p=MetalPrepareDebugShader(binary,"",stage==ShaderStage::Vertex ? "sourceVS":"sourceFS",ResourceIDGen::GetNewUniqueID(),stage);
    INFO(p->error);REQUIRE(!p->disassembly.empty());REQUIRE(p->reflection.debugInfo.debuggable);
    REQUIRE(p->reflection.debugInfo.files.empty()==!debug);
    REQUIRE(p->reflection.debugInfo.sourceDebugInformation==debug);
    if(debug) { REQUIRE(p->reflection.debugInfo.encoding==ShaderEncoding::MSL); REQUIRE(p->reflection.debugInfo.files[0].contents==source); }
    else REQUIRE(p->reflection.debugInfo.encoding==ShaderEncoding::Unknown);
    delete p;
  }
  delete probe;
  for(const char *name:{"source.metal","source.air","source.metallib"}) FileIO::Delete(dir+"/"+name);
}

#endif
