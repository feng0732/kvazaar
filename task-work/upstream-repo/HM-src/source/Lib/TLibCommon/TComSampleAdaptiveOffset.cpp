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

/** \file     TComSampleAdaptiveOffset.cpp
    \brief    sample adaptive offset class
*/

#include "TComSampleAdaptiveOffset.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>

#if (defined __ARM_NEON || defined __aarch64__) && HM_ENABLE_NEON
#define TCOM_SAO_HAVE_NEON 1
#include <arm_neon.h>
#else
#define TCOM_SAO_HAVE_NEON 0
#endif

//! \ingroup TLibCommon
//! \{

SAOOffset::SAOOffset()
{
  reset();
}

SAOOffset::~SAOOffset()
{

}

Void SAOOffset::reset()
{
  modeIdc = SAO_MODE_OFF;
  typeIdc = -1;
  typeAuxInfo = -1;
  ::memset(offset, 0, sizeof(Int)* MAX_NUM_SAO_CLASSES);
}

const SAOOffset& SAOOffset::operator= (const SAOOffset& src)
{
  modeIdc = src.modeIdc;
  typeIdc = src.typeIdc;
  typeAuxInfo = src.typeAuxInfo;
  ::memcpy(offset, src.offset, sizeof(Int)* MAX_NUM_SAO_CLASSES);

  return *this;
}


SAOBlkParam::SAOBlkParam()
{
  reset();
}

SAOBlkParam::~SAOBlkParam()
{

}

Void SAOBlkParam::reset()
{
  for(Int compIdx = 0; compIdx < MAX_NUM_COMPONENT; compIdx++)
  {
    offsetParam[compIdx].reset();
  }
}

const SAOBlkParam& SAOBlkParam::operator= (const SAOBlkParam& src)
{
  for(Int compIdx = 0; compIdx < MAX_NUM_COMPONENT; compIdx++)
  {
    offsetParam[compIdx] = src.offsetParam[compIdx];
  }
  return *this;

}

TComSampleAdaptiveOffset::TComSampleAdaptiveOffset()
{
  m_tempPicYuv = NULL;
  m_lineBufWidth = 0;
  m_signLineBuf1 = NULL;
  m_signLineBuf2 = NULL;
}


TComSampleAdaptiveOffset::~TComSampleAdaptiveOffset()
{
  destroy();

  if (m_signLineBuf1)
  {
    delete[] m_signLineBuf1;
    m_signLineBuf1 = NULL;
  }
  if (m_signLineBuf2)
  {
    delete[] m_signLineBuf2;
    m_signLineBuf2 = NULL;
  }
}

Void TComSampleAdaptiveOffset::create( Int picWidth, Int picHeight, ChromaFormat format, UInt maxCUWidth, UInt maxCUHeight, UInt maxCUDepth, UInt lumaBitShift, UInt chromaBitShift )
{
  destroy();

  m_picWidth        = picWidth;
  m_picHeight       = picHeight;
  m_chromaFormatIDC = format;
  m_maxCUWidth      = maxCUWidth;
  m_maxCUHeight     = maxCUHeight;

  m_numCTUInWidth   = (m_picWidth/m_maxCUWidth) + ((m_picWidth % m_maxCUWidth)?1:0);
  m_numCTUInHeight  = (m_picHeight/m_maxCUHeight) + ((m_picHeight % m_maxCUHeight)?1:0);
  m_numCTUsPic      = m_numCTUInHeight*m_numCTUInWidth;

  //temporary picture buffer
  if ( !m_tempPicYuv )
  {
    m_tempPicYuv = new TComPicYuv;
    m_tempPicYuv->create( m_picWidth, m_picHeight, m_chromaFormatIDC, m_maxCUWidth, m_maxCUHeight, maxCUDepth, true );
  }

  //bit-depth related
  for(Int compIdx = 0; compIdx < MAX_NUM_COMPONENT; compIdx++)
  {
    m_offsetStepLog2  [compIdx] = isLuma(ComponentID(compIdx))? lumaBitShift : chromaBitShift;
  }
}

Void TComSampleAdaptiveOffset::destroy()
{
  if ( m_tempPicYuv )
  {
    m_tempPicYuv->destroy();
    delete m_tempPicYuv;
    m_tempPicYuv = NULL;
  }
}

Void TComSampleAdaptiveOffset::invertQuantOffsets(ComponentID compIdx, Int typeIdc, Int typeAuxInfo, Int* dstOffsets, Int* srcOffsets)
{
  Int codedOffset[MAX_NUM_SAO_CLASSES];

  ::memcpy(codedOffset, srcOffsets, sizeof(Int)*MAX_NUM_SAO_CLASSES);
  ::memset(dstOffsets, 0, sizeof(Int)*MAX_NUM_SAO_CLASSES);

  if(typeIdc == SAO_TYPE_START_BO)
  {
    for(Int i=0; i< 4; i++)
    {
      dstOffsets[(typeAuxInfo+ i)%NUM_SAO_BO_CLASSES] = codedOffset[(typeAuxInfo+ i)%NUM_SAO_BO_CLASSES]*(1<<m_offsetStepLog2[compIdx]);
    }
  }
  else //EO
  {
    for(Int i=0; i< NUM_SAO_EO_CLASSES; i++)
    {
      dstOffsets[i] = codedOffset[i] *(1<<m_offsetStepLog2[compIdx]);
    }
    assert(dstOffsets[SAO_CLASS_EO_PLAIN] == 0); //keep EO plain offset as zero
  }

}

Int TComSampleAdaptiveOffset::getMergeList(TComPic* pic, Int ctuRsAddr, SAOBlkParam* blkParams, SAOBlkParam* mergeList[NUM_SAO_MERGE_TYPES])
{
  Int ctuX = ctuRsAddr % m_numCTUInWidth;
  Int ctuY = ctuRsAddr / m_numCTUInWidth;
  Int mergedCTUPos;
  Int numValidMergeCandidates = 0;

  for(Int mergeType=0; mergeType< NUM_SAO_MERGE_TYPES; mergeType++)
  {
    SAOBlkParam* mergeCandidate = NULL;

    switch(mergeType)
    {
    case SAO_MERGE_ABOVE:
      {
        if(ctuY > 0)
        {
          mergedCTUPos = ctuRsAddr- m_numCTUInWidth;
          if( pic->getSAOMergeAvailability(ctuRsAddr, mergedCTUPos) )
          {
            mergeCandidate = &(blkParams[mergedCTUPos]);
          }
        }
      }
      break;
    case SAO_MERGE_LEFT:
      {
        if(ctuX > 0)
        {
          mergedCTUPos = ctuRsAddr- 1;
          if( pic->getSAOMergeAvailability(ctuRsAddr, mergedCTUPos) )
          {
            mergeCandidate = &(blkParams[mergedCTUPos]);
          }
        }
      }
      break;
    default:
      {
        printf("not a supported merge type");
        assert(0);
        exit(-1);
      }
    }

    mergeList[mergeType]=mergeCandidate;
    if (mergeCandidate != NULL)
    {
      numValidMergeCandidates++;
    }
  }

  return numValidMergeCandidates;
}


Void TComSampleAdaptiveOffset::reconstructBlkSAOParam(SAOBlkParam& recParam, SAOBlkParam* mergeList[NUM_SAO_MERGE_TYPES])
{
  const Int numberOfComponents = getNumberValidComponents(m_chromaFormatIDC);
  for(Int compIdx = 0; compIdx < numberOfComponents; compIdx++)
  {
    const ComponentID component = ComponentID(compIdx);
    SAOOffset& offsetParam = recParam[component];

    if(offsetParam.modeIdc == SAO_MODE_OFF)
    {
      continue;
    }

    switch(offsetParam.modeIdc)
    {
    case SAO_MODE_NEW:
      {
        invertQuantOffsets(component, offsetParam.typeIdc, offsetParam.typeAuxInfo, offsetParam.offset, offsetParam.offset);
      }
      break;
    case SAO_MODE_MERGE:
      {
        SAOBlkParam* mergeTarget = mergeList[offsetParam.typeIdc];
        assert(mergeTarget != NULL);

        offsetParam = (*mergeTarget)[component];
      }
      break;
    default:
      {
        printf("Not a supported mode");
        assert(0);
        exit(-1);
      }
    }
  }
}

Void TComSampleAdaptiveOffset::reconstructBlkSAOParams(TComPic* pic, SAOBlkParam* saoBlkParams)
{
  for(Int compIdx = 0; compIdx < MAX_NUM_COMPONENT; compIdx++)
  {
    m_picSAOEnabled[compIdx] = false;
  }

  const Int numberOfComponents = getNumberValidComponents(m_chromaFormatIDC);

  for(Int ctuRsAddr=0; ctuRsAddr< m_numCTUsPic; ctuRsAddr++)
  {
    SAOBlkParam* mergeList[NUM_SAO_MERGE_TYPES] = { NULL };
    getMergeList(pic, ctuRsAddr, saoBlkParams, mergeList);

    reconstructBlkSAOParam(saoBlkParams[ctuRsAddr], mergeList);

    for(Int compIdx = 0; compIdx < numberOfComponents; compIdx++)
    {
      if(saoBlkParams[ctuRsAddr][compIdx].modeIdc != SAO_MODE_OFF)
      {
        m_picSAOEnabled[compIdx] = true;
      }
    }
  }
}


Void TComSampleAdaptiveOffset::offsetBlock(const Int channelBitDepth, Int typeIdx, Int* offset
                                          , Pel* srcBlk, Pel* resBlk, Int srcStride, Int resStride,  Int width, Int height
                                          , Bool isLeftAvail,  Bool isRightAvail, Bool isAboveAvail, Bool isBelowAvail, Bool isAboveLeftAvail, Bool isAboveRightAvail, Bool isBelowLeftAvail, Bool isBelowRightAvail)
{
  if(m_lineBufWidth != m_maxCUWidth)
  {
    m_lineBufWidth = m_maxCUWidth;

    if (m_signLineBuf1)
    {
      delete[] m_signLineBuf1;
      m_signLineBuf1 = NULL;
    }
    m_signLineBuf1 = new SChar[m_lineBufWidth+1];

    if (m_signLineBuf2)
    {
      delete[] m_signLineBuf2;
      m_signLineBuf2 = NULL;
    }
    m_signLineBuf2 = new SChar[m_lineBufWidth+1];
  }

  const Int maxSampleValueIncl = (1<< channelBitDepth )-1;

  Int x,y, startX, startY, endX, endY, edgeType;
  Int firstLineStartX, firstLineEndX, lastLineStartX, lastLineEndX;
  SChar signLeft, signRight, signDown;

  Pel* srcLine = srcBlk;
  Pel* resLine = resBlk;

  switch(typeIdx)
  {
  case SAO_TYPE_EO_0:
    {
      offset += 2;
      startX = isLeftAvail ? 0 : 1;
      endX   = isRightAvail ? width : (width -1);
#if TCOM_SAO_HAVE_NEON
#if RExt__HIGH_BIT_DEPTH_SUPPORT
      const int32x4_t vMin = vdupq_n_s32(0);
      const int32x4_t vMax = vdupq_n_s32(maxSampleValueIncl);
      for (y=0; y< height; y++)
      {
        x = startX;
        for (; x + 8 <= endX; x += 8)
        {
          int32x4_t s_curr0 = vld1q_s32(srcLine + x + 0);
          int32x4_t s_curr1 = vld1q_s32(srcLine + x + 4);
          int32x4_t s_next0 = vld1q_s32(srcLine + x + 1);
          int32x4_t s_next1 = vld1q_s32(srcLine + x + 5);
          int32x4_t s_prev0 = vld1q_s32(srcLine + x - 1);
          int32x4_t s_prev1 = vld1q_s32(srcLine + x + 3);

          uint32x4_t lt_r0 = vcltq_s32(s_curr0, s_next0);
          uint32x4_t lt_r1 = vcltq_s32(s_curr1, s_next1);
          uint32x4_t gt_r0 = vcgtq_s32(s_curr0, s_next0);
          uint32x4_t gt_r1 = vcgtq_s32(s_curr1, s_next1);
          int32x4_t signRight0 = vsubq_s32(vreinterpretq_s32_u32(lt_r0), vreinterpretq_s32_u32(gt_r0));
          int32x4_t signRight1 = vsubq_s32(vreinterpretq_s32_u32(lt_r1), vreinterpretq_s32_u32(gt_r1));

          uint32x4_t lt_l0 = vcltq_s32(s_curr0, s_prev0);
          uint32x4_t lt_l1 = vcltq_s32(s_curr1, s_prev1);
          uint32x4_t gt_l0 = vcgtq_s32(s_curr0, s_prev0);
          uint32x4_t gt_l1 = vcgtq_s32(s_curr1, s_prev1);
          int32x4_t signLeftVec0 = vsubq_s32(vreinterpretq_s32_u32(lt_l0), vreinterpretq_s32_u32(gt_l0));
          int32x4_t signLeftVec1 = vsubq_s32(vreinterpretq_s32_u32(lt_l1), vreinterpretq_s32_u32(gt_l1));

          int32x4_t edgeTypeVec0 = vaddq_s32(signRight0, signLeftVec0);
          int32x4_t edgeTypeVec1 = vaddq_s32(signRight1, signLeftVec1);

          int32_t eArr[8];
          vst1q_s32(eArr + 0, edgeTypeVec0);
          vst1q_s32(eArr + 4, edgeTypeVec1);
          int32x4_t vOff0 = {
            offset[eArr[0]], offset[eArr[1]], offset[eArr[2]], offset[eArr[3]]
          };
          int32x4_t vOff1 = {
            offset[eArr[4]], offset[eArr[5]], offset[eArr[6]], offset[eArr[7]]
          };

          int32x4_t r0 = vaddq_s32(s_curr0, vOff0);
          int32x4_t r1 = vaddq_s32(s_curr1, vOff1);
          r0 = vminq_s32(vmaxq_s32(r0, vMin), vMax);
          r1 = vminq_s32(vmaxq_s32(r1, vMin), vMax);
          vst1q_s32(resLine + x + 0, r0);
          vst1q_s32(resLine + x + 4, r1);
        }
        for (; x + 4 <= endX; x += 4)
        {
          int32x4_t s_curr = vld1q_s32(srcLine + x);
          int32x4_t s_next = vld1q_s32(srcLine + x + 1);
          int32x4_t s_prev = vld1q_s32(srcLine + x - 1);

          uint32x4_t lt_r = vcltq_s32(s_curr, s_next);
          uint32x4_t gt_r = vcgtq_s32(s_curr, s_next);
          int32x4_t signRight = vsubq_s32(vreinterpretq_s32_u32(lt_r), vreinterpretq_s32_u32(gt_r));

          uint32x4_t lt_l = vcltq_s32(s_curr, s_prev);
          uint32x4_t gt_l = vcgtq_s32(s_curr, s_prev);
          int32x4_t signLeftVec = vsubq_s32(vreinterpretq_s32_u32(lt_l), vreinterpretq_s32_u32(gt_l));

          int32x4_t edgeTypeVec = vaddq_s32(signRight, signLeftVec);

          int32_t eArr[4];
          vst1q_s32(eArr, edgeTypeVec);
          int32x4_t vOff = {
            offset[eArr[0]], offset[eArr[1]], offset[eArr[2]], offset[eArr[3]]
          };

          int32x4_t r = vaddq_s32(s_curr, vOff);
          r = vminq_s32(vmaxq_s32(r, vMin), vMax);
          vst1q_s32(resLine + x, r);
        }
        if (x < endX)
        {
          signLeft = (SChar)sgn(srcLine[x] - srcLine[x-1]);
          for (; x < endX; x++)
          {
            signRight = (SChar)sgn(srcLine[x] - srcLine[x+1]);
            edgeType =  signRight + signLeft;
            signLeft  = -signRight;

            resLine[x] = Clip3<Int>(0, maxSampleValueIncl, srcLine[x] + offset[edgeType]);
          }
        }
        srcLine  += srcStride;
        resLine += resStride;
      }
#else
      const int16x8_t vMin = vdupq_n_s16(0);
      const int16x8_t vMax = vdupq_n_s16(maxSampleValueIncl);
      for (y=0; y< height; y++)
      {
        x = startX;
        for (; x + 8 <= endX; x += 8)
        {
          int16x8_t s_curr = vld1q_s16(srcLine + x);
          int16x8_t s_next = vld1q_s16(srcLine + x + 1);
          int16x8_t s_prev = vld1q_s16(srcLine + x - 1);

          uint16x8_t lt_r = vcltq_s16(s_curr, s_next);
          uint16x8_t gt_r = vcgtq_s16(s_curr, s_next);
          int16x8_t signRight = vsubq_s16(vreinterpretq_s16_u16(lt_r), vreinterpretq_s16_u16(gt_r));

          uint16x8_t lt_l = vcltq_s16(s_curr, s_prev);
          uint16x8_t gt_l = vcgtq_s16(s_curr, s_prev);
          int16x8_t signLeftVec = vsubq_s16(vreinterpretq_s16_u16(lt_l), vreinterpretq_s16_u16(gt_l));

          int16x8_t edgeTypeVec = vaddq_s16(signRight, signLeftVec);

          int16_t eArr[8];
          vst1q_s16(eArr, edgeTypeVec);
          int16x8_t vOff = {
            (int16_t)offset[eArr[0]], (int16_t)offset[eArr[1]], (int16_t)offset[eArr[2]], (int16_t)offset[eArr[3]],
            (int16_t)offset[eArr[4]], (int16_t)offset[eArr[5]], (int16_t)offset[eArr[6]], (int16_t)offset[eArr[7]]
          };

          int16x8_t r = vaddq_s16(s_curr, vOff);
          r = vminq_s16(vmaxq_s16(r, vMin), vMax);
          vst1q_s16(resLine + x, r);
        }
        if (x < endX)
        {
          signLeft = (SChar)sgn(srcLine[x] - srcLine[x-1]);
          for (; x < endX; x++)
          {
            signRight = (SChar)sgn(srcLine[x] - srcLine[x+1]);
            edgeType =  signRight + signLeft;
            signLeft  = -signRight;

            resLine[x] = Clip3<Int>(0, maxSampleValueIncl, srcLine[x] + offset[edgeType]);
          }
        }
        srcLine  += srcStride;
        resLine += resStride;
      }
#endif
#else
      for (y=0; y< height; y++)
      {
        signLeft = (SChar)sgn(srcLine[startX] - srcLine[startX-1]);
        for (x=startX; x< endX; x++)
        {
          signRight = (SChar)sgn(srcLine[x] - srcLine[x+1]);
          edgeType =  signRight + signLeft;
          signLeft  = -signRight;

          resLine[x] = Clip3<Int>(0, maxSampleValueIncl, srcLine[x] + offset[edgeType]);
        }
        srcLine  += srcStride;
        resLine += resStride;
      }
#endif
    }
    break;
  case SAO_TYPE_EO_90:
    {
      offset += 2;
      SChar *signUpLine = m_signLineBuf1;

      startY = isAboveAvail ? 0 : 1;
      endY   = isBelowAvail ? height : height-1;
      if (!isAboveAvail)
      {
        srcLine += srcStride;
        resLine += resStride;
      }

      Pel* srcLineAbove= srcLine- srcStride;
#if TCOM_SAO_HAVE_NEON
#if RExt__HIGH_BIT_DEPTH_SUPPORT
      for (x=0; x + 8 <= width; x += 8)
      {
        int32x4_t s_c0 = vld1q_s32(srcLine + x + 0);
        int32x4_t s_c1 = vld1q_s32(srcLine + x + 4);
        int32x4_t s_a0 = vld1q_s32(srcLineAbove + x + 0);
        int32x4_t s_a1 = vld1q_s32(srcLineAbove + x + 4);
        uint32x4_t lt0 = vcltq_s32(s_c0, s_a0);
        uint32x4_t lt1 = vcltq_s32(s_c1, s_a1);
        uint32x4_t gt0 = vcgtq_s32(s_c0, s_a0);
        uint32x4_t gt1 = vcgtq_s32(s_c1, s_a1);
        int32x4_t s0 = vsubq_s32(vreinterpretq_s32_u32(lt0), vreinterpretq_s32_u32(gt0));
        int32x4_t s1 = vsubq_s32(vreinterpretq_s32_u32(lt1), vreinterpretq_s32_u32(gt1));
        int16x8_t s16 = vcombine_s16(vqmovn_s32(s0), vqmovn_s32(s1));
        int8x8_t s8 = vqmovn_s16(s16);
        vst1_s8(signUpLine + x, s8);
      }
      for (; x < width; x++)
      {
        signUpLine[x] = (SChar)sgn(srcLine[x] - srcLineAbove[x]);
      }

      const int32x4_t vMin = vdupq_n_s32(0);
      const int32x4_t vMax = vdupq_n_s32(maxSampleValueIncl);

      Pel* srcLineBelow;
      for (y=startY; y<endY; y++)
      {
        srcLineBelow= srcLine+ srcStride;

        for (x=0; x + 8 <= width; x += 8)
        {
          int32x4_t s_c0 = vld1q_s32(srcLine + x + 0);
          int32x4_t s_c1 = vld1q_s32(srcLine + x + 4);
          int32x4_t s_b0 = vld1q_s32(srcLineBelow + x + 0);
          int32x4_t s_b1 = vld1q_s32(srcLineBelow + x + 4);
          uint32x4_t lt0 = vcltq_s32(s_c0, s_b0);
          uint32x4_t lt1 = vcltq_s32(s_c1, s_b1);
          uint32x4_t gt0 = vcgtq_s32(s_c0, s_b0);
          uint32x4_t gt1 = vcgtq_s32(s_c1, s_b1);
          int32x4_t signDownVec0 = vsubq_s32(vreinterpretq_s32_u32(lt0), vreinterpretq_s32_u32(gt0));
          int32x4_t signDownVec1 = vsubq_s32(vreinterpretq_s32_u32(lt1), vreinterpretq_s32_u32(gt1));

          int8x8_t s_up8 = vld1_s8(signUpLine + x);
          int16x8_t s_up16 = vmovl_s8(s_up8);
          int32x4_t s_up0 = vmovl_s16(vget_low_s16(s_up16));
          int32x4_t s_up1 = vmovl_s16(vget_high_s16(s_up16));

          int32x4_t edgeTypeVec0 = vaddq_s32(signDownVec0, s_up0);
          int32x4_t edgeTypeVec1 = vaddq_s32(signDownVec1, s_up1);

          int16x8_t neg_down16 = vcombine_s16(vqmovn_s32(vnegq_s32(signDownVec0)), vqmovn_s32(vnegq_s32(signDownVec1)));
          int8x8_t neg_signDown = vqmovn_s16(neg_down16);
          vst1_s8(signUpLine + x, neg_signDown);

          int32_t eArr[8];
          vst1q_s32(eArr + 0, edgeTypeVec0);
          vst1q_s32(eArr + 4, edgeTypeVec1);
          int32x4_t vOff0 = {
            offset[eArr[0]], offset[eArr[1]], offset[eArr[2]], offset[eArr[3]]
          };
          int32x4_t vOff1 = {
            offset[eArr[4]], offset[eArr[5]], offset[eArr[6]], offset[eArr[7]]
          };

          int32x4_t r0 = vaddq_s32(s_c0, vOff0);
          int32x4_t r1 = vaddq_s32(s_c1, vOff1);
          r0 = vminq_s32(vmaxq_s32(r0, vMin), vMax);
          r1 = vminq_s32(vmaxq_s32(r1, vMin), vMax);
          vst1q_s32(resLine + x + 0, r0);
          vst1q_s32(resLine + x + 4, r1);
        }
        for (; x < width; x++)
        {
          signDown  = (SChar)sgn(srcLine[x] - srcLineBelow[x]);
          edgeType = signDown + signUpLine[x];
          signUpLine[x]= -signDown;

          resLine[x] = Clip3<Int>(0, maxSampleValueIncl, srcLine[x] + offset[edgeType]);
        }
        srcLine += srcStride;
        resLine += resStride;
      }
#else
      for (x=0; x + 8 <= width; x += 8)
      {
        int16x8_t s_c = vld1q_s16(srcLine + x);
        int16x8_t s_a = vld1q_s16(srcLineAbove + x);
        uint16x8_t lt = vcltq_s16(s_c, s_a);
        uint16x8_t gt = vcgtq_s16(s_c, s_a);
        int16x8_t s = vsubq_s16(vreinterpretq_s16_u16(lt), vreinterpretq_s16_u16(gt));
        int8x8_t s8 = vqmovn_s16(s);
        vst1_s8(signUpLine + x, s8);
      }
      for (; x < width; x++)
      {
        signUpLine[x] = (SChar)sgn(srcLine[x] - srcLineAbove[x]);
      }

      const int16x8_t vMin = vdupq_n_s16(0);
      const int16x8_t vMax = vdupq_n_s16(maxSampleValueIncl);

      Pel* srcLineBelow;
      for (y=startY; y<endY; y++)
      {
        srcLineBelow= srcLine+ srcStride;

        for (x=0; x + 8 <= width; x += 8)
        {
          int16x8_t s_c = vld1q_s16(srcLine + x);
          int16x8_t s_b = vld1q_s16(srcLineBelow + x);
          uint16x8_t lt = vcltq_s16(s_c, s_b);
          uint16x8_t gt = vcgtq_s16(s_c, s_b);
          int16x8_t signDownVec = vsubq_s16(vreinterpretq_s16_u16(lt), vreinterpretq_s16_u16(gt));

          int8x8_t s_up8 = vld1_s8(signUpLine + x);
          int16x8_t s_up = vmovl_s8(s_up8);
          int16x8_t edgeTypeVec = vaddq_s16(signDownVec, s_up);

          int8x8_t neg_signDown = vqmovn_s16(vnegq_s16(signDownVec));
          vst1_s8(signUpLine + x, neg_signDown);

          int16_t eArr[8];
          vst1q_s16(eArr, edgeTypeVec);
          int16x8_t vOff = {
            (int16_t)offset[eArr[0]], (int16_t)offset[eArr[1]], (int16_t)offset[eArr[2]], (int16_t)offset[eArr[3]],
            (int16_t)offset[eArr[4]], (int16_t)offset[eArr[5]], (int16_t)offset[eArr[6]], (int16_t)offset[eArr[7]]
          };

          int16x8_t r = vaddq_s16(s_c, vOff);
          r = vminq_s16(vmaxq_s16(r, vMin), vMax);
          vst1q_s16(resLine + x, r);
        }
        for (; x < width; x++)
        {
          signDown  = (SChar)sgn(srcLine[x] - srcLineBelow[x]);
          edgeType = signDown + signUpLine[x];
          signUpLine[x]= -signDown;

          resLine[x] = Clip3<Int>(0, maxSampleValueIncl, srcLine[x] + offset[edgeType]);
        }
        srcLine += srcStride;
        resLine += resStride;
      }
#endif
#else
      for (x=0; x< width; x++)
      {
        signUpLine[x] = (SChar)sgn(srcLine[x] - srcLineAbove[x]);
      }

      Pel* srcLineBelow;
      for (y=startY; y<endY; y++)
      {
        srcLineBelow= srcLine+ srcStride;

        for (x=0; x< width; x++)
        {
          signDown  = (SChar)sgn(srcLine[x] - srcLineBelow[x]);
          edgeType = signDown + signUpLine[x];
          signUpLine[x]= -signDown;

          resLine[x] = Clip3<Int>(0, maxSampleValueIncl, srcLine[x] + offset[edgeType]);
        }
        srcLine += srcStride;
        resLine += resStride;
      }
#endif
    }
    break;
  case SAO_TYPE_EO_135:
    {
      offset += 2;
      SChar *signUpLine, *signDownLine, *signTmpLine;

      signUpLine  = m_signLineBuf1;
      signDownLine= m_signLineBuf2;

      startX = isLeftAvail ? 0 : 1 ;
      endX   = isRightAvail ? width : (width-1);

      //prepare 2nd line's upper sign
      Pel* srcLineBelow= srcLine+ srcStride;
      for (x=startX; x< endX+1; x++)
      {
        signUpLine[x] = (SChar)sgn(srcLineBelow[x] - srcLine[x- 1]);
      }

      //1st line
      Pel* srcLineAbove= srcLine- srcStride;
      firstLineStartX = isAboveLeftAvail ? 0 : 1;
      firstLineEndX   = isAboveAvail? endX: 1;
      for(x= firstLineStartX; x< firstLineEndX; x++)
      {
        edgeType  =  sgn(srcLine[x] - srcLineAbove[x- 1]) - signUpLine[x+1];

        resLine[x] = Clip3<Int>(0, maxSampleValueIncl, srcLine[x] + offset[edgeType]);
      }
      srcLine  += srcStride;
      resLine  += resStride;


      //middle lines
      for (y= 1; y< height-1; y++)
      {
        srcLineBelow= srcLine+ srcStride;

        for (x=startX; x<endX; x++)
        {
          signDown =  (SChar)sgn(srcLine[x] - srcLineBelow[x+ 1]);
          edgeType =  signDown + signUpLine[x];
          resLine[x] = Clip3<Int>(0, maxSampleValueIncl, srcLine[x] + offset[edgeType]);

          signDownLine[x+1] = -signDown;
        }
        signDownLine[startX] = (SChar)sgn(srcLineBelow[startX] - srcLine[startX-1]);

        signTmpLine  = signUpLine;
        signUpLine   = signDownLine;
        signDownLine = signTmpLine;

        srcLine += srcStride;
        resLine += resStride;
      }

      //last line
      srcLineBelow= srcLine+ srcStride;
      lastLineStartX = isBelowAvail ? startX : (width -1);
      lastLineEndX   = isBelowRightAvail ? width : (width -1);
      for(x= lastLineStartX; x< lastLineEndX; x++)
      {
        edgeType =  sgn(srcLine[x] - srcLineBelow[x+ 1]) + signUpLine[x];
        resLine[x] = Clip3<Int>(0, maxSampleValueIncl, srcLine[x] + offset[edgeType]);

      }
    }
    break;
  case SAO_TYPE_EO_45:
    {
      offset += 2;
      SChar *signUpLine = m_signLineBuf1+1;

      startX = isLeftAvail ? 0 : 1;
      endX   = isRightAvail ? width : (width -1);

      //prepare 2nd line upper sign
      Pel* srcLineBelow= srcLine+ srcStride;
      for (x=startX-1; x< endX; x++)
      {
        signUpLine[x] = (SChar)sgn(srcLineBelow[x] - srcLine[x+1]);
      }


      //first line
      Pel* srcLineAbove= srcLine- srcStride;
      firstLineStartX = isAboveAvail ? startX : (width -1 );
      firstLineEndX   = isAboveRightAvail ? width : (width-1);
      for(x= firstLineStartX; x< firstLineEndX; x++)
      {
        edgeType = sgn(srcLine[x] - srcLineAbove[x+1]) -signUpLine[x-1];
        resLine[x] = Clip3<Int>(0, maxSampleValueIncl, srcLine[x] + offset[edgeType]);
      }
      srcLine += srcStride;
      resLine += resStride;

      //middle lines
      for (y= 1; y< height-1; y++)
      {
        srcLineBelow= srcLine+ srcStride;

        for(x= startX; x< endX; x++)
        {
          signDown =  (SChar)sgn(srcLine[x] - srcLineBelow[x-1]);
          edgeType =  signDown + signUpLine[x];
          resLine[x] = Clip3<Int>(0, maxSampleValueIncl, srcLine[x] + offset[edgeType]);
          signUpLine[x-1] = -signDown;
        }
        signUpLine[endX-1] = (SChar)sgn(srcLineBelow[endX-1] - srcLine[endX]);
        srcLine  += srcStride;
        resLine += resStride;
      }

      //last line
      srcLineBelow= srcLine+ srcStride;
      lastLineStartX = isBelowLeftAvail ? 0 : 1;
      lastLineEndX   = isBelowAvail ? endX : 1;
      for(x= lastLineStartX; x< lastLineEndX; x++)
      {
        edgeType = sgn(srcLine[x] - srcLineBelow[x-1]) + signUpLine[x];
        resLine[x] = Clip3<Int>(0, maxSampleValueIncl, srcLine[x] + offset[edgeType]);

      }
    }
    break;
  case SAO_TYPE_BO:
    {
      const Int shiftBits = channelBitDepth - NUM_SAO_BO_CLASSES_LOG2;
#if TCOM_SAO_HAVE_NEON
#if RExt__HIGH_BIT_DEPTH_SUPPORT
      const int32x4_t vMin = vdupq_n_s32(0);
      const int32x4_t vMax = vdupq_n_s32(maxSampleValueIncl);
      for (y=0; y< height; y++)
      {
        x = 0;
        for (; x + 4 <= width; x += 4)
        {
          int32x4_t s = vld1q_s32(srcLine + x);
          int32_t b0 = vgetq_lane_s32(s, 0) >> shiftBits;
          int32_t b1 = vgetq_lane_s32(s, 1) >> shiftBits;
          int32_t b2 = vgetq_lane_s32(s, 2) >> shiftBits;
          int32_t b3 = vgetq_lane_s32(s, 3) >> shiftBits;
          int32x4_t vOff = { offset[b0], offset[b1], offset[b2], offset[b3] };
          int32x4_t r = vminq_s32(vmaxq_s32(vaddq_s32(s, vOff), vMin), vMax);
          vst1q_s32(resLine + x, r);
        }
        for (; x < width; x++)
        {
          resLine[x] = Clip3<Int>(0, maxSampleValueIncl, srcLine[x] + offset[srcLine[x] >> shiftBits] );
        }
        srcLine += srcStride;
        resLine += resStride;
      }
#else
      const int16x8_t vMin = vdupq_n_s16(0);
      const int16x8_t vMax = vdupq_n_s16(maxSampleValueIncl);
      const int16x8_t vNegShift = vdupq_n_s16(-shiftBits);
      for (y=0; y< height; y++)
      {
        x = 0;
        for (; x + 8 <= width; x += 8)
        {
          int16x8_t s = vld1q_s16(srcLine + x);
          int16x8_t vBand = vshlq_s16(s, vNegShift);
          int16_t bArr[8];
          vst1q_s16(bArr, vBand);
          int16x8_t vOff = {
            (int16_t)offset[bArr[0]], (int16_t)offset[bArr[1]], (int16_t)offset[bArr[2]], (int16_t)offset[bArr[3]],
            (int16_t)offset[bArr[4]], (int16_t)offset[bArr[5]], (int16_t)offset[bArr[6]], (int16_t)offset[bArr[7]]
          };
          int16x8_t r = vminq_s16(vmaxq_s16(vaddq_s16(s, vOff), vMin), vMax);
          vst1q_s16(resLine + x, r);
        }
        for (; x < width; x++)
        {
          resLine[x] = Clip3<Int>(0, maxSampleValueIncl, srcLine[x] + offset[srcLine[x] >> shiftBits] );
        }
        srcLine += srcStride;
        resLine += resStride;
      }
#endif
#else
      for (y=0; y< height; y++)
      {
        for (x=0; x< width; x++)
        {
          resLine[x] = Clip3<Int>(0, maxSampleValueIncl, srcLine[x] + offset[srcLine[x] >> shiftBits] );
        }
        srcLine += srcStride;
        resLine += resStride;
      }
#endif
    }
    break;
  default:
    {
      printf("Not a supported SAO types\n");
      assert(0);
      exit(-1);
    }
  }
}

Void TComSampleAdaptiveOffset::offsetCTU(Int ctuRsAddr, TComPicYuv* srcYuv, TComPicYuv* resYuv, SAOBlkParam& saoblkParam, TComPic* pPic)
{
  Bool isLeftAvail,isRightAvail,isAboveAvail,isBelowAvail,isAboveLeftAvail,isAboveRightAvail,isBelowLeftAvail,isBelowRightAvail;

  const Int numberOfComponents = getNumberValidComponents(m_chromaFormatIDC);
  Bool bAllOff=true;
  for(Int compIdx = 0; compIdx < numberOfComponents; compIdx++)
  {
    if (saoblkParam[compIdx].modeIdc != SAO_MODE_OFF)
    {
      bAllOff=false;
    }
  }
  if (bAllOff)
  {
    return;
  }

  //block boundary availability
  pPic->getPicSym()->deriveLoopFilterBoundaryAvailibility(ctuRsAddr, isLeftAvail,isRightAvail,isAboveAvail,isBelowAvail,isAboveLeftAvail,isAboveRightAvail,isBelowLeftAvail,isBelowRightAvail);

  Int yPos   = (ctuRsAddr / m_numCTUInWidth)*m_maxCUHeight;
  Int xPos   = (ctuRsAddr % m_numCTUInWidth)*m_maxCUWidth;
  Int height = (yPos + m_maxCUHeight > m_picHeight)?(m_picHeight- yPos):m_maxCUHeight;
  Int width  = (xPos + m_maxCUWidth  > m_picWidth )?(m_picWidth - xPos):m_maxCUWidth;

  for(Int compIdx = 0; compIdx < numberOfComponents; compIdx++)
  {
    const ComponentID component = ComponentID(compIdx);
    SAOOffset& ctbOffset = saoblkParam[compIdx];

    if(ctbOffset.modeIdc != SAO_MODE_OFF)
    {
      const UInt componentScaleX = getComponentScaleX(component, pPic->getChromaFormat());
      const UInt componentScaleY = getComponentScaleY(component, pPic->getChromaFormat());

      Int  blkWidth   = (width  >> componentScaleX);
      Int  blkHeight  = (height >> componentScaleY);
      Int  blkXPos    = (xPos   >> componentScaleX);
      Int  blkYPos    = (yPos   >> componentScaleY);

      Int  srcStride  = srcYuv->getStride(component);
      Pel* srcBlk     = srcYuv->getAddr(component) + blkYPos*srcStride + blkXPos;

      Int  resStride  = resYuv->getStride(component);
      Pel* resBlk     = resYuv->getAddr(component) + blkYPos*resStride + blkXPos;

      offsetBlock( pPic->getPicSym()->getSPS().getBitDepth(toChannelType(component)), ctbOffset.typeIdc, ctbOffset.offset
                  , srcBlk, resBlk, srcStride, resStride, blkWidth, blkHeight
                  , isLeftAvail, isRightAvail
                  , isAboveAvail, isBelowAvail
                  , isAboveLeftAvail, isAboveRightAvail
                  , isBelowLeftAvail, isBelowRightAvail
                  );
    }
  } //compIdx

}


Void TComSampleAdaptiveOffset::SAOProcess(TComPic* pDecPic)
{
  const Int numberOfComponents = getNumberValidComponents(m_chromaFormatIDC);
  Bool bAllDisabled=true;
  for(Int compIdx = 0; compIdx < numberOfComponents; compIdx++)
  {
    if (m_picSAOEnabled[compIdx])
    {
      bAllDisabled=false;
    }
  }
  if (bAllDisabled)
  {
    return;
  }

  TComPicYuv* resYuv = pDecPic->getPicYuvRec();
  TComPicYuv* srcYuv = m_tempPicYuv;
  resYuv->copyToPic(srcYuv);
  for(Int ctuRsAddr= 0; ctuRsAddr < m_numCTUsPic; ctuRsAddr++)
  {
    offsetCTU(ctuRsAddr, srcYuv, resYuv, (pDecPic->getPicSym()->getSAOBlkParam())[ctuRsAddr], pDecPic);
  } //ctu
}


/** PCM LF disable process.
 * \param pcPic picture (TComPic) pointer
 *
 * \note Replace filtered sample values of PCM mode blocks with the transmitted and reconstructed ones.
 */
Void TComSampleAdaptiveOffset::PCMLFDisableProcess (TComPic* pcPic)
{
  xPCMRestoration(pcPic);
}

/** Picture-level PCM restoration.
 * \param pcPic picture (TComPic) pointer
 */
Void TComSampleAdaptiveOffset::xPCMRestoration(TComPic* pcPic)
{
  Bool  bPCMFilter = (pcPic->getSlice(0)->getSPS()->getUsePCM() && pcPic->getSlice(0)->getSPS()->getPCMFilterDisableFlag())? true : false;

  if(bPCMFilter || pcPic->getSlice(0)->getPPS()->getTransquantBypassEnabledFlag())
  {
    for( UInt ctuRsAddr = 0; ctuRsAddr < pcPic->getNumberOfCtusInFrame() ; ctuRsAddr++ )
    {
      TComDataCU* pcCU = pcPic->getCtu(ctuRsAddr);

      xPCMCURestoration(pcCU, 0, 0);
    }
  }
}

/** PCM CU restoration.
 * \param pcCU            pointer to current CU
 * \param uiAbsZorderIdx  part index
 * \param uiDepth         CU depth
 */
Void TComSampleAdaptiveOffset::xPCMCURestoration ( TComDataCU* pcCU, UInt uiAbsZorderIdx, UInt uiDepth )
{
  TComPic* pcPic     = pcCU->getPic();
  UInt uiCurNumParts = pcPic->getNumPartitionsInCtu() >> (uiDepth<<1);
  UInt uiQNumParts   = uiCurNumParts>>2;

  // go to sub-CU
  if( pcCU->getDepth(uiAbsZorderIdx) > uiDepth )
  {
    for ( UInt uiPartIdx = 0; uiPartIdx < 4; uiPartIdx++, uiAbsZorderIdx+=uiQNumParts )
    {
      UInt uiLPelX   = pcCU->getCUPelX() + g_auiRasterToPelX[ g_auiZscanToRaster[uiAbsZorderIdx] ];
      UInt uiTPelY   = pcCU->getCUPelY() + g_auiRasterToPelY[ g_auiZscanToRaster[uiAbsZorderIdx] ];
      if( ( uiLPelX < pcCU->getSlice()->getSPS()->getPicWidthInLumaSamples() ) && ( uiTPelY < pcCU->getSlice()->getSPS()->getPicHeightInLumaSamples() ) )
      {
        xPCMCURestoration( pcCU, uiAbsZorderIdx, uiDepth+1 );
      }
    }
    return;
  }

  // restore PCM samples
  if ((pcCU->getIPCMFlag(uiAbsZorderIdx)&& pcPic->getSlice(0)->getSPS()->getPCMFilterDisableFlag()) || pcCU->isLosslessCoded( uiAbsZorderIdx))
  {
    const UInt numComponents=pcPic->getNumberValidComponents();
    for(UInt comp=0; comp<numComponents; comp++)
    {
      xPCMSampleRestoration (pcCU, uiAbsZorderIdx, uiDepth, ComponentID(comp));
    }
  }
}

/** PCM sample restoration.
 * \param pcCU           pointer to current CU
 * \param uiAbsZorderIdx part index
 * \param uiDepth        CU depth
 * \param compID         texture component type
 */
Void TComSampleAdaptiveOffset::xPCMSampleRestoration (TComDataCU* pcCU, UInt uiAbsZorderIdx, UInt uiDepth, const ComponentID compID)
{
        TComPicYuv* pcPicYuvRec = pcCU->getPic()->getPicYuvRec();
        UInt uiPcmLeftShiftBit;
  const UInt uiMinCoeffSize = pcCU->getPic()->getMinCUWidth()*pcCU->getPic()->getMinCUHeight();
  const UInt csx=pcPicYuvRec->getComponentScaleX(compID);
  const UInt csy=pcPicYuvRec->getComponentScaleY(compID);
  const UInt uiOffset   = (uiMinCoeffSize*uiAbsZorderIdx)>>(csx+csy);

        Pel *piSrc = pcPicYuvRec->getAddr(compID, pcCU->getCtuRsAddr(), uiAbsZorderIdx);
  const Pel *piPcm = pcCU->getPCMSample(compID) + uiOffset;
  const UInt uiStride  = pcPicYuvRec->getStride(compID);
  const TComSPS &sps = *(pcCU->getSlice()->getSPS());
  const UInt uiWidth  = ((sps.getMaxCUWidth()  >> uiDepth) >> csx);
  const UInt uiHeight = ((sps.getMaxCUHeight() >> uiDepth) >> csy);

  if ( pcCU->isLosslessCoded(uiAbsZorderIdx) && !pcCU->getIPCMFlag(uiAbsZorderIdx) )
  {
    uiPcmLeftShiftBit = 0;
  }
  else
  {
    uiPcmLeftShiftBit = sps.getBitDepth(toChannelType(compID)) - sps.getPCMBitDepth(toChannelType(compID));
  }

  for(UInt uiY = 0; uiY < uiHeight; uiY++ )
  {
    for(UInt uiX = 0; uiX < uiWidth; uiX++ )
    {
      piSrc[uiX] = (piPcm[uiX] << uiPcmLeftShiftBit);
    }
    piPcm += uiWidth;
    piSrc += uiStride;
  }
}

//! \}
