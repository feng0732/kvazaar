/* The copyright in this software is being made available under the BSD
 * License, included below. This software may be subject to other third party
 * and contributor rights, including patent rights, and no such rights are
 * granted under this license.
 *
 * Copyright (c) 2010-2026, ITU/ISO/IEC
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 *  * Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 *  * Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 *  * Neither the name of the ITU/ISO/IEC nor the names of its contributors may
 *    be used to endorse or promote products derived from this software without
 *    specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

/** \file     TComYuv.cpp
    \brief    general YUV buffer class
    \todo     this should be merged with TComPicYuv
*/

#include <stdlib.h>
#include <memory.h>
#include <assert.h>
#include <math.h>

#include "CommonDef.h"
#include "TComYuv.h"
#include "TComInterpolationFilter.h"

// Hand-tuned NEON kernels for the addAvg and addClip block ops.
// Profile (commit 8d55e569 in MVHEVC444 / commit f1e9060 in RAWndHouser)
// showed addAvg (3.3% of HM self-time) and addClip (1.5%) are FULLY scalar
// in the auto-vectorizer's output — zero NEON instructions emitted, even
// with __restrict__ hints, because ClipBD<rightShift<...>> templates have
// branches the auto-vec can't unroll.  Hand-NEON for these is genuine
// opportunity (unlike the interpolation filters where auto-vec already
// covers it).  Falls back to scalar when (a) not on arm64, or (b) width
// not a multiple of 8 (rare; HEVC TU sizes are 4/8/16/32 — only the
// width=4 chroma case takes the scalar path).
#if (defined __ARM_NEON || defined __aarch64__) && HM_ENABLE_NEON
#include <arm_neon.h>
#define TCOM_YUV_HAVE_NEON 1
#else
#define TCOM_YUV_HAVE_NEON 0
#endif

//! \ingroup TLibCommon
//! \{

TComYuv::TComYuv()
{
  for(Int comp=0; comp<MAX_NUM_COMPONENT; comp++)
  {
    m_apiBuf[comp] = NULL;
  }
}

TComYuv::~TComYuv()
{
  destroy();
}

Void TComYuv::create( UInt iWidth, UInt iHeight, ChromaFormat chromaFormatIDC )
{
  destroy();
  // set width and height
  m_iWidth   = iWidth;
  m_iHeight  = iHeight;
  m_chromaFormatIDC = chromaFormatIDC;

  for(Int comp=0; comp<MAX_NUM_COMPONENT; comp++)
  {
    // memory allocation
    m_apiBuf[comp]  = (Pel*)xMalloc( Pel, getWidth(ComponentID(comp))*getHeight(ComponentID(comp)) );
  }
}

Void TComYuv::destroy()
{
  // memory free
  for(Int comp=0; comp<MAX_NUM_COMPONENT; comp++)
  {
    if (m_apiBuf[comp]!=NULL)
    {
      xFree( m_apiBuf[comp] );
      m_apiBuf[comp] = NULL;
    }
  }
}

Void TComYuv::clear()
{
  for(Int comp=0; comp<MAX_NUM_COMPONENT; comp++)
  {
    if (m_apiBuf[comp]!=NULL)
    {
      ::memset( static_cast<void*>(m_apiBuf[comp]) /* nontrivial-memcpy-fix */, 0, ( getWidth(ComponentID(comp)) * getHeight(ComponentID(comp))  )*sizeof(Pel) );
    }
  }
}




Void TComYuv::copyToPicYuv   ( TComPicYuv* pcPicYuvDst, const UInt ctuRsAddr, const UInt uiAbsZorderIdx, const UInt uiPartDepth, const UInt uiPartIdx ) const
{
  for(Int comp=0; comp<getNumberValidComponents(); comp++)
  {
    copyToPicComponent  ( ComponentID(comp), pcPicYuvDst, ctuRsAddr, uiAbsZorderIdx, uiPartDepth, uiPartIdx );
  }
}

Void TComYuv::copyToPicComponent  ( const ComponentID compID, TComPicYuv* pcPicYuvDst, const UInt ctuRsAddr, const UInt uiAbsZorderIdx, const UInt uiPartDepth, const UInt uiPartIdx ) const
{
  const Int iWidth  = getWidth(compID) >>uiPartDepth;
  const Int iHeight = getHeight(compID)>>uiPartDepth;

  const Pel* pSrc     = getAddr(compID, uiPartIdx, iWidth);
        Pel* pDst     = pcPicYuvDst->getAddr ( compID, ctuRsAddr, uiAbsZorderIdx );

  const UInt  iSrcStride  = getStride(compID);
  const UInt  iDstStride  = pcPicYuvDst->getStride(compID);

  for ( Int y = iHeight; y != 0; y-- )
  {
    ::memcpy( pDst, pSrc, sizeof(Pel)*iWidth);
#if ENC_DEC_TRACE && NH_MV_ENC_DEC_TRAC
    if ( g_traceCopyBack && compID == COMPONENT_Y)
    {
      std::stringstream strStr;
      for ( Int x = 0; x < iWidth; x++)
      {
        strStr << pSrc[ x ] << " " ;
      }
      printStrIndent( true, strStr.str() );
    }
#endif
    pDst += iDstStride;
    pSrc += iSrcStride;
  }
}




Void TComYuv::copyFromPicYuv   ( const TComPicYuv* pcPicYuvSrc, const UInt ctuRsAddr, const UInt uiAbsZorderIdx )
{
  for(Int comp=0; comp<getNumberValidComponents(); comp++)
  {
    copyFromPicComponent  ( ComponentID(comp), pcPicYuvSrc, ctuRsAddr, uiAbsZorderIdx );
  }
}

Void TComYuv::copyFromPicComponent  ( const ComponentID compID, const TComPicYuv* pcPicYuvSrc, const UInt ctuRsAddr, const UInt uiAbsZorderIdx )
{
        Pel* pDst     = getAddr(compID);
  const Pel* pSrc     = pcPicYuvSrc->getAddr ( compID, ctuRsAddr, uiAbsZorderIdx );

  const UInt iDstStride  = getStride(compID);
  const UInt iSrcStride  = pcPicYuvSrc->getStride(compID);
  const Int  iWidth=getWidth(compID);
  const Int  iHeight=getHeight(compID);

  for (Int y = iHeight; y != 0; y-- )
  {
    ::memcpy( pDst, pSrc, sizeof(Pel)*iWidth);
    pDst += iDstStride;
    pSrc += iSrcStride;
  }
}




Void TComYuv::copyToPartYuv( TComYuv* pcYuvDst, const UInt uiDstPartIdx ) const
{
  for(Int comp=0; comp<getNumberValidComponents(); comp++)
  {
    copyToPartComponent  ( ComponentID(comp), pcYuvDst, uiDstPartIdx );
  }
}

Void TComYuv::copyToPartComponent( const ComponentID compID, TComYuv* pcYuvDst, const UInt uiDstPartIdx ) const
{
  const Pel* pSrc     = getAddr(compID);
        Pel* pDst     = pcYuvDst->getAddr( compID, uiDstPartIdx );

  const UInt iSrcStride  = getStride(compID);
  const UInt iDstStride  = pcYuvDst->getStride(compID);
  const Int  iWidth=getWidth(compID);
  const Int  iHeight=getHeight(compID);

  for (Int y = iHeight; y != 0; y-- )
  {
    ::memcpy( pDst, pSrc, sizeof(Pel)*iWidth);
    pDst += iDstStride;
    pSrc += iSrcStride;
  }
}




Void TComYuv::copyPartToYuv( TComYuv* pcYuvDst, const UInt uiSrcPartIdx ) const
{
  for(Int comp=0; comp<getNumberValidComponents(); comp++)
  {
    copyPartToComponent  ( ComponentID(comp), pcYuvDst, uiSrcPartIdx );
  }
}

Void TComYuv::copyPartToComponent( const ComponentID compID, TComYuv* pcYuvDst, const UInt uiSrcPartIdx ) const
{
  const Pel* pSrc     = getAddr(compID, uiSrcPartIdx);
        Pel* pDst     = pcYuvDst->getAddr(compID, 0 );

  const UInt  iSrcStride  = getStride(compID);
  const UInt  iDstStride  = pcYuvDst->getStride(compID);

  const UInt uiHeight = pcYuvDst->getHeight(compID);
  const UInt uiWidth = pcYuvDst->getWidth(compID);

  for ( UInt y = uiHeight; y != 0; y-- )
  {
    ::memcpy( pDst, pSrc, sizeof(Pel)*uiWidth);
    pDst += iDstStride;
    pSrc += iSrcStride;
  }
}




Void TComYuv::copyPartToPartYuv   ( TComYuv* pcYuvDst, const UInt uiPartIdx, const UInt iWidth, const UInt iHeight ) const
{
  for(Int comp=0; comp<getNumberValidComponents(); comp++)
  {
    copyPartToPartComponent   (ComponentID(comp), pcYuvDst, uiPartIdx, iWidth>>getComponentScaleX(ComponentID(comp)), iHeight>>getComponentScaleY(ComponentID(comp)) );
  }
}

Void TComYuv::copyPartToPartComponent  ( const ComponentID compID, TComYuv* pcYuvDst, const UInt uiPartIdx, const UInt iWidthComponent, const UInt iHeightComponent ) const
{
  const Pel* pSrc =           getAddr(compID, uiPartIdx);
        Pel* pDst = pcYuvDst->getAddr(compID, uiPartIdx);
  if( pSrc == pDst )
  {
    //th not a good idea
    //th best would be to fix the caller
    return ;
  }

  const UInt  iSrcStride = getStride(compID);
  const UInt  iDstStride = pcYuvDst->getStride(compID);
  for ( UInt y = iHeightComponent; y != 0; y-- )
  {
    ::memcpy( pDst, pSrc, iWidthComponent * sizeof(Pel) );
    pSrc += iSrcStride;
    pDst += iDstStride;
  }
}




Void TComYuv::copyPartToPartComponentMxN  ( const ComponentID compID, TComYuv* pcYuvDst, const TComRectangle &rect) const
{
  const Pel* pSrc =           getAddrPix( compID, rect.x0, rect.y0 );
        Pel* pDst = pcYuvDst->getAddrPix( compID, rect.x0, rect.y0 );
  if( pSrc == pDst )
  {
    //th not a good idea
    //th best would be to fix the caller
    return ;
  }

  const UInt  iSrcStride = getStride(compID);
  const UInt  iDstStride = pcYuvDst->getStride(compID);
  const UInt uiHeightComponent=rect.height;
  const UInt uiWidthComponent=rect.width;
  for ( UInt y = uiHeightComponent; y != 0; y-- )
  {
    ::memcpy( pDst, pSrc, uiWidthComponent * sizeof( Pel ) );
    pSrc += iSrcStride;
    pDst += iDstStride;
  }
}




Void TComYuv::addClip( const TComYuv* pcYuvSrc0, const TComYuv* pcYuvSrc1, const UInt uiTrUnitIdx, const UInt uiPartSize, const BitDepths &clipBitDepths )
{
  for(Int comp=0; comp<getNumberValidComponents(); comp++)
  {
    const ComponentID compID=ComponentID(comp);
    const Int uiPartWidth =uiPartSize>>getComponentScaleX(compID);
    const Int uiPartHeight=uiPartSize>>getComponentScaleY(compID);

    const Pel* pSrc0 = pcYuvSrc0->getAddr(compID, uiTrUnitIdx, uiPartWidth );
    const Pel* pSrc1 = pcYuvSrc1->getAddr(compID, uiTrUnitIdx, uiPartWidth );
          Pel* pDst  = getAddr(compID, uiTrUnitIdx, uiPartWidth );

    const UInt iSrc0Stride = pcYuvSrc0->getStride(compID);
    const UInt iSrc1Stride = pcYuvSrc1->getStride(compID);
    const UInt iDstStride  = getStride(compID);
    const Int clipbd = clipBitDepths.recon[toChannelType(compID)];
#if O0043_BEST_EFFORT_DECODING
    const Int bitDepthDelta = clipBitDepths.stream[toChannelType(compID)] - clipbd;
#endif

#if TCOM_YUV_HAVE_NEON && !O0043_BEST_EFFORT_DECODING
#if RExt__HIGH_BIT_DEPTH_SUPPORT
    if ((uiPartWidth & 3) == 0) {
      const int32x4_t vMaxVal = vdupq_n_s32((1 << clipbd) - 1);
      const int32x4_t vZero   = vdupq_n_s32(0);
      for (Int y = uiPartHeight; y > 0; y--) {
        Int x = 0;
        for (; x + 8 <= uiPartWidth; x += 8) {
          int32x4_t a0 = vld1q_s32(pSrc0 + x);
          int32x4_t a1 = vld1q_s32(pSrc0 + x + 4);
          int32x4_t b0 = vld1q_s32(pSrc1 + x);
          int32x4_t b1 = vld1q_s32(pSrc1 + x + 4);
          int32x4_t s0 = vminq_s32(vmaxq_s32(vaddq_s32(a0, b0), vZero), vMaxVal);
          int32x4_t s1 = vminq_s32(vmaxq_s32(vaddq_s32(a1, b1), vZero), vMaxVal);
          vst1q_s32(pDst + x, s0);
          vst1q_s32(pDst + x + 4, s1);
        }
        for (; x < uiPartWidth; x += 4) {
          int32x4_t a = vld1q_s32(pSrc0 + x);
          int32x4_t b = vld1q_s32(pSrc1 + x);
          int32x4_t s = vminq_s32(vmaxq_s32(vaddq_s32(a, b), vZero), vMaxVal);
          vst1q_s32(pDst + x, s);
        }
        pSrc0 += iSrc0Stride;
        pSrc1 += iSrc1Stride;
        pDst  += iDstStride;
      }
      continue;   // next component
    }
#else
    // NEON 8-pixel-wide kernel: pDst[i] = clip(pSrc0[i] + pSrc1[i], 0, (1<<bd)-1).
    // Inputs are 14-bit-internal HEVC samples (Pel = int16), so the sum
    // can briefly exceed int16 range — vqaddq_s16 saturates to int16, and
    // the subsequent vmaxq/vminq clip to [0, maxVal] handles both the
    // saturation and the bit-depth clip in two NEON instructions.
    if ((uiPartWidth & 7) == 0) {
      const int16x8_t vMaxVal = vdupq_n_s16(static_cast<int16_t>((1 << clipbd) - 1));
      const int16x8_t vZero   = vdupq_n_s16(0);
      for (Int y = uiPartHeight; y > 0; y--) {
        for (Int x = 0; x < uiPartWidth; x += 8) {
          int16x8_t a = vld1q_s16(pSrc0 + x);
          int16x8_t b = vld1q_s16(pSrc1 + x);
          int16x8_t s = vqaddq_s16(a, b);                  // saturating add
          s = vminq_s16(vmaxq_s16(s, vZero), vMaxVal);     // clip [0, maxVal]
          vst1q_s16(pDst + x, s);
        }
        pSrc0 += iSrc0Stride;
        pSrc1 += iSrc1Stride;
        pDst  += iDstStride;
      }
      continue;   // next component
    }
#endif
#endif

    for ( Int y = uiPartHeight-1; y >= 0; y-- )
    {
      for ( Int x = uiPartWidth-1; x >= 0; x-- )
      {
#if O0043_BEST_EFFORT_DECODING
        pDst[x] = Pel(ClipBD<Int>( Int(pSrc0[x]) + rightShiftEvenRounding<Pel>(pSrc1[x], bitDepthDelta), clipbd));
#else
        pDst[x] = Pel(ClipBD<Int>( Int(pSrc0[x]) + Int(pSrc1[x]), clipbd));
#endif
      }
      pSrc0 += iSrc0Stride;
      pSrc1 += iSrc1Stride;
      pDst  += iDstStride;
    }
  }
}




Void TComYuv::subtract( const TComYuv* pcYuvSrc0, const TComYuv* pcYuvSrc1, const UInt uiTrUnitIdx, const UInt uiPartSize )
{
  for(Int comp=0; comp<getNumberValidComponents(); comp++)
  {
    const ComponentID compID=ComponentID(comp);
    const Int uiPartWidth =uiPartSize>>getComponentScaleX(compID);
    const Int uiPartHeight=uiPartSize>>getComponentScaleY(compID);

    const Pel* pSrc0 = pcYuvSrc0->getAddr( compID, uiTrUnitIdx, uiPartWidth );
    const Pel* pSrc1 = pcYuvSrc1->getAddr( compID, uiTrUnitIdx, uiPartWidth );
          Pel* pDst  = getAddr( compID, uiTrUnitIdx, uiPartWidth );

    const Int  iSrc0Stride = pcYuvSrc0->getStride(compID);
    const Int  iSrc1Stride = pcYuvSrc1->getStride(compID);
    const Int  iDstStride  = getStride(compID);

#if TCOM_YUV_HAVE_NEON
#if RExt__HIGH_BIT_DEPTH_SUPPORT
    if ((uiPartWidth & 3) == 0)
    {
      for (Int y = uiPartHeight; y > 0; y--)
      {
        Int x = 0;
        for (; x + 16 <= uiPartWidth; x += 16)
        {
          int32x4_t a0 = vld1q_s32(pSrc0 + x + 0);
          int32x4_t a1 = vld1q_s32(pSrc0 + x + 4);
          int32x4_t a2 = vld1q_s32(pSrc0 + x + 8);
          int32x4_t a3 = vld1q_s32(pSrc0 + x + 12);
          int32x4_t b0 = vld1q_s32(pSrc1 + x + 0);
          int32x4_t b1 = vld1q_s32(pSrc1 + x + 4);
          int32x4_t b2 = vld1q_s32(pSrc1 + x + 8);
          int32x4_t b3 = vld1q_s32(pSrc1 + x + 12);
          vst1q_s32(pDst + x + 0,  vsubq_s32(a0, b0));
          vst1q_s32(pDst + x + 4,  vsubq_s32(a1, b1));
          vst1q_s32(pDst + x + 8,  vsubq_s32(a2, b2));
          vst1q_s32(pDst + x + 12, vsubq_s32(a3, b3));
        }
        for (; x + 8 <= uiPartWidth; x += 8)
        {
          int32x4_t a0 = vld1q_s32(pSrc0 + x + 0);
          int32x4_t a1 = vld1q_s32(pSrc0 + x + 4);
          int32x4_t b0 = vld1q_s32(pSrc1 + x + 0);
          int32x4_t b1 = vld1q_s32(pSrc1 + x + 4);
          vst1q_s32(pDst + x + 0, vsubq_s32(a0, b0));
          vst1q_s32(pDst + x + 4, vsubq_s32(a1, b1));
        }
        for (; x < uiPartWidth; x += 4)
        {
          int32x4_t a = vld1q_s32(pSrc0 + x);
          int32x4_t b = vld1q_s32(pSrc1 + x);
          vst1q_s32(pDst + x, vsubq_s32(a, b));
        }
        pSrc0 += iSrc0Stride;
        pSrc1 += iSrc1Stride;
        pDst  += iDstStride;
      }
      continue;
    }
#else
    if ((uiPartWidth & 7) == 0)
    {
      for (Int y = uiPartHeight; y > 0; y--)
      {
        Int x = 0;
        for (; x + 16 <= uiPartWidth; x += 16)
        {
          int16x8_t a0 = vld1q_s16(pSrc0 + x + 0);
          int16x8_t a1 = vld1q_s16(pSrc0 + x + 8);
          int16x8_t b0 = vld1q_s16(pSrc1 + x + 0);
          int16x8_t b1 = vld1q_s16(pSrc1 + x + 8);
          vst1q_s16(pDst + x + 0, vsubq_s16(a0, b0));
          vst1q_s16(pDst + x + 8, vsubq_s16(a1, b1));
        }
        for (; x < uiPartWidth; x += 8)
        {
          int16x8_t a = vld1q_s16(pSrc0 + x);
          int16x8_t b = vld1q_s16(pSrc1 + x);
          vst1q_s16(pDst + x, vsubq_s16(a, b));
        }
        pSrc0 += iSrc0Stride;
        pSrc1 += iSrc1Stride;
        pDst  += iDstStride;
      }
      continue;
    }
    else if ((uiPartWidth & 3) == 0)
    {
      for (Int y = uiPartHeight; y > 0; y--)
      {
        for (Int x = 0; x < uiPartWidth; x += 4)
        {
          int16x4_t a = vld1_s16(pSrc0 + x);
          int16x4_t b = vld1_s16(pSrc1 + x);
          vst1_s16(pDst + x, vsub_s16(a, b));
        }
        pSrc0 += iSrc0Stride;
        pSrc1 += iSrc1Stride;
        pDst  += iDstStride;
      }
      continue;
    }
#endif
#endif

    for (Int y = uiPartHeight-1; y >= 0; y-- )
    {
      for (Int x = uiPartWidth-1; x >= 0; x-- )
      {
        pDst[x] = pSrc0[x] - pSrc1[x];
      }
      pSrc0 += iSrc0Stride;
      pSrc1 += iSrc1Stride;
      pDst  += iDstStride;
    }
  }
}




Void TComYuv::addAvg( const TComYuv* pcYuvSrc0, const TComYuv* pcYuvSrc1, const UInt iPartUnitIdx, const UInt uiWidth, const UInt uiHeight, const BitDepths &clipBitDepths )
{
  for(Int comp=0; comp<getNumberValidComponents(); comp++)
  {
    const ComponentID compID=ComponentID(comp);
    const Pel* pSrc0  = pcYuvSrc0->getAddr( compID, iPartUnitIdx );
    const Pel* pSrc1  = pcYuvSrc1->getAddr( compID, iPartUnitIdx );
    Pel* pDst   = getAddr( compID, iPartUnitIdx );

    const UInt  iSrc0Stride = pcYuvSrc0->getStride(compID);
    const UInt  iSrc1Stride = pcYuvSrc1->getStride(compID);
    const UInt  iDstStride  = getStride(compID);
    const Int   clipbd      = clipBitDepths.recon[toChannelType(compID)];
    const Int   shiftNum    = std::max<Int>(2, (IF_INTERNAL_PREC - clipbd)) + 1;
    const Int   offset      = ( 1 << ( shiftNum - 1 ) ) + 2 * IF_INTERNAL_OFFS;

    const Int   iWidth      = uiWidth  >> getComponentScaleX(compID);
    const Int   iHeight     = uiHeight >> getComponentScaleY(compID);

    if (iWidth&1)
    {
      assert(0);
      exit(-1);
    }
#if TCOM_YUV_HAVE_NEON
#if RExt__HIGH_BIT_DEPTH_SUPPORT
    else if ((iWidth & 3) == 0)
    {
      const int32x4_t vOffset   = vdupq_n_s32(offset);
      const int32x4_t vNegShift = vdupq_n_s32(-shiftNum);
      const int32x4_t vMaxVal   = vdupq_n_s32((1 << clipbd) - 1);
      const int32x4_t vZero     = vdupq_n_s32(0);
      for (Int y = 0; y < iHeight; y++) {
        Int x = 0;
        for (; x + 8 <= iWidth; x += 8) {
          int32x4_t a0 = vld1q_s32(pSrc0 + x);
          int32x4_t a1 = vld1q_s32(pSrc0 + x + 4);
          int32x4_t b0 = vld1q_s32(pSrc1 + x);
          int32x4_t b1 = vld1q_s32(pSrc1 + x + 4);
          int32x4_t s0 = vaddq_s32(vaddq_s32(a0, b0), vOffset);
          int32x4_t s1 = vaddq_s32(vaddq_s32(a1, b1), vOffset);
          s0 = vshlq_s32(s0, vNegShift);
          s1 = vshlq_s32(s1, vNegShift);
          s0 = vminq_s32(vmaxq_s32(s0, vZero), vMaxVal);
          s1 = vminq_s32(vmaxq_s32(s1, vZero), vMaxVal);
          vst1q_s32(pDst + x, s0);
          vst1q_s32(pDst + x + 4, s1);
        }
        for (; x < iWidth; x += 4) {
          int32x4_t a = vld1q_s32(pSrc0 + x);
          int32x4_t b = vld1q_s32(pSrc1 + x);
          int32x4_t s = vaddq_s32(vaddq_s32(a, b), vOffset);
          s = vshlq_s32(s, vNegShift);
          s = vminq_s32(vmaxq_s32(s, vZero), vMaxVal);
          vst1q_s32(pDst + x, s);
        }
        pSrc0 += iSrc0Stride;
        pSrc1 += iSrc1Stride;
        pDst  += iDstStride;
      }
    }
#else
    else if ((iWidth & 7) == 0)
    {
      // NEON 8-pixel-wide kernel: pDst[i] = clip((pSrc0[i] + pSrc1[i] + offset) >> shiftNum, [0, maxVal]).
      // Inputs are 14-bit-internal HEVC samples (Pel = int16); the sum +
      // offset can briefly exceed int16 range, so widen to int32 for the
      // arithmetic.  shiftNum is loop-invariant but runtime-variable, so
      // use vshlq_s32 with a negative count for arithmetic right shift.
      const int32x4_t vOffset    = vdupq_n_s32(offset);
      const int32x4_t vNegShift  = vdupq_n_s32(-shiftNum);
      const int16x8_t vMaxVal    = vdupq_n_s16(static_cast<int16_t>((1 << clipbd) - 1));
      const int16x8_t vZero      = vdupq_n_s16(0);
      for (Int y = 0; y < iHeight; y++) {
        for (Int x = 0; x < iWidth; x += 8) {
          int16x8_t a   = vld1q_s16(pSrc0 + x);
          int16x8_t b   = vld1q_s16(pSrc1 + x);
          int32x4_t aLo = vmovl_s16(vget_low_s16(a));
          int32x4_t aHi = vmovl_s16(vget_high_s16(a));
          int32x4_t bLo = vmovl_s16(vget_low_s16(b));
          int32x4_t bHi = vmovl_s16(vget_high_s16(b));
          int32x4_t sLo = vaddq_s32(vaddq_s32(aLo, bLo), vOffset);
          int32x4_t sHi = vaddq_s32(vaddq_s32(aHi, bHi), vOffset);
          sLo = vshlq_s32(sLo, vNegShift);   // arithmetic right shift
          sHi = vshlq_s32(sHi, vNegShift);
          int16x8_t packed = vcombine_s16(vqmovn_s32(sLo), vqmovn_s32(sHi));
          packed = vminq_s16(vmaxq_s16(packed, vZero), vMaxVal);
          vst1q_s16(pDst + x, packed);
        }
        pSrc0 += iSrc0Stride;
        pSrc1 += iSrc1Stride;
        pDst  += iDstStride;
      }
    }
#endif
#endif
    else if (iWidth&2)
    {
      for ( Int y = 0; y < iHeight; y++ )
      {
        for (Int x=0 ; x < iWidth; x+=2 )
        {
          pDst[ x + 0 ] = ClipBD( rightShift(( pSrc0[ x + 0 ] + pSrc1[ x + 0 ] + offset ), shiftNum), clipbd );
          pDst[ x + 1 ] = ClipBD( rightShift(( pSrc0[ x + 1 ] + pSrc1[ x + 1 ] + offset ), shiftNum), clipbd );
        }
        pSrc0 += iSrc0Stride;
        pSrc1 += iSrc1Stride;
        pDst  += iDstStride;
      }
    }
    else
    {
      for ( Int y = 0; y < iHeight; y++ )
      {
        for (Int x=0 ; x < iWidth; x+=4 )
        {
          pDst[ x + 0 ] = ClipBD( rightShift(( pSrc0[ x + 0 ] + pSrc1[ x + 0 ] + offset ), shiftNum), clipbd );
          pDst[ x + 1 ] = ClipBD( rightShift(( pSrc0[ x + 1 ] + pSrc1[ x + 1 ] + offset ), shiftNum), clipbd );
          pDst[ x + 2 ] = ClipBD( rightShift(( pSrc0[ x + 2 ] + pSrc1[ x + 2 ] + offset ), shiftNum), clipbd );
          pDst[ x + 3 ] = ClipBD( rightShift(( pSrc0[ x + 3 ] + pSrc1[ x + 3 ] + offset ), shiftNum), clipbd );
        }
        pSrc0 += iSrc0Stride;
        pSrc1 += iSrc1Stride;
        pDst  += iDstStride;
      }
    }
  }
}

Void TComYuv::removeHighFreq( const TComYuv* pcYuvSrc,
                              const UInt uiPartIdx,
                              const UInt uiWidth,
                              const UInt uiHeight,
                              const Int bitDepths[MAX_NUM_CHANNEL_TYPE],
                              const Bool bClipToBitDepths
                              )
{
  for(Int comp=0; comp<getNumberValidComponents(); comp++)
  {
    const ComponentID compID=ComponentID(comp);
    const Pel* pSrc  = pcYuvSrc->getAddr(compID, uiPartIdx);
    Pel* pDst  = getAddr(compID, uiPartIdx);

    const Int iSrcStride = pcYuvSrc->getStride(compID);
    const Int iDstStride = getStride(compID);
    const Int iWidth  = uiWidth >>getComponentScaleX(compID);
    const Int iHeight = uiHeight>>getComponentScaleY(compID);
    if (bClipToBitDepths)
    {
      const Int clipBd=bitDepths[toChannelType(compID)];
      for ( Int y = iHeight-1; y >= 0; y-- )
      {
        for ( Int x = iWidth-1; x >= 0; x-- )
        {
          pDst[x ] = ClipBD((2 * pDst[x]) - pSrc[x], clipBd);
        }
        pSrc += iSrcStride;
        pDst += iDstStride;
      }
    }
    else
    {
      for ( Int y = iHeight-1; y >= 0; y-- )
      {
        for ( Int x = iWidth-1; x >= 0; x-- )
        {
          pDst[x ] = (2 * pDst[x]) - pSrc[x];
        }
        pSrc += iSrcStride;
        pDst += iDstStride;
      }
    }
  }
}

//! \}
