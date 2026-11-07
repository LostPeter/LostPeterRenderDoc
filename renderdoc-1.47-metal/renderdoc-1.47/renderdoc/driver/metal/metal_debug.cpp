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
  size_t start = 0;
  for(size_t i = 0; i < s.size(); i++)
  {
    if(s[i] == '(' || s[i] == '<' || s[i] == '{' || s[i] == '[')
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
bool instrument(MetalDebugProgram &p, string s, const string &entry)
{
  // Rename implicit numeric SSA and blocks before adding kernel parameters. LLVM's sequential
  // numbering otherwise changes the implicit entry label and all subsequent register IDs.
  s = std::regex_replace(s, std::regex(R"(%([0-9]+))"), "%rdv$1");
  s = std::regex_replace(s, std::regex(R"((^|\n)([0-9]+):)"), "$1rdv$2:");
  string header = "define void @" + entry + "(";
  size_t start = s.find(header);
  if(start == string::npos)
  {
    p.error = "Kernel AIR entry not found";
    return false;
  }
  size_t open = start + header.size() - 1, end = s.find('\n', open), close = s.rfind(')', end);
  if(close == string::npos)
    return false;
  string args = s.substr(open + 1, close - open - 1);
  auto argList = split(args);
  // Resolve the actual metadata node for this kernel, not another function in a multi-kernel library.
  std::map<int, string> meta;
  std::istringstream input(s);
  string line;
  int maxMeta = 0, kernelNode = -1, argNode = -1;
  std::regex node(R"(^!(\d+) = (.*))");
  std::smatch m;
  while(std::getline(input, line))
    if(std::regex_match(line, m, node))
    {
      int id = atoi(m[1].str().c_str());
      meta[id] = m[2];
      maxMeta = std::max(maxMeta, id);
      if(line.find("@" + entry + ",") != string::npos)
        kernelNode = id;
    }
  if(kernelNode < 0)
  {
    p.error = "Metal kernel argument metadata is absent";
    return false;
  }
  auto kernelFields = split(meta[kernelNode].substr(2, meta[kernelNode].size() - 3));
  if(kernelFields.size() < 3 || kernelFields[2][0] != '!')
    return false;
  argNode = atoi(kernelFields[2].c_str() + 1);
  std::set<int> used;
  string gid;
  int gidCols = 3;
  auto selectedArgs = split(meta[argNode].substr(2, meta[argNode].size() - 3));
  for(const string &argRef : selectedArgs)
  {
    if(argRef.empty() || argRef[0] != '!')
      continue;
    const string &v = meta[atoi(argRef.c_str() + 1)];
    if(v.find("!\"air.buffer\"") != string::npos &&
       std::regex_search(v, m, std::regex(R"rx(air.location_index", i32 (\d+))rx")))
      used.insert(atoi(m[1].str().c_str()));
    if(v.find("!\"air.thread_position_in_grid\"") != string::npos)
    {
      int idx = atoi(v.c_str() + 6);
      if(idx >= 0 && size_t(idx) < argList.size())
      {
        auto pos = argList[idx].rfind('%');
        if(pos != string::npos)
        {
          gid = argList[idx].substr(pos);
          string t = type(argList[idx]);
          if(std::regex_search(t, m, std::regex(R"(<\s*(\d+)\s+x)")))
            gidCols = atoi(m[1].str().c_str());
          else
            gidCols = 1;
        }
      }
    }
  }
  int slot = 30;
  while(slot >= 0 && used.count(slot))
    slot--;
  if(slot < 0)
  {
    p.error = "All Metal buffer slots are occupied";
    return false;
  }
  p.traceSlot = slot;
  int traceMeta = ++maxMeta, gidMeta = ++maxMeta;
  string extra = ", i32 addrspace(1)* %rdc_trace";
  string extraTypes = ", i32 addrspace(1)*";
  string extraNodes = ", !" + std::to_string(traceMeta);
  string newMetadata = "\n!" + std::to_string(traceMeta) + " = !{i32 " +
                       std::to_string(argList.size()) +
                       ", !\"air.buffer\", !\"air.location_index\", i32 " + std::to_string(slot) +
                       ", i32 1, !\"air.read_write\", !\"air.address_space\", i32 1, "
                       "!\"air.arg_type_size\", i32 4, !\"air.arg_type_align_size\", i32 4, "
                       "!\"air.arg_type_name\", !\"uint\", !\"air.arg_name\", !\"rdcTrace\"}\n";
  if(gid.empty() || gidCols != 3)
  {
    gid = "%rdc_gid";
    gidCols = 3;
    extra += ", <3 x i32> %rdc_gid";
    extraTypes += ", <3 x i32>";
    extraNodes += ", !" + std::to_string(gidMeta);
    newMetadata += "!" + std::to_string(gidMeta) + " = !{i32 " + std::to_string(argList.size() + 1) +
                   ", !\"air.thread_position_in_grid\", !\"air.arg_type_name\", !\"uint3\", "
                   "!\"air.arg_name\", !\"rdcGlobalID\"}\n";
  }
  string argLine = "!" + std::to_string(argNode) + " = " + meta[argNode];
  string newArgLine = argLine.substr(0, argLine.size() - 1) + extraNodes + "}";
  s.replace(s.find(argLine), argLine.size(), newArgLine);
  // Replace the entry's function type in metadata too. Address-space parentheses are balanced
  // within this one-line function pointer type emitted by the compiler.
  std::regex fnType("void \\([^\\n]*\\)\\* @" + entry + "(?=,|\\))");
  if(std::regex_search(s, m, fnType))
  {
    string old = m[0], replacement = old;
    auto last = replacement.rfind(")*");
    replacement.insert(last, extraTypes);
    s.replace(m.position(), m.length(), replacement);
  }
  start = s.find(header);
  open = start + header.size() - 1;
  end = s.find('\n', open);
  close = s.rfind(')', end);
  string first = s.substr(start, end - start);
  string next = s.substr(end + 1, s.find('\n', end + 1) - end - 1);
  string entryLabel;
  if(next.find(':') == string::npos)
  {
    int highest = -1;
    for(const string &a : argList)
      if(std::regex_search(a, m, std::regex(R"(%rdv(\d+)$)")))
        highest = std::max(highest, atoi(m[1].str().c_str()));
    entryLabel = "\nrdv" + std::to_string(highest + 1) + ":";
  }
  // Dropping entry memory attributes prevents the added trace stores violating readnone/readonly.
  s.replace(close, end - close, ") {" + entryLabel);
  s.insert(close, extra);
  s += newMetadata;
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
    describe(text, ins);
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
  p.instrumentedIR = (output.str() + helper()).c_str();
  return !p.instructions.empty();
}
}    // namespace

MetalDebugProgram *MetalPrepareDebugShader(const bytebuf &library, const rdcstr &source,
                                           const rdcstr &entry, ResourceId shader)
{
  auto p = new MetalDebugProgram;
  p->reflection.resourceId = shader;
  p->reflection.entryPoint = entry;
  p->reflection.stage = ShaderStage::Compute;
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
      run(*p, "-S -emit-llvm -O1 -x metal " + quote(input) + " -o " + quote(ir));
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
        if(decoded.contains("define void @" + entry + "("))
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
      if(instrument(*p, t, entry.c_str()) && MetalCompileDebugShader(*p))
        p->reflection.debugInfo.debuggable = true;
      else if(p->error.empty())
        p->error = "AIR kernel instrumentation was rejected";
    }
  }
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
  if(!run(p, "-c -x ir -target " + string(p.target.c_str()) + " " + quote(ir) + " -o " + quote(air)))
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
