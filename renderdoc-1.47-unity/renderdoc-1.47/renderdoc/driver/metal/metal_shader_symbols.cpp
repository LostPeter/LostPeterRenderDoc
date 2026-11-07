#include "metal_shader_symbols.h"
#include "metal_device.h"
#include "metal_function.h"
#include "metal_replay.h"
#include "serialise/rdcfile.h"
#include <set>
#include <cctype>

namespace
{
std::mutex PolicyLock;
std::set<rdcstr> SymbolShaders;
const rdcstr SymbolSection="renderdoc/metal/shader-debug-symbols";
bool enabled(const rdcstr &name)
{
  std::lock_guard<std::mutex> guard(PolicyLock);
  return SymbolShaders.count(name)!=0;
}
rdcstr filename(rdcstr name)
{
  for(char &c:name) if(!isalnum((unsigned char)c) && c!='_' && c!='-' && c!='.') c='_';
  return name.substr(0,160)+".metal";
}
}
extern "C" __attribute__((visibility("default"))) uint32_t
RENDERDOC_Metal_SetShaderDebugSymbols(const char *name,uint32_t enable)
{
  std::lock_guard<std::mutex> guard(PolicyLock);
  if(!name) {SymbolShaders.clear();return 1;}
  if(!*name || strlen(name)>4096) return 0;
  if(enable) SymbolShaders.insert(name);else SymbolShaders.erase(name);
  return 1;
}
std::shared_ptr<MetalSymbolLibrary> MetalSnapshotLibrary(NS::String *source,MTL::CompileOptions *options)
{
  auto snapshot=std::make_shared<MetalSymbolLibrary>();
  snapshot->source=source ? source->utf8String():"";
  snapshot->flags=options && !options->fastMathEnabled() ? "-fno-fast-math ":"-ffast-math ";
  if(options && options->languageVersion())
  {uint32_t language=(uint32_t)options->languageVersion();
    snapshot->flags+=StringFormat::Fmt("-std=metal%u.%u ",language>>16,language&0xffff);}
  auto macros=options ? options->preprocessorMacros():NULL;
  if(macros)
  {
    auto keys=macros->keyEnumerator<NS::String>();
    while(auto key=keys->nextObject())
    {
      auto value=macros->object<NS::Object>(key);if(!value)continue;
      snapshot->source="#define "+rdcstr(key->utf8String())+" "+value->description()->utf8String()+"\n"+snapshot->source;
    }
  }
  return snapshot;
}
void WrappedMTLDevice::RegisterShaderDebugSymbols(const RDMTL::RenderPipelineDescriptor &descriptor)
{
  if(!enabled(descriptor.label)) return;
  std::lock_guard<std::mutex> guard(m_ShaderSymbolsLock);
  for(auto function:{descriptor.vertexFunction,descriptor.fragmentFunction})
    if(function && function->symbolLibrary)
      m_ShaderSymbolSources[GetResID(function)]={descriptor.label,function->symbolLibrary};
}
void WrappedMTLDevice::WriteShaderDebugSymbols(RDCFile *rdc)
{
  if(!rdc) return;
  std::map<ResourceId,std::pair<rdcstr,std::shared_ptr<MetalSymbolLibrary>>> sources;
  {std::lock_guard<std::mutex> guard(m_ShaderSymbolsLock);sources=m_ShaderSymbolSources;}
  std::map<ResourceId,MetalShaderSymbolRecord> records;
  for(const auto &entry:sources)
  {
    const auto &name=entry.second.first;if(!enabled(name))continue;
    const auto &library=entry.second.second;
    std::lock_guard<std::mutex> guard(library->lock);
    if(!library->attempted)
    {
      library->attempted=true;
      if(!MetalBuildShaderSymbols(library->source,library->flags,filename(name),library->binary,library->error))
        RDCWARN("Metal symbols for %s: %s",name.c_str(),library->error.c_str());
    }
    auto &record=records[entry.first];record.shaderName=name;record.binary=library->binary;record.error=library->error;
  }
  if(records.empty()) return;
  SectionProperties props;props.name=SymbolSection;props.type=SectionType::Unknown;
  props.version=1;props.flags=SectionFlags::LZ4Compressed;
  StreamWriter memory(1024);
  WriteSerialiser ser(&memory,Ownership::Nothing);ser.WriteChunk(1);
  uint32_t count=(uint32_t)records.size();ser.Serialise("count"_lit,count);
  for(auto &entry:records)
  {
    ResourceId shader=entry.first;ser.Serialise("shader"_lit,shader);
    ser.Serialise("name"_lit,entry.second.shaderName);ser.Serialise("error"_lit,entry.second.error);
    ser.Serialise("symbols"_lit,entry.second.binary);
  }
  ser.EndChunk();
  auto writer=rdc->WriteSection(props);writer->Write(memory.GetData(),memory.GetOffset());delete writer;
}
RDResult MetalReplay::ReadShaderDebugSymbols(RDCFile *rdc)
{
  m_ShaderSymbols.clear();int section=rdc->SectionIndex(SymbolSection);
  if(section<0)return ResultCode::Succeeded;
  if(rdc->GetSectionProperties(section).version!=1)
    return RDResult(ResultCode::APIUnsupported,"Unsupported Metal shader symbols section version");
  ReadSerialiser ser(rdc->ReadSection(section),Ownership::Stream);
  if(ser.ReadChunk<uint32_t>()!=1)return RDResult(ResultCode::FileCorrupted,"Invalid Metal shader symbols record");
  uint32_t count=0;ser.Serialise("count"_lit,count);
  if(count>4096)return RDResult(ResultCode::FileCorrupted,"Too many Metal shader symbols records");
  for(uint32_t i=0;i<count && !ser.IsErrored();i++)
  {
    ResourceId shader;MetalShaderSymbolRecord record;
    ser.Serialise("shader"_lit,shader);ser.Serialise("name"_lit,record.shaderName);
    ser.Serialise("error"_lit,record.error);ser.Serialise("symbols"_lit,record.binary);
    if(record.binary.size()>64*1024*1024 || record.shaderName.size()>4096)
      return RDResult(ResultCode::FileCorrupted,"Metal shader symbols exceed supported bounds");
    m_ShaderSymbols[shader]=record;
  }
  ser.EndChunk();return ser.IsErrored() ? ser.GetError():RDResult(ResultCode::Succeeded);
}
