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
#include <unistd.h>
#include <bzlib.h>
#include <regex>
#include <sstream>
#include "os/os_specific.h"

namespace
{
using std::string;
using std::vector;
string trim(string s)
{
  size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
  return a == string::npos ? string() : s.substr(a, b - a + 1);
}
vector<string> split(const string &s)
{
  vector<string> ret;
  int depth = 0;
  bool quoted = false;
  size_t start = 0;
  for(size_t i = 0; i < s.size(); i++)
  {
    if(s[i]=='"') quoted=!quoted;
    if(quoted) {if(s[i]=='\\' && i+1<s.size()) i++;continue;}
    if(s[i] == '(' || s[i] == '<'  || s[i] == '{' || s[i] == '[')
      depth++;
    if(s[i] == ')' || s[i] == '>' || s[i] == '}' || s[i] == ']')
      depth--;
    if(s[i] == ',' && depth == 0)
    {
      ret.push_back(trim(s.substr(start, i - start)));
      start = i + 1;
    }
  }
  if(start < s.size())
    ret.push_back(trim(s.substr(start)));
  return ret;
}
string type(const string &s)
{
  std::smatch m;
  if(std::regex_search(
         s, m,
         std::regex(
             R"((<\s*[0-9]+\s+x\s+(?:i[0-9]+|float|half|double)\s*>|i[0-9]+|float|half|double|void))")))
    return m[1];
  return "";
}
string quote(const rdcstr &s)
{
  string ret = "\"";
  for(char c : s)
  {
    if(c == '"' || c == '\\')
      ret += '\\';
    ret += c;
  }
  return ret + "\"";
}
rdcstr compiler()
{
  rdcstr candidate = Process::GetEnvVariable("RENDERDOC_METAL_COMPILER");
  if(!candidate.empty() && FileIO::exists(candidate))
    return candidate;
  Process::ProcessResult result = {};
  Process::LaunchProcess("/usr/bin/xcrun", "", "--find metal", true, &result);
  candidate = trim(result.strStdout.c_str()).c_str();
  if(result.retCode == 0 && FileIO::exists(candidate))
  {
    // xcrun can return the Xcode forwarding stub; LaunchProcess forwards normally on the host.
    return candidate;
  }
  rdcstr root = "/private/var/run/com.apple.security.cryptexd/mnt";
  rdcarray<PathEntry> entries;
  FileIO::GetFilesInDirectory(root, entries);
  for(const auto &asset : entries)
    if(asset.filename.contains("MobileAsset.MetalToolchain"))
    {
      rdcstr tools = root + "/" + asset.filename + "/Metal.xctoolchain/usr/metal";
      rdcarray<PathEntry> versions;
      FileIO::GetFilesInDirectory(tools, versions);
      for(const auto &version : versions)
      {
        candidate = tools + "/" + version.filename + "/bin/metal";
        if(FileIO::exists(candidate))
          return candidate;
      }
    }
  return "";
}
struct Temp
{
  rdcstr dir;
  Temp()
  {
    rdcstr pattern = FileIO::GetTempFolderFilename() + "/rdc-metal-debug-XXXXXX";
    vector<char> path(pattern.begin(), pattern.end());
    path.push_back(0);
    if(mkdtemp(path.data()))
      dir = path.data();
  }
  ~Temp()
  {
    if(dir.empty())
      return;
    rdcarray<PathEntry> entries;
    FileIO::GetFilesInDirectory(dir, entries);
    for(const auto &entry : entries)
      FileIO::Delete(dir + "/" + entry.filename);
    rmdir(dir.c_str());
  }
};
bool run(MetalDebugProgram &p, const string &args)
{
  Process::ProcessResult result = {};
  Process::LaunchProcess(p.compiler, "", args.c_str(), true, &result);
  if(result.retCode == 0)
    return true;
  p.error = "Metal debug compiler: " + result.strStderror + result.strStdout;
  return false;
}
string helper()
{
  std::ostringstream o;
  o << "\ndefine internal void @rdcRecord(i32 addrspace(1)* %trace, <3 x i32> %gid, i32 "
       "%instruction";
  for(int i = 0; i < 16; i++)
    o << ", i32 %v" << i;
  o << ") alwaysinline {\nentry:\n";
  for(int i = 0; i < 3; i++)
    o << "  %p" << i << " = getelementptr i32, i32 addrspace(1)* %trace, i32 " << i + 2 << "\n"
      << "  %t" << i << " = load i32, i32 addrspace(1)* %p" << i << "\n"
      << "  %g" << i << " = extractelement <3 x i32> %gid, i32 " << i << "\n"
      << "  %e" << i << " = icmp eq i32 %t" << i << ", %g" << i << "\n";
  o << R"(  %xy = and i1 %e0, %e1
  %eq = and i1 %xy, %e2
  br i1 %eq, label %record, label %end
record:
  %count = load volatile i32, i32 addrspace(1)* %trace
  %safe = icmp ult i32 %count, 65536
  br i1 %safe, label %write, label %overflow
write:
  %offset = mul i32 %count, 17
  %start = add i32 %offset, 8
  %ip = getelementptr i32, i32 addrspace(1)* %trace, i32 %start
  store volatile i32 %instruction, i32 addrspace(1)* %ip
)";
  for(int i = 0; i < 16; i++)
    o << "  %o" << i << " = add i32 %start, " << i + 1 << "\n"
      << "  %vp" << i << " = getelementptr i32, i32 addrspace(1)* %trace, i32 %o" << i << "\n"
      << "  store volatile i32 %v" << i << ", i32 addrspace(1)* %vp" << i << "\n";
  o << R"(  %next = add i32 %count, 1
  store volatile i32 %next, i32 addrspace(1)* %trace
  br label %end
overflow:
  %ov = getelementptr i32, i32 addrspace(1)* %trace, i32 1
  store volatile i32 1, i32 addrspace(1)* %ov
  br label %end
end:
  ret void
}
)";
  return o.str();
}
// Numeric AIR SSA values are exposed as registers. Pointer/opaque handle results still have
// instruction steps, but no fabricated numeric value. Aggregates are observed at extractvalue.
void describe(const string &line, MetalDebugProgram::Instruction &ins)
{
  auto equal = line.find(" = ");
  if(equal == string::npos)
    return;
  ins.name = trim(line.substr(0, equal)).c_str();
  string rhs = trim(line.substr(equal + 3));
  if(rhs.find("insertvalue ")==0 || rhs.find("phi <{")==0 || rhs.find("phi {")==0 || rhs.find("load <{")==0 || rhs.find("load {")==0) return;
  string t = type(rhs);
  if(rhs.find("select ") == 0)
  {
    auto operands = split(rhs.substr(7));
    if(operands.size() != 3)
      return;
    t = type(operands[1]);
  }
  if(rhs.find("load ") == 0 && rhs.substr(0, rhs.find(',')).find('*') != string::npos)
    return;
  if(rhs.find("getelementptr") == 0 || rhs.find("alloca") == 0 ||
     (rhs.find("* ") != string::npos && rhs.find("load ") != 0 && rhs.find("call ") == string::npos))
    return;
  if(rhs.find("extractelement") == 0)
  {
    std::smatch m;
    if(std::regex_search(t, m, std::regex(R"(<\s*\d+\s+x\s+(\w+)\s*>)")))
      t = m[1];
  }
  if(rhs.find("shufflevector") == 0)
  {
    auto args = split(rhs.substr(14));
    if(args.size() == 3)
    {
      std::smatch m;
      if(std::regex_search(args[2], m, std::regex(R"(<\s*(\d+)\s+x\s+i32\s*>)")))
      {
        string scalar = t.substr(t.find('x') + 1);
        scalar = trim(scalar.substr(0, scalar.find('>')));
        t = "<" + m[1].str() + " x " + scalar + ">";
      }
    }
  }
  if(rhs.find("extractvalue") == 0)
  {
    auto a = rhs.find('{'), b = rhs.find('}');
    if(a == string::npos || b == string::npos)
      return;
    auto fields = split(rhs.substr(a + 1, b - a - 1));
    auto idx = rhs.rfind(',');
    if(idx == string::npos)
      return;
    int n = atoi(rhs.c_str() + idx + 1);
    if(n < 0 || size_t(n) >= fields.size())
      return;
    t = type(fields[n]);
  }
  if(rhs.find("call") != string::npos && rhs.find('{') < rhs.find('@'))
    return;
  if(rhs.find(" to ") != string::npos)
    t = type(rhs.substr(rhs.find(" to ") + 4));
  bool cmp = rhs.find("icmp ") == 0 || rhs.find("fcmp ") == 0;
  std::smatch match;
  uint32_t cols = 1;
  if(std::regex_match(t, match, std::regex(R"(<\s*(\d+)\s+x\s+(\w+)\s*>)")))
  {
    cols = atoi(match[1].str().c_str());
    t = match[2];
  }
  if(cmp)
    t = "i1";
  uint32_t bits = t == "float"                  ? 32
                  : t == "half"                 ? 16
                  : t == "double"               ? 64
                  : t.size() > 1 && t[0] == 'i' ? atoi(t.c_str() + 1)
                                                : 0;
  if(!bits || bits > 64 || cols * (bits > 32 ? 2 : 1) > 16)
    return;
  ins.columns = cols;
  ins.bits = bits;
  ins.floating = t == "float" || t == "half" || t == "double";
  ins.type = (cols > 1 ? "<" + std::to_string(cols) + " x " + t + ">" : t).c_str();
}
// The linker moves -frecord-sources out of AIR into an SARC/bzip2 tar record.
// Decode in memory, with bounded sizes; never extract capture-supplied paths to disk.
void archiveSources(MetalDebugProgram &p,const bytebuf &library)
{
  const size_t limit=32*1024*1024;
  for(size_t i=0;i+18<=library.size();i++)
  {
    if(memcmp(library.data()+i,"SARC",4)) continue;
    uint32_t size;memcpy(&size,library.data()+i+4,4);
    if(size<10 || size>library.size()-i-8 || memcmp(library.data()+i+8,"source\0BZh",10)) continue;
    bytebuf tar;unsigned int length=0;int result=BZ_OUTBUFF_FULL;
    for(size_t capacity=1024*1024;capacity<=limit && result==BZ_OUTBUFF_FULL;capacity*=2)
    {
      tar.resize(capacity);length=(unsigned int)capacity;
      result=BZ2_bzBuffToBuffDecompress((char *)tar.data(),&length,(char *)library.data()+i+15,size-7,0,0);
    }
    if(result!=BZ_OK) continue;
    tar.resize(length);
    auto octal=[](const byte *text,size_t count,uint64_t &value) {
      value=0;bool digits=false;
      for(size_t j=0;j<count;j++)
      {byte c=text[j];if(c==' ' && !digits) continue;if(!c || c==' ')return digits;
        if(c<'0' || c>'7' || value>(UINT64_MAX-7)/8) return false;value=value*8+(c-'0');digits=true;}
      return digits;
    };
    auto name=[](const byte *text,size_t count) {size_t n=0;while(n<count && text[n])n++;return string((const char *)text,n);};
    string longName;
    for(size_t offset=0;offset+512<=tar.size() && p.reflection.debugInfo.files.size()<256;)
    {
      const byte *header=tar.data()+offset;if(!header[0])break;
      uint64_t bytes=0,checksum=0;
      if(!octal(header+124,12,bytes) || !octal(header+148,8,checksum) || bytes>tar.size()-offset-512) break;
      uint64_t sum=0;for(size_t k=0;k<512;k++) sum+=k>=148 && k<156 ? ' ':header[k];
      if(sum!=checksum) break;
      string path=name(header,100),prefix=name(header+345,155);
      if(!prefix.empty())path=prefix+"/"+path;
      const byte *data=header+512;
      if(header[156]=='L') longName=name(data,(size_t)bytes);
      else if(header[156]=='x')
      {
        // POSIX extended path: each record is '<length> path=<name>\n'.
        string pax((const char *)data,(size_t)bytes);size_t pos=pax.find(" path=");
        if(pos!=string::npos) {auto end=pax.find('\n',pos);longName=pax.substr(pos+6,end-pos-6);}
      }
      else if(header[156]=='0' || header[156]==0)
      {
        if(!longName.empty()) {path=longName;longName.clear();}
        if(path!="metal-options.txt" && path!="metal-working-dir.txt" && path!="original-input-filename.txt" && bytes && bytes<=limit)
        {ShaderSourceFile file;file.filename=path.c_str();file.contents=rdcstr((const char *)data,(size_t)bytes);p.reflection.debugInfo.files.push_back(file);}
      }
      offset+=512+((size_t(bytes)+511)/512)*512;
    }
    if(!p.reflection.debugInfo.files.empty()) {p.reflection.debugInfo.encoding=ShaderEncoding::MSL;return;}
  }
}
// LLVM metadata strings use hexadecimal byte escapes, including newlines and quotes.
string unquote(string value)
{
  if(value.size()<2) return "";
  value=value.substr(value[0]=='!' ? 2:1,value.size()-(value[0]=='!' ? 3:2));
  string result;
  for(size_t i=0;i<value.size();i++)
  { if(value[i]=='\\' && i+2<value.size() && isxdigit(value[i+1]) && isxdigit(value[i+2]))
    { result+=char(strtoul(value.substr(i+1,2).c_str(),NULL,16));i+=2; }
    else result+=value[i]; }
  return result;
}
void sourceInfo(MetalDebugProgram &p,const string &ir,const rdcstr &source)
{
  std::map<int,string> metadata;string line;std::smatch m;std::istringstream lines(ir);
  while(std::getline(lines,line)) if(std::regex_match(line,m,std::regex(R"(^!(\d+) = (.*))"))) metadata[atoi(m[1].str().c_str())]=m[2];
  auto stringField=[&](const string &text,const string &key)->string {
    std::smatch match;if(std::regex_search(text,match,std::regex(key+R"rx(: ("(?:\\[0-9a-fA-F]{2}|[^"])*"))rx"))) return unquote(match[1]);return ""; };
  auto number=[&](const string &text,const string &key)->int {
    std::smatch match;if(std::regex_search(text,match,std::regex(key+R"(: !?(\d+))"))) return atoi(match[1].str().c_str());return -1; };
  auto &info=p.reflection.debugInfo;
  // Only use entries in llvm_utils.sources, never arbitrary metadata strings as source code.
  if(info.files.empty() && std::regex_search(ir,m,std::regex(R"(!llvm_utils.sources = !\{([^\n]*)\})")))
  {
    std::vector<int> pending;string refs=m[1];std::regex ref(R"(!(\d+))");
    for(std::sregex_iterator it(refs.begin(),refs.end(),ref),end;it!=end;++it) pending.push_back(atoi((*it)[1].str().c_str()));
    std::set<int> seen;
    while(!pending.empty())
    {
      int id=pending.back();pending.pop_back();if(!seen.insert(id).second) continue;
      auto v=metadata[id];if(v.size()<3) continue;auto fields=split(v.substr(2,v.size()-3));
      if(fields.size()>=2 && fields[0].find("!\"")==0 && fields[1].find("!\"")==0)
      {ShaderSourceFile f;f.filename=unquote(fields[0]).c_str();f.contents=unquote(fields[1]).c_str();if(!f.contents.empty()) info.files.push_back(f);}
      else for(const auto &f:fields) if(f.size()>1 && isdigit(f[1])) pending.push_back(atoi(f.c_str()+1));
    }
  }
  if(info.files.empty() && !source.empty())
  {ShaderSourceFile f;f.filename=p.reflection.entryPoint+".metal";f.contents=source;info.files.push_back(f);}
  if(!info.files.empty()) info.encoding=ShaderEncoding::MSL;
  std::map<int,int> files;
  for(const auto &md:metadata)
    if(md.second.find("!DIFile(")!=string::npos)
    {auto filename=stringField(md.second,"filename");for(size_t i=0;i<info.files.size();i++)
      {string name=info.files[i].filename.c_str();if(filename==name || filename.substr(filename.find_last_of('/')+1)==name.substr(name.find_last_of('/')+1)) files[md.first]=(int)i;}}
  auto scopeFile=[&](int scope)->int {std::set<int> seen;while(scope>=0 && seen.insert(scope).second)
    {auto it=files.find(scope);if(it!=files.end()) return it->second;auto v=metadata[scope];int file=number(v,"file");scope=file>=0 ? file:number(v,"scope");}return -1;};
  for(auto &instruction:p.instructions)
  {
    string text=instruction.text.c_str();if(!std::regex_search(text,m,std::regex(R"(!dbg !(\d+))"))) continue;
    int id=atoi(m[1].str().c_str());std::set<int> seen;
    while(seen.insert(id).second) {int parent=number(metadata[id],"inlinedAt");if(parent<0)break;id=parent;}
    auto v=metadata[id];int file=scopeFile(number(v,"scope")),lineNo=number(v,"line"),column=number(v,"column");
    if(file>=0 && lineNo>0) {instruction.location.fileIndex=file;instruction.location.lineStart=instruction.location.lineEnd=lineNo;instruction.location.colStart=instruction.location.colEnd=std::max(0,column);info.sourceDebugInformation=true;}
  }
  if(info.sourceDebugInformation) for(const auto &ins:p.instructions) if(ins.location.fileIndex>=0) {info.entryLocation=ins.location;break;}
}
string selectHelper()
{
  return R"(
declare i32 @air.atomic.global.cmpxchg.weak.i32(i32 addrspace(1)* nocapture, i32* nocapture, i32, i32, i32, i32, i1)
define internal i1 @rdcSelect(i32 addrspace(1)* %trace, <3 x i32> %gid, i32 %primitive) alwaysinline {
entry:
  %expected = alloca i32, align 4
  %p0 = getelementptr i32, i32 addrspace(1)* %trace, i32 2
  %p1 = getelementptr i32, i32 addrspace(1)* %trace, i32 3
  %p2 = getelementptr i32, i32 addrspace(1)* %trace, i32 4
  %p3 = getelementptr i32, i32 addrspace(1)* %trace, i32 5
  %t0 = load i32, i32 addrspace(1)* %p0
  %t1 = load i32, i32 addrspace(1)* %p1
  %t2 = load i32, i32 addrspace(1)* %p2
  %t3 = load i32, i32 addrspace(1)* %p3
  %g0 = extractelement <3 x i32> %gid, i32 0
  %g1 = extractelement <3 x i32> %gid, i32 1
  %g2 = extractelement <3 x i32> %gid, i32 2
  %e0 = icmp eq i32 %t0, %g0
  %e1 = icmp eq i32 %t1, %g1
  %e2 = icmp eq i32 %t2, %g2
  %e3 = icmp eq i32 %t3, %primitive
  %any = icmp eq i32 %t3, -1
  %prim = or i1 %e3, %any
  %xy = and i1 %e0, %e1
  %xyz = and i1 %xy, %e2
  %eq = and i1 %xyz, %prim
  br i1 %eq, label %claim, label %skip
claim:
  %owner = getelementptr i32, i32 addrspace(1)* %trace, i32 6
  store i32 0, i32* %expected
  %old = call i32 @air.atomic.global.cmpxchg.weak.i32(i32 addrspace(1)* %owner, i32* %expected, i32 1, i32 0, i32 0, i32 2, i1 true)
  %won = icmp eq i32 %old, 0
  br i1 %won, label %selected, label %skip
selected:
  %primout = getelementptr i32, i32 addrspace(1)* %trace, i32 7
  store i32 %primitive, i32 addrspace(1)* %primout
  ret i1 true
skip:
  ret i1 false
}
)";
}
bool instrument(MetalDebugProgram &p, string s, const string &entry)
{
  s = std::regex_replace(s, std::regex(R"(%([0-9]+))"), "%rdv$1");
  s = std::regex_replace(s, std::regex(R"((^|\n)([0-9]+):)"), "$1rdv$2:");
  // Every definition shares the renamed numeric namespace, including unselected entries.
  // Give all implicit entry blocks a name so their PHI predecessors remain valid.
  {
    std::istringstream lines(s); std::ostringstream fixed; string current;
    while(std::getline(lines,current))
    {
      fixed<<current<<"\n";
      if(current.find("define ")==0)
      {
        string next;std::getline(lines,next);
        if(next.find(':')==string::npos)
        {
          int label=0;std::regex value(R"(%rdv(\d+))");
          for(std::sregex_iterator it(current.begin(),current.end(),value),end;it!=end;++it)
            label=std::max(label,atoi((*it)[1].str().c_str())+1);
          fixed<<"rdv"<<label<<":\n";
        }
        fixed<<next<<"\n";
      }
    }
    s=fixed.str();
  }
  const bool graphics=p.reflection.stage!=ShaderStage::Compute;
  const bool vertex=p.reflection.stage==ShaderStage::Vertex;
  const string marker=" @"+entry+"(";
  size_t pos=s.find(marker),start=s.rfind("define ",pos),end=s.find('\n',pos);
  if(pos==string::npos || start==string::npos) { p.error="AIR entry definition absent"; return false; }
  const string returnType=trim(s.substr(start+7,pos-start-7));
  string header=s.substr(start,pos-start)+marker;
  size_t open=pos+marker.size()-1,close=s.rfind(')',end);
  if(close==string::npos) { p.error="Invalid AIR entry signature"; return false; }
  auto argList=split(s.substr(open+1,close-open-1));
  std::map<int,string> meta;
  std::istringstream input(s); string line; int maxMeta=0,kernelNode=-1;
  std::smatch m;
  while(std::getline(input,line))
    if(std::regex_match(line,m,std::regex(R"(^!(\d+) = (.*))")))
    { int id=atoi(m[1].str().c_str()); meta[id]=m[2]; maxMeta=std::max(maxMeta,id);
      if(line.find("@"+entry+",")!=string::npos) kernelNode=id; }
  if(kernelNode<0) { p.error="AIR entry metadata absent"; return false; }
  auto fields=split(meta[kernelNode].substr(2,meta[kernelNode].size()-3));
  if(fields.size()<3) { p.error="Invalid AIR entry metadata"; return false; }
  int argNode=atoi(fields[2].c_str()+1);
  auto selectedArgs=split(meta[argNode].substr(2,meta[argNode].size()-3));
  std::set<int> used;
  std::map<string,string> builtins;
  const vector<string> keys={"air.thread_position_in_grid","air.vertex_id","air.instance_id","air.position","air.sample_id","air.primitive_id"};
  for(const string &ref:selectedArgs)
  {
    const auto &v=meta[atoi(ref.c_str()+1)]; int idx=atoi(v.c_str()+6);
    if(v.find("!\"air.buffer\"")!=string::npos && std::regex_search(v,m,std::regex(R"rx(air.location_index", i32 (\d+))rx"))) used.insert(atoi(m[1].str().c_str()));
    for(const auto &key:keys)
      if(v.find("!\""+key+"\"")!=string::npos && idx>=0 && size_t(idx)<argList.size())
      {
        auto percent=argList[idx].rfind('%');
        if(percent!=string::npos) builtins[key]=argList[idx].substr(percent);
        // IDs formerly marked unused now participate in invocation selection.
        string oldLine="!"+ref.substr(1)+" = "+v;
        string replaced=std::regex_replace(oldLine,std::regex(", !\"air.arg_unused\""),"");
        s.replace(s.find(oldLine),oldLine.size(),replaced);
      }
  }
  int slot=30; while(slot>=0 && used.count(slot)) slot--;
  if(slot<0) { p.error="All Metal buffer slots are occupied"; return false; }
  p.traceSlot=slot;
  string extra,extraTypes,extraNodes,newMetadata;
  auto parameter=[&](const string &ty,const string &name,const string &desc) {
    if(!argList.empty() || !extra.empty()) {extra+=", ";extraTypes+=", ";}
    extra+=ty+(name=="%rdc_trace" ? " nocapture noundef \"air-buffer-no-alias\" ":" ")+name;extraTypes+=ty;
    if(!selectedArgs.empty() || !extraNodes.empty()) extraNodes+=", ";
    int id=++maxMeta;extraNodes+="!"+std::to_string(id);
    newMetadata+="\n!"+std::to_string(id)+" = !{i32 "+std::to_string(argList.size())+", "+desc+"}";
    argList.push_back(ty+" "+name);
  };
  auto builtin=[&](const string &key,const string &ty,const string &msl,const string &name) {
    if(builtins[key].empty()) { builtins[key]=name;parameter(ty,name,"!\""+key+"\", !\"air.arg_type_name\", !\""+msl+"\", !\"air.arg_name\", !\"rdcInvocation\""); }
    return builtins[key];
  };
  string gid="%rdc_selected_gid",prologue;
  if(!graphics)
  {
    gid=builtin("air.thread_position_in_grid","<3 x i32>","uint3","%rdc_gid");
    // Scalar/uint2 grid IDs are legal. Add a separate uint3 builtin rather than mis-typing them.
    for(const auto &a:argList)
      if(a.find(gid)!=string::npos && a.find("<3 x i32>")==string::npos)
      {parameter("<3 x i32>","%rdc_fullgid","!\"air.thread_position_in_grid\", !\"air.arg_type_name\", !\"uint3\", !\"air.arg_name\", !\"rdcGlobalID\"");gid="%rdc_fullgid";break;}
  }
  else
  {
    string x,y,z,primitive="0";
    if(vertex)
    {x=builtin("air.vertex_id","i32","uint","%rdc_vid");y=builtin("air.instance_id","i32","uint","%rdc_iid");z="0";}
    else
    {
      string position=builtin("air.position","<4 x float>","float4","%rdc_pos");
      prologue+="  %rdc_px = extractelement <4 x float> "+position+", i32 0\n  %rdc_py = extractelement <4 x float> "+position+", i32 1\n  %rdc_x = fptoui float %rdc_px to i32\n  %rdc_y = fptoui float %rdc_py to i32\n";
      x="%rdc_x";y="%rdc_y";
      z=builtin("air.sample_id","i32","uint","%rdc_sample");
      primitive=builtin("air.primitive_id","i32","uint","%rdc_primitive");
    }
    prologue+="  %rdc_g0 = insertelement <3 x i32> zeroinitializer, i32 "+x+", i32 0\n  %rdc_g1 = insertelement <3 x i32> %rdc_g0, i32 "+y+", i32 1\n  %rdc_g2 = insertelement <3 x i32> %rdc_g1, i32 "+z+", i32 2\n  %rdc_chosen = call i1 @rdcSelect(i32 addrspace(1)* %rdc_trace, <3 x i32> %rdc_g2, i32 "+primitive+")\n  %rdc_selected_gid = select i1 %rdc_chosen, <3 x i32> %rdc_g2, <3 x i32> <i32 -1, i32 -1, i32 -1>\n";
  }
  parameter("i32 addrspace(1)*","%rdc_trace","!\"air.buffer\", !\"air.location_index\", i32 "+std::to_string(slot)+", i32 1, !\"air.read_write\", !\"air.address_space\", i32 1, !\"air.arg_type_size\", i32 4, !\"air.arg_type_align_size\", i32 4, !\"air.arg_type_name\", !\"uint\", !\"air.arg_name\", !\"rdcTrace\"");
  string argLine="!"+std::to_string(argNode)+" = "+meta[argNode];
  s.replace(s.find(argLine),argLine.size(),argLine.substr(0,argLine.size()-1)+extraNodes+"}");
  // Entry metadata contains the function pointer type. Preserve the return type and add parameters.
  string entryLine="!"+std::to_string(kernelNode)+" = "+meta[kernelNode];
  auto at=entryLine.find("* @"+entry),paren=entryLine.rfind(')',at);
  if(at==string::npos || paren==string::npos) { p.error="Unsupported AIR function type";return false; }
  string replacement=entryLine;replacement.insert(paren,extraTypes);s.replace(s.find(entryLine),entryLine.size(),replacement);
  start=s.find(header);end=s.find('\n',start);close=s.rfind(')',end);
  int implicit=0;
  for(const auto &a:argList) if(std::regex_search(a,m,std::regex(R"(%rdv(\d+)$)"))) implicit=std::max(implicit,atoi(m[1].str().c_str())+1);
  string next=s.substr(end+1,s.find('\n',end+1)-end-1);
  bool explicitLabel=next.find(':')!=string::npos;
  string entryLabel=explicitLabel ? "" : "\nrdv"+std::to_string(implicit)+":";
  // Retain structural attributes, remove original memory effects invalidated by trace writes.
  string attrs=s.substr(close+1,end-close-1);attrs=std::regex_replace(attrs,std::regex(R"(#[0-9]+|!dbg ![0-9]+)"),"");
  s.replace(close,end-close,")"+attrs+entryLabel+(explicitLabel ? "":"\n"+prologue));s.insert(close,extra);s+=newMetadata;
  if(explicitLabel) {auto label=s.find('\n',s.find('\n',s.find(header))+1);s.insert(label+1,prologue);}
  // Isolate the selected stage's named entry list from other entry points in this module.
  if(graphics)
  {
    const string selected=vertex ? "vertex":"fragment";
    for(const string &stage:{string("vertex"),string("fragment"),string("kernel"),string("object"),string("mesh")})
      s=std::regex_replace(s,std::regex("!air\\."+stage+" = [^\\n]*"),stage==selected ? "!air."+stage+" = !{!"+std::to_string(kernelNode)+"}":"");
  }
  const int gidCols=3;
  std::ostringstream output, disasm;
  std::istringstream lines(s);
  bool active = false;
  vector<string> phis;
  uint32_t serial = 0;
  while(std::getline(lines, line))
  {
    if(line.find(header) == 0)
    {
      active = true;
      output << line << "\n";
      continue;
    }
    if(active && line == "}")
      active = false;
    bool inst = active && line.find("  ") == 0 && trim(line).find(';') != 0;
    if(!inst)
    {
      output << line << "\n";
      continue;
    }
    string text = trim(line);
    if(text.find("@llvm.dbg.")!=string::npos) continue;
    if(text.find("%rdc_")!=string::npos) {output<<line<<"\n";continue;}
    if(text.find("musttail") != string::npos || text.find("switch ") == 0 ||
       text.find("invoke ") == 0 || text.find("landingpad ") != string::npos)
    {
      p.error = "Unsupported AIR control-flow form in GPU tracing";
      return false;
    }
    // Interprocedural bodies require propagation of the trace binding; don't silently skip them.
    if(text.find("call ") != string::npos)
    {
      auto a = text.find('@'), b = text.find('(', a);
      if(a == string::npos || b == string::npos)
      {
        p.error = "Indirect AIR function call cannot be traced";
        return false;
      }
      string called = text.substr(a + 1, b - a - 1);
      if(called.find("air.") != 0 && called.find("llvm.") != 0)
      {
        p.error = ("Non-inlined AIR function: " + called).c_str();
        return false;
      }
    }
    MetalDebugProgram::Instruction ins;
    ins.text = text.c_str();
    describe(text.substr(0,text.find(", !")), ins);
    p.instructions.push_back(ins);
    uint32_t id = uint32_t(p.instructions.size() - 1);
    disasm << id << ": " << text << "\n";
    std::ostringstream record;
    vector<string> words;
    string base = "%rdct" + std::to_string(serial++);
    for(uint32_t c = 0; c < ins.columns; c++)
    {
      string scalar = ins.floating ? (ins.bits == 16   ? "half"
                                      : ins.bits == 32 ? "float"
                                                       : "double")
                                   : "i" + std::to_string(ins.bits);
      string val = ins.name.c_str(), v = base + "c" + std::to_string(c);
      if(ins.columns > 1)
      {
        record << "  " << v << " = extractelement " << ins.type.c_str() << " " << val << ", i32 "
               << c << "\n";
        val = v;
      }
      // Observing an undef/poison vector lane must not introduce undefined stores into
      // an otherwise valid shader (e.g. a float3 expanded to float4 before its alpha is set).
      v += "f";
      record << "  " << v << " = freeze " << scalar << " " << val << "\n";
      val = v;
      if(ins.floating)
      {
        v += "b";
        record << "  " << v << " = bitcast " << scalar << " " << val << " to i" << ins.bits << "\n";
        val = v;
      }
      if(ins.bits < 32)
      {
        v += "z";
        record << "  " << v << " = zext i" << ins.bits << " " << val << " to i32\n";
        val = v;
      }
      if(ins.bits > 32)
      {
        record << "  " << v << "lo = trunc i64 " << val << " to i32\n  " << v << "hi64 = lshr i64 "
               << val << ", 32\n  " << v << "hi = trunc i64 " << v << "hi64 to i32\n";
        words.push_back(v + "lo");
        val = v + "hi";
      }
      words.push_back(val);
    }
    string global = gid;
    if(gidCols < 3)
    {
      for(int c = 0; c < 3; c++)
      {
        string val = "0";
        if(c < gidCols)
        {
          val = base + "gid" + std::to_string(c);
          if(gidCols == 1)
            val = gid;
          else
            record << "  " << val << " = extractelement <" << gidCols << " x i32> " << gid
                   << ", i32 " << c << "\n";
        }
        record << "  " << base << "g" << c << " = insertelement <3 x i32> "
               << (c == 0 ? "zeroinitializer" : base + "g" + std::to_string(c - 1)) << ", i32 "
               << val << ", i32 " << c << "\n";
      }
      global = base + "g2";
    }
    record << "  call void @rdcRecord(i32 addrspace(1)* %rdc_trace, <3 x i32> " << global
           << ", i32 " << id;
    for(int w = 0; w < 16; w++)
      record << ", i32 " << (size_t(w) < words.size() ? words[w] : "0");
    record << ")\n";
    if(text.find(" = phi ") != string::npos)
    {
      output << line << "\n";
      phis.push_back(record.str());
      continue;
    }
    for(const string &phi : phis)
      output << phi;
    phis.clear();
    bool terminator = text.find("br ") == 0 || text.find("ret ") == 0 || text == "unreachable";
    if(terminator)
      output << record.str() << line << "\n";
    else
      output << line << "\n" << record.str();
  }
  p.disassembly = disasm.str().c_str();
  sourceInfo(p,s,rdcstr());
  string instrumented=output.str()+helper()+(graphics ? selectHelper():"");
  instrumented=std::regex_replace(instrumented,std::regex(R"(,? !dbg ![0-9]+)"),"");
  p.instrumentedIR = instrumented.c_str();
  return !p.instructions.empty();
}
}    // namespace

MetalDebugProgram *MetalPrepareDebugShader(const bytebuf &library, const rdcstr &source,
                                           const rdcstr &entry, ResourceId shader, ShaderStage stage)
{
  auto p = new MetalDebugProgram;
  p->reflection.resourceId = shader;
  p->reflection.entryPoint = entry;
  p->reflection.stage = stage;
  archiveSources(*p,library);
  p->reflection.debugInfo.debuggable = false;
  p->reflection.debugInfo.entrySourceName = entry;
  p->compiler = compiler();
  Temp temp;
  if(p->compiler.empty() || temp.dir.empty())
    p->error = "Apple Metal compiler toolchain is required for AIR instruction debugging";
  else
  {
    rdcstr input = temp.dir + "/input.bc", ir = temp.dir + "/input.ll";
    if(!source.empty())
    {
      input = temp.dir + "/input.metal";
      FileIO::WriteAll(input, source);
      run(*p, "-S -emit-llvm -O1 -gline-tables-only -frecord-sources -x metal " + quote(input) + " -o " + quote(ir));
    }
    else
    {
      // Libraries can contain multiple AIR modules. Validate the wrapper bounds before decoding;
      // only select a module that actually defines this entry, not the first BC magic in the file.
      for(size_t i = 0; i + 20 <= library.size(); i++)
      {
        uint32_t head[5];
        memcpy(head, library.data() + i, 20);
        if(head[0] != 0x0b17c0de || head[2] < 20 || head[2] > library.size() - i ||
           head[3] > library.size() - i - head[2])
          continue;
        FileIO::WriteAll(input, library.data() + i + head[2], head[3]);
        if(!run(*p, "-S -emit-llvm -x ir " + quote(input) + " -o " + quote(ir)))
          continue;
        rdcstr decoded;
        FileIO::ReadAll(ir, decoded);
        if(decoded.contains(" @" + entry + "("))
          break;
        FileIO::Delete(ir);
      }
    }
    rdcstr text;
    if(!FileIO::ReadAll(ir, text))
    {
      if(p->error.empty())
        p->error = "No compatible AIR module or captured source for this kernel";
    }
    else
    {
      // clang overrides the input triple when disassembling. Restore the module's AIR metadata
      // version when assembling the instrumentation, including older saved captures.
      string t = text.c_str();
      std::smatch m;
      string target = "air64_v28-apple-macosx26.0.0";
      if(std::regex_search(t, m, std::regex(R"(!air.version = !\{!(\d+)\})")))
      {
        string version = "!" + m[1].str() + " = !\\{i32 ([0-9]+), i32 ([0-9]+), i32 ([0-9]+)\\}";
        if(std::regex_search(t, m, std::regex(version)))
          target = "air64_v" + m[1].str() + m[2].str() + "-apple-macosx26.0.0";
      }
      p->target = target.c_str();
      p->error.clear();
      p->disassembly=text;
      if(instrument(*p, t, entry.c_str()) && MetalCompileDebugShader(*p))
        p->reflection.debugInfo.debuggable = true;
      else if(p->error.empty())
        p->error = "AIR kernel instrumentation was rejected";
    }
  }
  if(p->reflection.debugInfo.files.empty() && !source.empty()) sourceInfo(*p,"",source);
  p->reflection.debugInfo.debugStatus = p->error;
  return p;
}
bool MetalCompileDebugShader(MetalDebugProgram &p)
{
  if(!p.library.empty())
    return true;
  Temp temp;
  if(temp.dir.empty())
    return false;
  rdcstr ir = temp.dir + "/trace.ll", air = temp.dir + "/trace.air",
         lib = temp.dir + "/trace.metallib";
  FileIO::WriteAll(ir, p.instrumentedIR);
  const rdcstr dump=Process::GetEnvVariable("RENDERDOC_METAL_DEBUG_DUMP");
  if(!dump.empty()) FileIO::WriteAll(dump,p.instrumentedIR);
  if(!run(p, string(p.vertexStride ? "-O1 " : "") + "-c -x ir -target " + string(p.target.c_str()) + " " + quote(ir) + " -o " + quote(air)))
    return false;
  rdcstr linker = p.compiler.substr(0, p.compiler.find_last_of("/")) + "/metallib";
  Process::ProcessResult result = {};
  Process::LaunchProcess(linker, "", (quote(air) + " -o " + quote(lib)).c_str(), true, &result);
  if(result.retCode != 0 || !FileIO::ReadAll(lib, p.library))
  {
    p.error = "Metal trace linker: " + result.strStderror;
    return false;
  }
  return true;
}

// Vertex capture executes the original AIR on Metal. Store tightly packed outputs at each
// return, using the original vertex/instance IDs (including draw base offsets) as the address.
MetalDebugProgram *MetalPrepareVertexCapture(const bytebuf &library, const rdcstr &source,
                                             const rdcstr &entryName, ResourceId shader)
{
  auto p = new MetalDebugProgram;
  p->reflection.resourceId = shader; p->reflection.stage = ShaderStage::Vertex;
  p->reflection.entryPoint = entryName; p->reflection.debugInfo.debuggable = false;
  p->reflection.debugInfo.debugStatus = "Vertex instruction debugging is not implemented";
  p->compiler = compiler();
  Temp temp;
  if(p->compiler.empty() || temp.dir.empty())
  { p->error = "Apple Metal compiler is required for vertex output capture"; return p; }
  const string entry = entryName.c_str(), marker = " @" + entry + "(";
  rdcstr input = temp.dir + "/vertex.bc", ir = temp.dir + "/vertex.ll", decoded;
  if(!source.empty())
  {
    input = temp.dir + "/vertex.metal"; FileIO::WriteAll(input, source);
    run(*p, "-S -emit-llvm -O1 -x metal " + quote(input) + " -o " + quote(ir));
    FileIO::ReadAll(ir, decoded);
  }
  else
  {
    for(size_t i = 0; i + 20 <= library.size(); i++)
    {
      uint32_t h[5]; memcpy(h, library.data() + i, 20);
      if(h[0] != 0x0b17c0de || h[2] < 20 || h[2] > library.size() - i ||
         h[3] > library.size() - i - h[2]) continue;
      FileIO::WriteAll(input, library.data() + i + h[2], h[3]);
      if(!run(*p, "-S -emit-llvm -x ir " + quote(input) + " -o " + quote(ir))) continue;
      FileIO::ReadAll(ir, decoded);
      if(decoded.contains(marker.c_str())) break;
      decoded.clear();
    }
  }
  if(decoded.empty()) { p->error = "No AIR module for this vertex entry"; return p; }
  p->disassembly = decoded;
  string s = decoded.c_str();
  std::smatch m;
  p->target = "air64_v28-apple-macosx26.0.0";
  if(std::regex_search(s, m, std::regex(R"(!air.version = !\{!(\d+)\})")))
  {
    string pat = "!" + m[1].str() + " = !\\{i32 ([0-9]+), i32 ([0-9]+), i32 ([0-9]+)\\}";
    if(std::regex_search(s, m, std::regex(pat)))
      p->target = ("air64_v" + m[1].str() + m[2].str() + "-apple-macosx26.0.0").c_str();
  }
  s = std::regex_replace(s, std::regex(R"(%([0-9]+))"), "%rdv$1");
  s = std::regex_replace(s, std::regex(R"((^|\n)([0-9]+):)"), "$1rdv$2:");
  size_t pos = s.find(marker), start = s.rfind("define ", pos), end = s.find('\n', pos);
  if(pos == string::npos || start == string::npos) { p->error = "Vertex AIR definition absent"; return p; }
  string returnType = trim(s.substr(start + 7, pos - start - 7));
  // AIR vertex returns are normally packed structs. A direct float4 [[position]] is valid too.
  vector<string> fields;
  if(returnType.substr(0,2) == "<{") fields = split(returnType.substr(2, returnType.size()-4));
  else if(returnType[0] == '{') fields = split(returnType.substr(1, returnType.size()-2));
  else fields = {returnType};
  size_t open = pos + marker.size() - 1, close = s.rfind(')', end);
  auto args = split(s.substr(open + 1, close - open - 1));
  int implicitEntry = 0;
  for(const auto &arg : args)
    if(std::regex_search(arg,m,std::regex(R"(%rdv(\d+)$)")))
      implicitEntry=std::max(implicitEntry,atoi(m[1].str().c_str())+1);
  std::map<int, string> meta;
  std::istringstream lines(s); string line; int maxMeta = 0, entryNode = -1;
  while(std::getline(lines, line))
    if(std::regex_match(line, m, std::regex(R"(^!(\d+) = (.*))")))
    {
      int id = atoi(m[1].str().c_str()); meta[id] = m[2]; maxMeta = std::max(maxMeta, id);
      if(line.find("@" + entry + ",") != string::npos) entryNode = id;
    }
  if(entryNode < 0) { p->error = "Vertex AIR metadata absent"; return p; }
  auto nodes = split(meta[entryNode].substr(2, meta[entryNode].size()-3));
  if(nodes.size() < 3) { p->error = "Invalid vertex AIR metadata"; return p; }
  auto refs = [&](const string &ref) { const auto &v = meta[atoi(ref.c_str()+1)]; return split(v.substr(2,v.size()-3)); };
  auto text = [&](const string &v, const char *key) -> string {
    std::smatch match;
    if(std::regex_search(v, match, std::regex(string("!\"") + key + "\", !\"([^\"]*)\""))) return match[1];
    return "";
  };
  auto signature = [&](const string &v) {
    SigParameter sig; string name = text(v, "air.arg_name"), t = text(v, "air.arg_type_name");
    sig.varName = name.c_str(); sig.compCount = 1; sig.varType = VarType::Float;
    if(!t.empty() && t.back() >= '2' && t.back() <= '4') sig.compCount = t.back()-'0';
    if(t.find("uint") == 0 || t.find("ushort") == 0 || t.find("uchar") == 0 || t == "bool") sig.varType = VarType::UInt;
    else if(t.find("int") == 0 || t.find("short") == 0 || t.find("char") == 0) sig.varType = VarType::SInt;
    sig.regChannelMask = sig.channelUsedMask = (1U << sig.compCount) - 1;
    if(v.find("!\"air.position\"") != string::npos) sig.systemValue = ShaderBuiltin::Position;
    return sig;
  };
  auto outputs = refs(nodes[1]);
  if(outputs.size() != fields.size()) { p->error = "Unsupported aggregate vertex output"; return p; }
  vector<uint32_t> order;
  for(uint32_t i = 0; i < outputs.size(); i++)
    if(meta[atoi(outputs[i].c_str()+1)].find("!\"air.position\"") != string::npos) order.push_back(i);
  if(order.empty()) { p->error = "Vertex position output absent"; return p; }
  for(uint32_t i = 0; i < outputs.size(); i++) if(i != order[0]) order.push_back(i);
  for(uint32_t i : order)
  {
    auto sig = signature(meta[atoi(outputs[i].c_str()+1)]); sig.regIndex = (uint32_t)p->reflection.outputSignature.size();
    if(type(fields[i]) != trim(fields[i])) { p->error = "Unsupported vertex output type"; return p; }
    p->reflection.outputSignature.push_back(sig); p->vertexStride += sig.compCount * 4;
  }
  std::set<uint32_t> used; string vertexID, instanceID;
  auto inputRefs = refs(nodes[2]);
  for(const auto &ref : inputRefs)
  {
    const auto &v = meta[atoi(ref.c_str()+1)];
    int arg = atoi(v.c_str()+6);
    string name = arg >= 0 && size_t(arg) < args.size() ? args[arg].substr(args[arg].rfind('%')) : "";
    if(v.find("!\"air.vertex_id\"") != string::npos) vertexID = name;
    if(v.find("!\"air.instance_id\"") != string::npos) instanceID = name;
    if(v.find("!\"air.buffer\"") != string::npos && std::regex_search(v,m,std::regex(R"rx(air.location_index", i32 (\d+))rx")))
      used.insert(atoi(m[1].str().c_str()));
    // Re-running a vertex shader must not repeat writes to captured application resources.
    if(v.find("!\"air.read_write\"") != string::npos || v.find("!\"air.write\"") != string::npos)
    { p->error = "Vertex shaders writing application resources need isolated replay bindings"; return p; }
    if(v.find("!\"air.vertex_input\"") != string::npos)
    {
      auto sig = signature(v);
      if(std::regex_search(v,m,std::regex(R"rx(air.location_index", i32 (\d+))rx"))) sig.regIndex = atoi(m[1].str().c_str());
      p->reflection.inputSignature.push_back(sig);
    }
  }
  // An ID that was unused by the original entry is now used to address the capture buffer.
  for(const auto &ref : inputRefs)
  {
    int id = atoi(ref.c_str()+1);
    const auto &v = meta[id];
    if(v.find("!\"air.vertex_id\"") == string::npos && v.find("!\"air.instance_id\"") == string::npos) continue;
    string oldLine = "!" + std::to_string(id) + " = " + v;
    string newLine = std::regex_replace(oldLine,std::regex(", !\"air.arg_unused\""),"");
    s.replace(s.find(oldLine),oldLine.size(),newLine);
  }
  int slot = 30; while(slot >= 0 && used.count(slot)) slot--;
  if(slot < 0) { p->error = "No free vertex buffer slot for outputs"; return p; }
  p->traceSlot = slot;
  string extra, extraTypes, extraNodes, newMetadata;
  auto parameter = [&](string ty, string name, string desc) {
    if(!args.empty() || !extra.empty()) { extra += ", "; extraTypes += ", "; }
    extra += ty + (name == "%rdc_out" ? " nocapture noundef \"air-buffer-no-alias\" " : " ") + name; extraTypes += ty;
    int id = ++maxMeta;
    if(!inputRefs.empty() || !extraNodes.empty()) extraNodes += ", ";
    extraNodes += "!" + std::to_string(id);
    newMetadata += "\n!" + std::to_string(id) + " = !{i32 " + std::to_string(args.size()) + ", " + desc + "}";
    args.push_back(ty + " " + name);
  };
  if(vertexID.empty()) { vertexID = "%rdc_vid"; parameter("i32",vertexID,"!\"air.vertex_id\", !\"air.arg_type_name\", !\"uint\", !\"air.arg_name\", !\"rdcVID\""); }
  if(instanceID.empty()) { instanceID = "%rdc_iid"; parameter("i32",instanceID,"!\"air.instance_id\", !\"air.arg_type_name\", !\"uint\", !\"air.arg_name\", !\"rdcIID\""); }
  parameter("i32 addrspace(1)*", "%rdc_out", "!\"air.buffer\", !\"air.location_index\", i32 " + std::to_string(slot) +
            ", i32 1, !\"air.read_write\", !\"air.address_space\", i32 1, !\"air.arg_type_size\", i32 4, !\"air.arg_type_align_size\", i32 4, !\"air.arg_type_name\", !\"uint\", !\"air.arg_name\", !\"rdcOutput\"");
  string argLine = "!" + nodes[2].substr(1) + " = " + meta[atoi(nodes[2].c_str()+1)];
  s.replace(s.find(argLine),argLine.size(),argLine.substr(0,argLine.size()-1)+extraNodes+"}");
  // Change the selected entry's metadata function type, leaving other entry points untouched.
  string entryLine = "!" + std::to_string(entryNode) + " = " + meta[entryNode];
  string newEntryLine = entryLine;
  newEntryLine.insert(newEntryLine.find(")* @" + entry),extraTypes);
  newEntryLine.replace(newEntryLine.find(returnType),returnType.size(),"void");
  const string oldOutput = ", " + nodes[1] + ",";
  int emptyOutput = ++maxMeta;
  newEntryLine.replace(newEntryLine.find(oldOutput),oldOutput.size(),", !"+std::to_string(emptyOutput)+",");
  newMetadata += "\n!"+std::to_string(emptyOutput)+" = !{}";
  s.replace(s.find(entryLine),entryLine.size(),newEntryLine);
  pos = s.find(marker); start = s.rfind("define ",pos); end = s.find('\n',pos); close = s.rfind(')',end);
  // Remove the original readnone/readonly function attributes; appended output stores are side effects.
  string entryAttributes;
  const string originalTail = s.substr(close+1,end-close-1);
  if(std::regex_search(originalTail,m,std::regex(R"(#(\d+))")))
  {
    const string attributeStart = "attributes #"+m[1].str()+" = {";
    size_t attributePos = s.find(attributeStart);
    if(attributePos != string::npos)
    {
      size_t attributeEnd = s.find('}',attributePos);
      entryAttributes = s.substr(attributePos+attributeStart.size(),attributeEnd-attributePos-attributeStart.size());
      entryAttributes = std::regex_replace(entryAttributes,std::regex(R"(\b(readnone|readonly|writeonly|argmemonly|inaccessiblememonly|inaccessiblemem_or_argmemonly)\b)"),"");
    }
  }
  string first = s.substr(start,close-start+1) + " " + entryAttributes + " {";
  first.insert(close-start,extra);
  first.replace(first.find(returnType),returnType.size(),"void");
  const string firstBodyLine=s.substr(end+1,s.find('\n',end+1)-end-1);
  if(firstBodyLine.find(':')==string::npos) first += "\nrdv"+std::to_string(implicitEntry)+":";
  s.replace(start,end-start,first);
  size_t bodyEnd = s.find("\n}",start);
  string body = s.substr(start,bodyEnd-start);
  std::istringstream bodyLines(body); std::ostringstream instrumented; uint32_t serial = 0;
  while(std::getline(bodyLines,line))
  {
    string l = trim(line), retPrefix = "ret " + returnType + " ";
    if(l.find(retPrefix) == 0)
    {
      string value = l.substr(retPrefix.size());
      // Ignore optional return metadata, keeping aggregate constants intact.
      if(value[0] == '%') value = value.substr(0,value.find(','));
      string tag = "%rdc" + std::to_string(serial++) + "_";
      auto emit = [&](const string &name, const string &expr) { instrumented << "  " << tag << name << " = " << expr << "\n"; };
      for(int i = 0; i < 4; i++)
      { emit("hptr"+std::to_string(i),"getelementptr i32, i32 addrspace(1)* %rdc_out, i32 " + std::to_string(i));
        emit("h"+std::to_string(i),"load i32, i32 addrspace(1)* "+tag+"hptr"+std::to_string(i)); }
      emit("v","sub i32 "+vertexID+", "+tag+"h0");
      emit("i","sub i32 "+instanceID+", "+tag+"h1");
      emit("validV","icmp ult i32 "+tag+"v, "+tag+"h2");
      emit("validI","icmp ult i32 "+tag+"i, "+tag+"h3");
      emit("valid","and i1 "+tag+"validV, "+tag+"validI");
      const string label="rdc"+std::to_string(serial)+"_";
      instrumented << "  br i1 " << tag << "valid, label %" << label << "write, label %" << label << "end\n" << label << "write:\n";
      emit("iv","mul i32 "+tag+"i, "+tag+"h2"); emit("record","add i32 "+tag+"iv, "+tag+"v");
      emit("word","mul i32 "+tag+"record, "+std::to_string(p->vertexStride/4));
      emit("base","add i32 "+tag+"word, 4");
      uint32_t word = 0;
      for(uint32_t index : order)
      {
        string field = "f"+std::to_string(index), ty = fields[index];
        string vector = value;
        if(fields.size() > 1 || returnType.substr(0,2)=="<{" || returnType[0]=='{')
        { emit(field,"extractvalue "+returnType+" "+value+", "+std::to_string(index)); vector=tag+field; }
        auto sig = signature(meta[atoi(outputs[index].c_str()+1)]);
        string scalar = ty; if(ty[0]=='<') scalar = type(ty.substr(ty.find('x')+1));
        for(uint32_t c = 0; c < sig.compCount; c++,word++)
        {
          string n = "w"+std::to_string(word), val = vector;
          if(sig.compCount > 1) { emit(n,"extractelement "+ty+" "+vector+", i32 "+std::to_string(c)); val=tag+n; }
          if(scalar == "half") { emit(n+"ext","fpext half "+val+" to float"); val=tag+n+"ext"; scalar="half"; }
          else if(scalar != "float")
          {
            if(scalar != "i32") { emit(n+"ext",string(sig.varType==VarType::SInt?"sext ":"zext ")+scalar+" "+val+" to i32"); val=tag+n+"ext"; }
            emit(n+"cast","bitcast i32 "+val+" to float"); val=tag+n+"cast";
          }
          emit(n+"off","add i32 "+tag+"base, "+std::to_string(word));
          emit(n+"ptr","getelementptr i32, i32 addrspace(1)* %rdc_out, i32 "+tag+n+"off");
          emit(n+"bits","bitcast float "+val+" to i32");
          instrumented << "  store i32 " << tag << n << "bits, i32 addrspace(1)* " << tag << n << "ptr, align 4\n";
        }
      }
      instrumented << "  br label %" << label << "end\n" << label << "end:\n";
    }
    if(l.find(retPrefix) == 0) line = "  ret void";
    instrumented << line << '\n';
  }
  s.replace(start,bodyEnd-start,instrumented.str());
  // A replay library contains only this entry. Other stage metadata in Unity's multi-entry
  // AIR modules must not retain linkage to the original vertex/fragment interface.
  s = std::regex_replace(s,std::regex(R"(!air\.vertex = !\{[^\n]*\})"),"!air.vertex = !{!"+std::to_string(entryNode)+"}");
  s = std::regex_replace(s,std::regex(R"(!air\.(fragment|kernel|object|mesh) = !\{[^\n]*\}\n)"),"");
  p->instrumentedIR = (s+newMetadata+"\n").c_str(); p->error.clear();
  return p;
}

// Build a companion library from the captured MSL/options. The application keeps its native
// pipeline; this library and its full symbols are retained in the RDC for source debugging.
bool MetalBuildShaderSymbols(const rdcstr &source,const rdcstr &flags,const rdcstr &filename,
                              bytebuf &binary,rdcstr &error)
{
  MetalDebugProgram program;program.compiler=compiler();Temp temp;
  if(source.empty() || program.compiler.empty() || temp.dir.empty())
  {error="Captured MSL and the Apple Metal toolchain are required";return false;}
  rdcstr input=temp.dir+"/"+filename,air=temp.dir+"/symbols.air",lib=temp.dir+"/symbols.metallib";
  if(!FileIO::WriteAll(input,source)) {error="Cannot write MSL for debug compilation";return false;}
  if(!run(program,"-c -O1 -g -frecord-sources -x metal "+string(flags.c_str())+quote(input)+" -o "+quote(air)))
  {error=program.error;return false;}
  rdcstr linker=program.compiler.substr(0,program.compiler.find_last_of("/"))+"/metallib";
  Process::ProcessResult result={};
  Process::LaunchProcess(linker,"",(quote(air)+" -o "+quote(lib)).c_str(),true,&result);
  if(result.retCode || !FileIO::ReadAll(lib,binary)) {error="Metal symbol linker: "+result.strStderror;return false;}
  error.clear();return true;
}
