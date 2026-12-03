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

/** \file     TComUpsampleFilter.h
    \brief    Upsampling filter for inter-layer reference picture resampling (SHVC, Annex H)
*/

#ifndef __TCOMUPSAMPLEFILTER__
#define __TCOMUPSAMPLEFILTER__

#include "CommonDef.h"

#if SVC_EXTENSION

#include "TComPic.h"
#include "TComYuv.h"
#include "TComDataCU.h"

#define NTAPS_US_LUMA        8  ///< Number of luma filter taps for upsampling
#define NTAPS_US_CHROMA      4  ///< Number of chroma filter taps for upsampling
#define US_FILTER_PREC       6  ///< Log2 of sum of filter tap values

class TComUpsampleFilter
{
private:
  static const Int m_lumaFixedFilter  [16][NTAPS_US_LUMA];   ///< Fixed luma filter (1.5x and 2x scalability)
  static const Int m_chromaFixedFilter[16][NTAPS_US_CHROMA]; ///< Fixed chroma filter (1.5x scalability)

  Int m_lumaFilter  [16][NTAPS_US_LUMA];
  Int m_chromaFilter[16][NTAPS_US_CHROMA];

  static inline Int sumLumaHor( Pel* pel, Int* coeff )
  {
    return ( pel[0]*coeff[0] + pel[1]*coeff[1] + pel[2]*coeff[2] + pel[3]*coeff[3]
           + pel[4]*coeff[4] + pel[5]*coeff[5] + pel[6]*coeff[6] + pel[7]*coeff[7] );
  }

  static inline Int sumChromaHor( Pel* pel, Int* coeff )
  {
    return ( pel[0]*coeff[0] + pel[1]*coeff[1] + pel[2]*coeff[2] + pel[3]*coeff[3] );
  }

  static inline Int sumLumaVer( Pel* pel, Int* coeff, Int stride )
  {
    return ( pel[0]*coeff[0] + pel[stride]*coeff[1] + pel[2*stride]*coeff[2] + pel[3*stride]*coeff[3]
           + pel[4*stride]*coeff[4] + pel[5*stride]*coeff[5] + pel[6*stride]*coeff[6] + pel[7*stride]*coeff[7] );
  }

  static inline Int sumChromaVer( Pel* pel, Int* coeff, Int stride )
  {
    return ( pel[0]*coeff[0] + pel[stride]*coeff[1] + pel[2*stride]*coeff[2] + pel[3*stride]*coeff[3] );
  }

public:
  TComUpsampleFilter(void);
  ~TComUpsampleFilter(void);

  Void upsampleBasePic( TComSlice* currSlice, UInt refLayerIdc, TComPicYuv* pcUsPic,
                        TComPicYuv* pcBasePic, TComPicYuv* pcTempPic,
                        const Int refBitDepthLuma, const Int refBitDepthChroma );
};

#endif // SVC_EXTENSION

#endif // __TCOMUPSAMPLEFILTER__
