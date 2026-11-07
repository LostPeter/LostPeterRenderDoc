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

#pragma once
#include <string>
#include <vector>
#include "metal_common.h"

// AIR instruction tracing executes the whole dispatch on Metal. Only the selected invocation
// writes the trace; other lanes still participate in barriers, SIMD operations and memory access.
struct MetalDebugProgram
{
  struct Instruction
  {
    rdcstr text, name, type;
    uint32_t columns = 0, bits = 0;
    bool floating = false;
    LineColumnInfo location;
  };
  ShaderReflection reflection;
  rdcstr disassembly, instrumentedIR, compiler, target, error;
  std::vector<Instruction> instructions;
  bytebuf library;
  uint32_t traceSlot = 30;
  uint32_t vertexStride = 0;
};
MetalDebugProgram *MetalPrepareDebugShader(const bytebuf &library, const rdcstr &source,
                                           const rdcstr &entry, ResourceId shader, ShaderStage stage = ShaderStage::Compute);
bool MetalCompileDebugShader(MetalDebugProgram &program);
MetalDebugProgram *MetalPrepareVertexCapture(const bytebuf &library, const rdcstr &source,
                                             const rdcstr &entry, ResourceId shader);
struct MetalTraceDebugger : ShaderDebugger
{
  rdcarray<ShaderDebugState> states;
  size_t cursor = 0;
};
