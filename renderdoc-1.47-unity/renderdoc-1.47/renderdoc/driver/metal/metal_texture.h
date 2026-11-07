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

#include "metal_common.h"
#include "metal_manager.h"
bool MetalTextureLayout(MTL::Texture *texture, MetalInitialContents &initial);
bool ReadMetalTexture(MTL::Device *device, MTL::CommandQueue *queue, MTL::Texture *texture, MetalInitialContents &initial);
bool ApplyMetalTexture(MTL::Device *device, MTL::CommandQueue *queue, MTL::Texture *texture, const MetalInitialContents &initial);

class WrappedMTLTexture : public WrappedMTLObject
{
public:
  WrappedMTLTexture(MTL::Texture *realMTLTexture, ResourceId objId,
                    WrappedMTLDevice *wrappedMTLDevice);

  DECLARE_FUNCTION_SERIALISED(void, replaceRegion, MTL::Region region, NS::UInteger level,
      NS::UInteger slice, const void *bytes, NS::UInteger rowPitch, NS::UInteger imagePitch);

  WrappedMTLTexture *m_ParentTexture = NULL;
  DECLARE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLTexture *, newTextureView,
      MTL::PixelFormat format, MTL::TextureType type, NS::Range levels, NS::Range slices,
      uint32_t swizzle, uint32_t variant);

  enum
  {
    TypeEnum = eResTexture
  };

private:
};
