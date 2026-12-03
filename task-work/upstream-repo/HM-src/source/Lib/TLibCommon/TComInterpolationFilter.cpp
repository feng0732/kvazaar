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

/**
 * \file
 * \brief Implementation of TComInterpolationFilter class
 */

// ====================================================================================================================
// Includes
// ====================================================================================================================

#include "TComRom.h"
#include "TComInterpolationFilter.h"
#include <assert.h>
#include <cstring>

#include "TComChromaFormat.h"

#if (defined __ARM_NEON || defined __aarch64__) && HM_ENABLE_NEON
#define TCOM_IF_HAVE_NEON 1
#include <arm_neon.h>
#elif VECTOR_CODING__INTERPOLATION_FILTER && (RExt__HIGH_BIT_DEPTH_SUPPORT==0)
#define TCOM_IF_HAVE_NEON 0
#include <emmintrin.h>
#else
#define TCOM_IF_HAVE_NEON 0
#endif

// x86 vector path for the 32-bit Pel (RExt__HIGH_BIT_DEPTH_SUPPORT) build. Needs SSE4.1 for 32-bit multiplies and min/max.
#if !TCOM_IF_HAVE_NEON && VECTOR_CODING__INTERPOLATION_FILTER && RExt__HIGH_BIT_DEPTH_SUPPORT && defined __SSE4_1__
#define TCOM_IF_HAVE_SSE41_HBD 1
#include <smmintrin.h>
#else
#define TCOM_IF_HAVE_SSE41_HBD 0
#endif

//! \ingroup TLibCommon
//! \{

// ====================================================================================================================
// Tables
// ====================================================================================================================

const TFilterCoeff TComInterpolationFilter::m_lumaFilter[LUMA_INTERPOLATION_FILTER_SUB_SAMPLE_POSITIONS][NTAPS_LUMA] =
{
  {  0, 0,   0, 64,  0,   0, 0,  0 },
  { -1, 4, -10, 58, 17,  -5, 1,  0 },
  { -1, 4, -11, 40, 40, -11, 4, -1 },
  {  0, 1,  -5, 17, 58, -10, 4, -1 }
};

const TFilterCoeff TComInterpolationFilter::m_chromaFilter[CHROMA_INTERPOLATION_FILTER_SUB_SAMPLE_POSITIONS][NTAPS_CHROMA] =
{
  {  0, 64,  0,  0 },
  { -2, 58, 10, -2 },
  { -4, 54, 16, -2 },
  { -6, 46, 28, -4 },
  { -4, 36, 36, -4 },
  { -4, 28, 46, -6 },
  { -2, 16, 54, -4 },
  { -2, 10, 58, -2 }
};

#if RExt__HIGH_BIT_DEPTH_SUPPORT
#if TCOM_IF_HAVE_NEON
inline int32x4_t neonInterpolateLuma4_highbit(const Pel *src, Int cStride, const int32x4_t *coeff, int32x4_t vOffset, int32x4_t vNegShift)
{
  int32x4_t sum = vOffset;
  for (Int n = 0; n < 8; n++) {
    int32x4_t pix = vld1q_s32(src);
    sum = vmlaq_s32(sum, pix, coeff[n]);
    src += cStride;
  }
  return vshlq_s32(sum, vNegShift);
}

inline void neonInterpolateLuma8_highbit(const Pel *src, Int cStride, const int32x4_t *coeff, int32x4_t vOffset, int32x4_t vNegShift, int32x4_t &f0, int32x4_t &f1)
{
  f0 = vOffset;
  f1 = vOffset;
  for (Int n = 0; n < 8; n++) {
    int32x4_t pix0 = vld1q_s32(src);
    int32x4_t pix1 = vld1q_s32(src + 4);
    f0 = vmlaq_s32(f0, pix0, coeff[n]);
    f1 = vmlaq_s32(f1, pix1, coeff[n]);
    src += cStride;
  }
  f0 = vshlq_s32(f0, vNegShift);
  f1 = vshlq_s32(f1, vNegShift);
}

inline int32x4_t neonInterpolateChroma4_highbit(const Pel *src, Int cStride, const int32x4_t *coeff, int32x4_t vOffset, int32x4_t vNegShift)
{
  int32x4_t sum = vOffset;
  for (Int n = 0; n < 4; n++) {
    int32x4_t pix = vld1q_s32(src);
    sum = vmlaq_s32(sum, pix, coeff[n]);
    src += cStride;
  }
  return vshlq_s32(sum, vNegShift);
}

inline void neonInterpolateChroma8_highbit(const Pel *src, Int cStride, const int32x4_t *coeff, int32x4_t vOffset, int32x4_t vNegShift, int32x4_t &f0, int32x4_t &f1)
{
  f0 = vOffset;
  f1 = vOffset;
  for (Int n = 0; n < 4; n++) {
    int32x4_t pix0 = vld1q_s32(src);
    int32x4_t pix1 = vld1q_s32(src + 4);
    f0 = vmlaq_s32(f0, pix0, coeff[n]);
    f1 = vmlaq_s32(f1, pix1, coeff[n]);
    src += cStride;
  }
  f0 = vshlq_s32(f0, vNegShift);
  f1 = vshlq_s32(f1, vNegShift);
}

inline int32x4_t neonInterpolateLuma2P4_highbit(const Pel *src, Int cStride, const int32x4_t *coeff, int32x4_t vOffset, int32x4_t vNegShift)
{
  int32x4_t sum = vOffset;
  for (Int n = 0; n < 2; n++) {
    int32x4_t pix = vld1q_s32(src);
    sum = vmlaq_s32(sum, pix, coeff[n]);
    src += cStride;
  }
  return vshlq_s32(sum, vNegShift);
}

inline void neonInterpolateLuma2P8_highbit(const Pel *src, Int cStride, const int32x4_t *coeff, int32x4_t vOffset, int32x4_t vNegShift, int32x4_t &f0, int32x4_t &f1)
{
  f0 = vOffset;
  f1 = vOffset;
  for (Int n = 0; n < 2; n++) {
    int32x4_t pix0 = vld1q_s32(src);
    int32x4_t pix1 = vld1q_s32(src + 4);
    f0 = vmlaq_s32(f0, pix0, coeff[n]);
    f1 = vmlaq_s32(f1, pix1, coeff[n]);
    src += cStride;
  }
  f0 = vshlq_s32(f0, vNegShift);
  f1 = vshlq_s32(f1, vNegShift);
}
#endif
#endif

#if VECTOR_CODING__INTERPOLATION_FILTER && (RExt__HIGH_BIT_DEPTH_SUPPORT==0)
#if TCOM_IF_HAVE_NEON
inline int16x4_t neonInterpolateLuma4( Short const *src , Int srcStride , const int16x4_t *neonCoeff , int32x4_t vOffset , int32x4_t vNegShift )
{
  int32x4_t sum = vOffset;
  for( Int n = 0 ; n < 8 ; n++ )
  {
    int16x4_t pix = vld1_s16( src );
    sum = vmlal_s16( sum , pix , neonCoeff[n] );
    src += srcStride;
  }
  sum = vshlq_s32( sum , vNegShift );
  return vqmovn_s32( sum );
}

inline int16x4_t neonInterpolateChroma4( Short const *src , Int srcStride , const int16x4_t *neonCoeff , int32x4_t vOffset , int32x4_t vNegShift )
{
  int32x4_t sum = vOffset;
  for( Int n = 0 ; n < 4 ; n++ )
  {
    int16x4_t pix = vld1_s16( src );
    sum = vmlal_s16( sum , pix , neonCoeff[n] );
    src += srcStride;
  }
  sum = vshlq_s32( sum , vNegShift );
  return vqmovn_s32( sum );
}

inline int16x8_t neonInterpolateLuma8( Short const *src , Int srcStride , const int16x8_t *neonCoeff , int32x4_t vOffset , int32x4_t vNegShift )
{
  int32x4_t sumLo = vOffset;
  int32x4_t sumHi = vOffset;
  for( Int n = 0 ; n < 8 ; n++ )
  {
    int16x8_t pix = vld1q_s16( src );
#if defined(__aarch64__)
    sumLo = vmlal_s16( sumLo , vget_low_s16( pix ) , vget_low_s16( neonCoeff[n] ) );
    sumHi = vmlal_high_s16( sumHi , pix , neonCoeff[n] );
#else
    sumLo = vmlal_s16( sumLo , vget_low_s16( pix ) , vget_low_s16( neonCoeff[n] ) );
    sumHi = vmlal_s16( sumHi , vget_high_s16( pix ) , vget_high_s16( neonCoeff[n] ) );
#endif
    src += srcStride;
  }
  sumLo = vshlq_s32( sumLo , vNegShift );
  sumHi = vshlq_s32( sumHi , vNegShift );
  return vcombine_s16( vqmovn_s32( sumLo ) , vqmovn_s32( sumHi ) );
}

inline void neonInterpolateLuma16( Short const *src , Int srcStride , const int16x8_t *neonCoeff , int32x4_t vOffset , int32x4_t vNegShift , int16x8_t &out0 , int16x8_t &out1 )
{
  int32x4_t sum0_lo = vOffset;
  int32x4_t sum0_hi = vOffset;
  int32x4_t sum1_lo = vOffset;
  int32x4_t sum1_hi = vOffset;
  for( Int n = 0 ; n < 8 ; n++ )
  {
    int16x8_t pix0 = vld1q_s16( src + 0 );
    int16x8_t pix1 = vld1q_s16( src + 8 );
#if defined(__aarch64__)
    sum0_lo = vmlal_s16( sum0_lo , vget_low_s16( pix0 ) , vget_low_s16( neonCoeff[n] ) );
    sum0_hi = vmlal_high_s16( sum0_hi , pix0 , neonCoeff[n] );
    sum1_lo = vmlal_s16( sum1_lo , vget_low_s16( pix1 ) , vget_low_s16( neonCoeff[n] ) );
    sum1_hi = vmlal_high_s16( sum1_hi , pix1 , neonCoeff[n] );
#else
    sum0_lo = vmlal_s16( sum0_lo , vget_low_s16( pix0 ) , vget_low_s16( neonCoeff[n] ) );
    sum0_hi = vmlal_s16( sum0_hi , vget_high_s16( pix0 ) , vget_high_s16( neonCoeff[n] ) );
    sum1_lo = vmlal_s16( sum1_lo , vget_low_s16( pix1 ) , vget_low_s16( neonCoeff[n] ) );
    sum1_hi = vmlal_s16( sum1_hi , vget_high_s16( pix1 ) , vget_high_s16( neonCoeff[n] ) );
#endif
    src += srcStride;
  }
  sum0_lo = vshlq_s32( sum0_lo , vNegShift );
  sum0_hi = vshlq_s32( sum0_hi , vNegShift );
  sum1_lo = vshlq_s32( sum1_lo , vNegShift );
  sum1_hi = vshlq_s32( sum1_hi , vNegShift );
  out0 = vcombine_s16( vqmovn_s32( sum0_lo ) , vqmovn_s32( sum0_hi ) );
  out1 = vcombine_s16( vqmovn_s32( sum1_lo ) , vqmovn_s32( sum1_hi ) );
}

inline void neonInterpolateLuma2P16( Short const *src , Int srcStride , const int16x8_t *neonCoeff , int32x4_t vOffset , int32x4_t vNegShift , int16x8_t &out0 , int16x8_t &out1 )
{
  int32x4_t sum0_lo = vOffset;
  int32x4_t sum0_hi = vOffset;
  int32x4_t sum1_lo = vOffset;
  int32x4_t sum1_hi = vOffset;
  for( Int n = 0 ; n < 2 ; n++ )
  {
    int16x8_t pix0 = vld1q_s16( src + 0 );
    int16x8_t pix1 = vld1q_s16( src + 8 );
#if defined(__aarch64__)
    sum0_lo = vmlal_s16( sum0_lo , vget_low_s16( pix0 ) , vget_low_s16( neonCoeff[n] ) );
    sum0_hi = vmlal_high_s16( sum0_hi , pix0 , neonCoeff[n] );
    sum1_lo = vmlal_s16( sum1_lo , vget_low_s16( pix1 ) , vget_low_s16( neonCoeff[n] ) );
    sum1_hi = vmlal_high_s16( sum1_hi , pix1 , neonCoeff[n] );
#else
    sum0_lo = vmlal_s16( sum0_lo , vget_low_s16( pix0 ) , vget_low_s16( neonCoeff[n] ) );
    sum0_hi = vmlal_s16( sum0_hi , vget_high_s16( pix0 ) , vget_high_s16( neonCoeff[n] ) );
    sum1_lo = vmlal_s16( sum1_lo , vget_low_s16( pix1 ) , vget_low_s16( neonCoeff[n] ) );
    sum1_hi = vmlal_s16( sum1_hi , vget_high_s16( pix1 ) , vget_high_s16( neonCoeff[n] ) );
#endif
    src += srcStride;
  }
  sum0_lo = vshlq_s32( sum0_lo , vNegShift );
  sum0_hi = vshlq_s32( sum0_hi , vNegShift );
  sum1_lo = vshlq_s32( sum1_lo , vNegShift );
  sum1_hi = vshlq_s32( sum1_hi , vNegShift );
  out0 = vcombine_s16( vqmovn_s32( sum0_lo ) , vqmovn_s32( sum0_hi ) );
  out1 = vcombine_s16( vqmovn_s32( sum1_lo ) , vqmovn_s32( sum1_hi ) );
}

inline int16x8_t neonInterpolateLuma2P8( Short const *src , Int srcStride , const int16x8_t *neonCoeff , int32x4_t vOffset , int32x4_t vNegShift )
{
  int32x4_t sumLo = vOffset;
  int32x4_t sumHi = vOffset;
  for( Int n = 0 ; n < 2 ; n++ )
  {
    int16x8_t pix = vld1q_s16( src );
#if defined(__aarch64__)
    sumLo = vmlal_s16( sumLo , vget_low_s16( pix ) , vget_low_s16( neonCoeff[n] ) );
    sumHi = vmlal_high_s16( sumHi , pix , neonCoeff[n] );
#else
    sumLo = vmlal_s16( sumLo , vget_low_s16( pix ) , vget_low_s16( neonCoeff[n] ) );
    sumHi = vmlal_s16( sumHi , vget_high_s16( pix ) , vget_high_s16( neonCoeff[n] ) );
#endif
    src += srcStride;
  }
  sumLo = vshlq_s32( sumLo , vNegShift );
  sumHi = vshlq_s32( sumHi , vNegShift );
  return vcombine_s16( vqmovn_s32( sumLo ) , vqmovn_s32( sumHi ) );
}

inline int16x4_t neonInterpolateLuma2P4( Short const *src , Int srcStride , const int16x4_t *neonCoeff , int32x4_t vOffset , int32x4_t vNegShift )
{
  int32x4_t sum = vOffset;
  for( Int n = 0 ; n < 2 ; n++ )
  {
    int16x4_t pix = vld1_s16( src );
    sum = vmlal_s16( sum , pix , neonCoeff[n] );
    src += srcStride;
  }
  sum = vshlq_s32( sum , vNegShift );
  return vqmovn_s32( sum );
}

inline int16x8_t neonClip3( int16x8_t vMin , int16x8_t vMax , int16x8_t vPix )
{
  return vminq_s16( vmaxq_s16( vPix , vMin ) , vMax );
}

inline int16x4_t neonClip3_4( int16x4_t vMin , int16x4_t vMax , int16x4_t vPix )
{
  return vmin_s16( vmax_s16( vPix , vMin ) , vMax );
}

#else
inline __m128i simdInterpolateLuma4( Short const *src , Int srcStride , __m128i *mmCoeff , const __m128i & mmOffset , Int shift )
{
  __m128i sumHi = _mm_setzero_si128();
  __m128i sumLo = _mm_setzero_si128();
  for( Int n = 0 ; n < 8 ; n++ )
  {
    __m128i mmPix = _mm_loadl_epi64( ( __m128i* )src );
    __m128i hi = _mm_mulhi_epi16( mmPix , mmCoeff[n] );
    __m128i lo = _mm_mullo_epi16( mmPix , mmCoeff[n] );
    sumHi = _mm_add_epi32( sumHi , _mm_unpackhi_epi16( lo , hi ) );
    sumLo = _mm_add_epi32( sumLo , _mm_unpacklo_epi16( lo , hi ) );
    src += srcStride;
  }
  sumHi = _mm_srai_epi32( _mm_add_epi32( sumHi , mmOffset ) , shift );
  sumLo = _mm_srai_epi32( _mm_add_epi32( sumLo , mmOffset ) , shift );
  return( _mm_packs_epi32( sumLo , sumHi ) );
}

inline __m128i simdInterpolateChroma4( Short const *src , Int srcStride , __m128i *mmCoeff , const __m128i & mmOffset , Int shift )
{
  __m128i sumHi = _mm_setzero_si128();
  __m128i sumLo = _mm_setzero_si128();
  for( Int n = 0 ; n < 4 ; n++ )
  {
    __m128i mmPix = _mm_loadl_epi64( ( __m128i* )src );
    __m128i hi = _mm_mulhi_epi16( mmPix , mmCoeff[n] );
    __m128i lo = _mm_mullo_epi16( mmPix , mmCoeff[n] );
    sumHi = _mm_add_epi32( sumHi , _mm_unpackhi_epi16( lo , hi ) );
    sumLo = _mm_add_epi32( sumLo , _mm_unpacklo_epi16( lo , hi ) );
    src += srcStride;
  }
  sumHi = _mm_srai_epi32( _mm_add_epi32( sumHi , mmOffset ) , shift );
  sumLo = _mm_srai_epi32( _mm_add_epi32( sumLo , mmOffset ) , shift );
  return( _mm_packs_epi32( sumLo , sumHi ) );
}

inline __m128i simdInterpolateLuma8( Short const *src , Int srcStride , __m128i *mmCoeff , const __m128i & mmOffset , Int shift )
{
  __m128i sumHi = _mm_setzero_si128();
  __m128i sumLo = _mm_setzero_si128();
  for( Int n = 0 ; n < 8 ; n++ )
  {
    __m128i mmPix = _mm_loadu_si128( ( __m128i* )src );
    __m128i hi = _mm_mulhi_epi16( mmPix , mmCoeff[n] );
    __m128i lo = _mm_mullo_epi16( mmPix , mmCoeff[n] );
    sumHi = _mm_add_epi32( sumHi , _mm_unpackhi_epi16( lo , hi ) );
    sumLo = _mm_add_epi32( sumLo , _mm_unpacklo_epi16( lo , hi ) );
    src += srcStride;
  }
  sumHi = _mm_srai_epi32( _mm_add_epi32( sumHi , mmOffset ) , shift );
  sumLo = _mm_srai_epi32( _mm_add_epi32( sumLo , mmOffset ) , shift );
  return( _mm_packs_epi32( sumLo , sumHi ) );
}

inline __m128i simdInterpolateLuma2P8( Short const *src , Int srcStride , __m128i *mmCoeff , const __m128i & mmOffset , Int shift )
{
  __m128i sumHi = _mm_setzero_si128();
  __m128i sumLo = _mm_setzero_si128();
  for( Int n = 0 ; n < 2 ; n++ )
  {
    __m128i mmPix = _mm_loadu_si128( ( __m128i* )src );
    __m128i hi = _mm_mulhi_epi16( mmPix , mmCoeff[n] );
    __m128i lo = _mm_mullo_epi16( mmPix , mmCoeff[n] );
    sumHi = _mm_add_epi32( sumHi , _mm_unpackhi_epi16( lo , hi ) );
    sumLo = _mm_add_epi32( sumLo , _mm_unpacklo_epi16( lo , hi ) );
    src += srcStride;
  }
  sumHi = _mm_srai_epi32( _mm_add_epi32( sumHi , mmOffset ) , shift );
  sumLo = _mm_srai_epi32( _mm_add_epi32( sumLo , mmOffset ) , shift );
  return( _mm_packs_epi32( sumLo , sumHi ) );
}

inline __m128i simdInterpolateLuma2P4( Short const *src , Int srcStride , __m128i *mmCoeff , const __m128i & mmOffset , Int shift )
{
  __m128i sumHi = _mm_setzero_si128();
  __m128i sumLo = _mm_setzero_si128();
  for( Int n = 0 ; n < 2 ; n++ )
  {
    __m128i mmPix = _mm_loadl_epi64( ( __m128i* )src );
    __m128i hi = _mm_mulhi_epi16( mmPix , mmCoeff[n] );
    __m128i lo = _mm_mullo_epi16( mmPix , mmCoeff[n] );
    sumHi = _mm_add_epi32( sumHi , _mm_unpackhi_epi16( lo , hi ) );
    sumLo = _mm_add_epi32( sumLo , _mm_unpacklo_epi16( lo , hi ) );
    src += srcStride;
  }
  sumHi = _mm_srai_epi32( _mm_add_epi32( sumHi , mmOffset ) , shift );
  sumLo = _mm_srai_epi32( _mm_add_epi32( sumLo , mmOffset ) , shift );
  return( _mm_packs_epi32( sumLo , sumHi ) );
}

inline __m128i simdClip3( __m128i mmMin , __m128i mmMax , __m128i mmPix )
{
  __m128i mmMask = _mm_cmpgt_epi16( mmPix , mmMin );
  mmPix = _mm_or_si128( _mm_and_si128( mmMask , mmPix ) , _mm_andnot_si128( mmMask , mmMin ) );
  mmMask = _mm_cmplt_epi16( mmPix , mmMax );
  mmPix = _mm_or_si128( _mm_and_si128( mmMask , mmPix ) , _mm_andnot_si128( mmMask , mmMax ) );
  return( mmPix );
}
#endif
#endif

// ====================================================================================================================
// Private member functions
// ====================================================================================================================

/**
 * \brief Apply unit FIR filter to a block of samples
 *
 * \param bitDepth   bitDepth of samples
 * \param src        Pointer to source samples
 * \param srcStride  Stride of source samples
 * \param dst        Pointer to destination samples
 * \param dstStride  Stride of destination samples
 * \param width      Width of block
 * \param height     Height of block
 * \param isFirst    Flag indicating whether it is the first filtering operation
 * \param isLast     Flag indicating whether it is the last filtering operation
 */
Void TComInterpolationFilter::filterCopy(Int bitDepth, const Pel *src, Int srcStride, Pel *dst, Int dstStride, Int width, Int height, Bool isFirst, Bool isLast)
{
  Int row, col;

  if ( isFirst == isLast )
  {
    for (row = 0; row < height; row++)
    {
      ::memcpy( dst, src, width * sizeof(Pel) );
      src += srcStride;
      dst += dstStride;
    }
  }
  else if ( isFirst )
  {
    const Int shift = std::max<Int>(2, (IF_INTERNAL_PREC - bitDepth));
#if TCOM_IF_HAVE_NEON
#if RExt__HIGH_BIT_DEPTH_SUPPORT
    const int32x4_t vOffset = vdupq_n_s32( (int32_t)IF_INTERNAL_OFFS );
    const int32x4_t vShift  = vdupq_n_s32( (int32_t)shift );
    for (row = 0; row < height; row++)
    {
      col = 0;
      for (; col + 8 <= width; col += 8)
      {
        int32x4_t s0 = vld1q_s32( src + col + 0 );
        int32x4_t s1 = vld1q_s32( src + col + 4 );
        vst1q_s32( dst + col + 0, vsubq_s32( vshlq_s32( s0, vShift ), vOffset ) );
        vst1q_s32( dst + col + 4, vsubq_s32( vshlq_s32( s1, vShift ), vOffset ) );
      }
      for (; col + 4 <= width; col += 4)
      {
        int32x4_t s = vld1q_s32( src + col );
        vst1q_s32( dst + col, vsubq_s32( vshlq_s32( s, vShift ), vOffset ) );
      }
      for (; col < width; col++)
      {
        Pel val = leftShift_round(src[col], shift);
        dst[col] = val - (Pel)IF_INTERNAL_OFFS;
      }
      src += srcStride;
      dst += dstStride;
    }
#else
    const int16x8_t vOffset = vdupq_n_s16( (int16_t)IF_INTERNAL_OFFS );
    const int16x8_t vShift = vdupq_n_s16( (int16_t)shift );
    const int16x4_t vOffset4 = vget_low_s16( vOffset );
    const int16x4_t vShift4 = vget_low_s16( vShift );
    for (row = 0; row < height; row++)
    {
      col = 0;
      for (; col + 16 <= width; col += 16)
      {
        int16x8_t s0 = vld1q_s16( src + col + 0 );
        int16x8_t s1 = vld1q_s16( src + col + 8 );
        vst1q_s16( dst + col + 0, vsubq_s16( vshlq_s16( s0, vShift ), vOffset ) );
        vst1q_s16( dst + col + 8, vsubq_s16( vshlq_s16( s1, vShift ), vOffset ) );
      }
      for (; col + 8 <= width; col += 8)
      {
        int16x8_t s = vld1q_s16( src + col );
        vst1q_s16( dst + col, vsubq_s16( vshlq_s16( s, vShift ), vOffset ) );
      }
      for (; col + 4 <= width; col += 4)
      {
        int16x4_t s = vld1_s16( src + col );
        vst1_s16( dst + col, vsub_s16( vshl_s16( s, vShift4 ), vOffset4 ) );
      }
      for (; col < width; col++)
      {
        Pel val = leftShift_round(src[col], shift);
        dst[col] = val - (Pel)IF_INTERNAL_OFFS;
      }
      src += srcStride;
      dst += dstStride;
    }
#endif
#elif TCOM_IF_HAVE_SSE41_HBD
    const __m128i vOffset = _mm_set1_epi32( (Int)IF_INTERNAL_OFFS );
    const __m128i vShift  = _mm_cvtsi32_si128( shift );   // shift >= 2, so leftShift_round is a plain left shift
    for (row = 0; row < height; row++)
    {
      col = 0;
      for (; col + 4 <= width; col += 4)
      {
        __m128i s = _mm_loadu_si128( (const __m128i*)( src + col ) );
        _mm_storeu_si128( (__m128i*)( dst + col ), _mm_sub_epi32( _mm_sll_epi32( s, vShift ), vOffset ) );
      }
      for (; col < width; col++)
      {
        Pel val = leftShift_round(src[col], shift);
        dst[col] = val - (Pel)IF_INTERNAL_OFFS;
      }
      src += srcStride;
      dst += dstStride;
    }
#else
    for (row = 0; row < height; row++)
    {
      for (col = 0; col < width; col++)
      {
        Pel val = leftShift_round(src[col], shift);
        dst[col] = val - (Pel)IF_INTERNAL_OFFS;
      }

      src += srcStride;
      dst += dstStride;
    }
#endif
  }
  else
  {
    const Int shift = std::max<Int>(2, (IF_INTERNAL_PREC - bitDepth));

    Pel maxVal = (1 << bitDepth) - 1;
    Pel minVal = 0;
#if TCOM_IF_HAVE_NEON
#if RExt__HIGH_BIT_DEPTH_SUPPORT
    const int32x4_t vOffset   = vdupq_n_s32( (int32_t)IF_INTERNAL_OFFS );
    const int32x4_t vNegShift = vdupq_n_s32( (int32_t)(-shift) );
    const int32x4_t vMin      = vdupq_n_s32( minVal );
    const int32x4_t vMax      = vdupq_n_s32( maxVal );
    for (row = 0; row < height; row++)
    {
      col = 0;
      for (; col + 8 <= width; col += 8)
      {
        int32x4_t s0 = vaddq_s32( vld1q_s32( src + col + 0 ), vOffset );
        int32x4_t s1 = vaddq_s32( vld1q_s32( src + col + 4 ), vOffset );
        s0 = vrshlq_s32( s0, vNegShift );
        s1 = vrshlq_s32( s1, vNegShift );
        s0 = vminq_s32( vmaxq_s32( s0, vMin ), vMax );
        s1 = vminq_s32( vmaxq_s32( s1, vMin ), vMax );
        vst1q_s32( dst + col + 0, s0 );
        vst1q_s32( dst + col + 4, s1 );
      }
      for (; col + 4 <= width; col += 4)
      {
        int32x4_t s = vaddq_s32( vld1q_s32( src + col ), vOffset );
        s = vrshlq_s32( s, vNegShift );
        s = vminq_s32( vmaxq_s32( s, vMin ), vMax );
        vst1q_s32( dst + col, s );
      }
      for (; col < width; col++)
      {
        Pel val = src[ col ];
        val = rightShift_round((val + IF_INTERNAL_OFFS), shift);
        if (val < minVal)
        {
          val = minVal;
        }
        if (val > maxVal)
        {
          val = maxVal;
        }
        dst[col] = val;
      }
      src += srcStride;
      dst += dstStride;
    }
#else
    const int16x8_t vOffset = vdupq_n_s16( (int16_t)IF_INTERNAL_OFFS );
    const int16x8_t vNegShift = vdupq_n_s16( (int16_t)(-shift) );
    const int16x8_t vMin = vdupq_n_s16( minVal );
    const int16x8_t vMax = vdupq_n_s16( maxVal );
    const int16x4_t vOffset4 = vget_low_s16( vOffset );
    const int16x4_t vNegShift4 = vget_low_s16( vNegShift );
    const int16x4_t vMin4 = vget_low_s16( vMin );
    const int16x4_t vMax4 = vget_low_s16( vMax );
    for (row = 0; row < height; row++)
    {
      col = 0;
      for (; col + 16 <= width; col += 16)
      {
        int16x8_t s0 = vaddq_s16( vld1q_s16( src + col + 0 ), vOffset );
        int16x8_t s1 = vaddq_s16( vld1q_s16( src + col + 8 ), vOffset );
        s0 = vrshlq_s16( s0, vNegShift );
        s1 = vrshlq_s16( s1, vNegShift );
        s0 = vminq_s16( vmaxq_s16( s0, vMin ), vMax );
        s1 = vminq_s16( vmaxq_s16( s1, vMin ), vMax );
        vst1q_s16( dst + col + 0, s0 );
        vst1q_s16( dst + col + 8, s1 );
      }
      for (; col + 8 <= width; col += 8)
      {
        int16x8_t s = vaddq_s16( vld1q_s16( src + col ), vOffset );
        s = vrshlq_s16( s, vNegShift );
        s = vminq_s16( vmaxq_s16( s, vMin ), vMax );
        vst1q_s16( dst + col, s );
      }
      for (; col + 4 <= width; col += 4)
      {
        int16x4_t s = vadd_s16( vld1_s16( src + col ), vOffset4 );
        s = vrshl_s16( s, vNegShift4 );
        s = vmin_s16( vmax_s16( s, vMin4 ), vMax4 );
        vst1_s16( dst + col, s );
      }
      for (; col < width; col++)
      {
        Pel val = src[ col ];
        val = rightShift_round((val + IF_INTERNAL_OFFS), shift);
        if (val < minVal)
        {
          val = minVal;
        }
        if (val > maxVal)
        {
          val = maxVal;
        }
        dst[col] = val;
      }

      src += srcStride;
      dst += dstStride;
    }
#endif
#elif TCOM_IF_HAVE_SSE41_HBD
    const __m128i vAdd   = _mm_set1_epi32( (Int)IF_INTERNAL_OFFS + ( 1 << ( shift - 1 ) ) );   // offset and rounding term
    const __m128i vShift = _mm_cvtsi32_si128( shift );
    const __m128i vMin   = _mm_set1_epi32( minVal );
    const __m128i vMax   = _mm_set1_epi32( maxVal );
    for (row = 0; row < height; row++)
    {
      col = 0;
      for (; col + 4 <= width; col += 4)
      {
        __m128i s = _mm_add_epi32( _mm_loadu_si128( (const __m128i*)( src + col ) ), vAdd );
        s = _mm_sra_epi32( s, vShift );
        _mm_storeu_si128( (__m128i*)( dst + col ), _mm_min_epi32( _mm_max_epi32( s, vMin ), vMax ) );
      }
      for (; col < width; col++)
      {
        Pel val = src[ col ];
        val = rightShift_round((val + IF_INTERNAL_OFFS), shift);
        if (val < minVal)
        {
          val = minVal;
        }
        if (val > maxVal)
        {
          val = maxVal;
        }
        dst[col] = val;
      }
      src += srcStride;
      dst += dstStride;
    }
#else
    for (row = 0; row < height; row++)
    {
      for (col = 0; col < width; col++)
      {
        Pel val = src[ col ];
        val = rightShift_round((val + IF_INTERNAL_OFFS), shift);
        if (val < minVal)
        {
          val = minVal;
        }
        if (val > maxVal)
        {
          val = maxVal;
        }
        dst[col] = val;
      }

      src += srcStride;
      dst += dstStride;
    }
#endif
  }
}

/**
 * \brief Apply FIR filter to a block of samples
 *
 * \tparam N          Number of taps
 * \tparam isVertical Flag indicating filtering along vertical direction
 * \tparam isFirst    Flag indicating whether it is the first filtering operation
 * \tparam isLast     Flag indicating whether it is the last filtering operation
 * \param  bitDepth   Bit depth of samples
 * \param  src        Pointer to source samples
 * \param  srcStride  Stride of source samples
 * \param  dst        Pointer to destination samples
 * \param  dstStride  Stride of destination samples
 * \param  width      Width of block
 * \param  height     Height of block
 * \param  coeff      Pointer to filter taps
 */
template<Int N, Bool isVertical, Bool isFirst, Bool isLast>
Void TComInterpolationFilter::filter(Int bitDepth, Pel const *src, Int srcStride, Pel *dst, Int dstStride, Int width, Int height, TFilterCoeff const *coeff)
{
  Int row, col;

  Pel c[8];
  c[0] = coeff[0];
  c[1] = coeff[1];
  if ( N >= 4 )
  {
    c[2] = coeff[2];
    c[3] = coeff[3];
  }
  if ( N >= 6 )
  {
    c[4] = coeff[4];
    c[5] = coeff[5];
  }
  if ( N == 8 )
  {
    c[6] = coeff[6];
    c[7] = coeff[7];
  }

  Int cStride = ( isVertical ) ? srcStride : 1;
  src -= ( N/2 - 1 ) * cStride;

  Int offset;
  Pel maxVal;
  Int headRoom = std::max<Int>(2, (IF_INTERNAL_PREC - bitDepth));
  Int shift    = IF_FILTER_PREC;
  // with the current settings (IF_INTERNAL_PREC = 14 and IF_FILTER_PREC = 6), though headroom can be
  // negative for bit depths greater than 14, shift will remain non-negative for bit depths of 8->20
  assert(shift >= 0);

  if ( isLast )
  {
    shift += (isFirst) ? 0 : headRoom;
    offset = 1 << (shift - 1);
    offset += (isFirst) ? 0 : IF_INTERNAL_OFFS << IF_FILTER_PREC;
    maxVal = (1 << bitDepth) - 1;
  }
  else
  {
    shift -= (isFirst) ? headRoom : 0;
    offset = (isFirst) ? -IF_INTERNAL_OFFS << shift : 0;
    maxVal = 0;
  }

#if RExt__HIGH_BIT_DEPTH_SUPPORT
#if TCOM_IF_HAVE_NEON
  if ( bitDepth <= 16 )
  {
    const int32x4_t vOffset   = vdupq_n_s32( offset );
    const int32x4_t vNegShift = vdupq_n_s32( -shift );
    const int32x4_t vMin      = vdupq_n_s32( 0 );
    const int32x4_t vMax      = vdupq_n_s32( maxVal );

    int32x4_t vCoeff[8];
    for( Int n = 0 ; n < N ; n++ )
      vCoeff[n] = vdupq_n_s32( c[n] );

    if( N == 8 && !( width & 0x07 ) )
    {
      for( row = 0 ; row < height ; row++ )
      {
        for( col = 0 ; col < width ; col += 8 )
        {
          int32x4_t f0, f1;
          neonInterpolateLuma8_highbit( src + col , cStride , vCoeff , vOffset , vNegShift , f0 , f1 );
          if( isLast )
          {
            f0 = vminq_s32( vmaxq_s32( f0, vMin ), vMax );
            f1 = vminq_s32( vmaxq_s32( f1, vMin ), vMax );
          }
          vst1q_s32( dst + col + 0 , f0 );
          vst1q_s32( dst + col + 4 , f1 );
        }
        src += srcStride;
        dst += dstStride;
      }
      return;
    }
    else if( N == 8 && !( width & 0x03 ) )
    {
      for( row = 0 ; row < height ; row++ )
      {
        for( col = 0 ; col < width ; col += 4 )
        {
          int32x4_t filtered = neonInterpolateLuma4_highbit( src + col , cStride , vCoeff , vOffset , vNegShift );
          if( isLast )
          {
            filtered = vminq_s32( vmaxq_s32( filtered, vMin ), vMax );
          }
          vst1q_s32( dst + col , filtered );
        }
        src += srcStride;
        dst += dstStride;
      }
      return;
    }
    else if( N == 4 && !( width & 0x07 ) )
    {
      for( row = 0 ; row < height ; row++ )
      {
        for( col = 0 ; col < width ; col += 8 )
        {
          int32x4_t f0, f1;
          neonInterpolateChroma8_highbit( src + col , cStride , vCoeff , vOffset , vNegShift , f0 , f1 );
          if( isLast )
          {
            f0 = vminq_s32( vmaxq_s32( f0, vMin ), vMax );
            f1 = vminq_s32( vmaxq_s32( f1, vMin ), vMax );
          }
          vst1q_s32( dst + col + 0 , f0 );
          vst1q_s32( dst + col + 4 , f1 );
        }
        src += srcStride;
        dst += dstStride;
      }
      return;
    }
    else if( N == 4 && !( width & 0x03 ) )
    {
      for( row = 0 ; row < height ; row++ )
      {
        for( col = 0 ; col < width ; col += 4 )
        {
          int32x4_t filtered = neonInterpolateChroma4_highbit( src + col , cStride , vCoeff , vOffset , vNegShift );
          if( isLast )
          {
            filtered = vminq_s32( vmaxq_s32( filtered, vMin ), vMax );
          }
          vst1q_s32( dst + col , filtered );
        }
        src += srcStride;
        dst += dstStride;
      }
      return;
    }
    else if( N == 2 && !( width & 0x07 ) )
    {
      for( row = 0 ; row < height ; row++ )
      {
        for( col = 0 ; col < width ; col += 8 )
        {
          int32x4_t f0, f1;
          neonInterpolateLuma2P8_highbit( src + col , cStride , vCoeff , vOffset , vNegShift , f0 , f1 );
          if( isLast )
          {
            f0 = vminq_s32( vmaxq_s32( f0, vMin ), vMax );
            f1 = vminq_s32( vmaxq_s32( f1, vMin ), vMax );
          }
          vst1q_s32( dst + col + 0 , f0 );
          vst1q_s32( dst + col + 4 , f1 );
        }
        src += srcStride;
        dst += dstStride;
      }
      return;
    }
    else if( N == 2 && !( width & 0x03 ) )
    {
      for( row = 0 ; row < height ; row++ )
      {
        for( col = 0 ; col < width ; col += 4 )
        {
          int32x4_t filtered = neonInterpolateLuma2P4_highbit( src + col , cStride , vCoeff , vOffset , vNegShift );
          if( isLast )
          {
            filtered = vminq_s32( vmaxq_s32( filtered, vMin ), vMax );
          }
          vst1q_s32( dst + col , filtered );
        }
        src += srcStride;
        dst += dstStride;
      }
      return;
    }
  }
#elif TCOM_IF_HAVE_SSE41_HBD
  if ( bitDepth <= 16 && !( width & 0x03 ) )
  {
    const __m128i vOffset = _mm_set1_epi32( offset );
    const __m128i vShift  = _mm_cvtsi32_si128( shift );   // shift >= 0 (asserted above); arithmetic right shift
    const __m128i vMin    = _mm_setzero_si128();
    const __m128i vMax    = _mm_set1_epi32( maxVal );

    __m128i vCoeff[N];
    for( Int n = 0 ; n < N ; n++ )
      vCoeff[n] = _mm_set1_epi32( c[n] );

    for( row = 0 ; row < height ; row++ )
    {
      for( col = 0 ; col < width ; col += 8 )
      {
        const Bool two = ( col + 8 <= width );          // width is a multiple of 4, so at most one 4-wide tail
        __m128i f0 = vOffset, f1 = vOffset;
        for( Int n = 0 ; n < N ; n++ )
        {
          f0 = _mm_add_epi32( f0, _mm_mullo_epi32( _mm_loadu_si128( (const __m128i*)( src + col + n * cStride ) ), vCoeff[n] ) );
          if( two )
          {
            f1 = _mm_add_epi32( f1, _mm_mullo_epi32( _mm_loadu_si128( (const __m128i*)( src + col + 4 + n * cStride ) ), vCoeff[n] ) );
          }
        }
        f0 = _mm_sra_epi32( f0, vShift );
        f1 = _mm_sra_epi32( f1, vShift );
        if( isLast )
        {
          f0 = _mm_min_epi32( _mm_max_epi32( f0, vMin ), vMax );
          f1 = _mm_min_epi32( _mm_max_epi32( f1, vMin ), vMax );
        }
        _mm_storeu_si128( (__m128i*)( dst + col ), f0 );
        if( two )
        {
          _mm_storeu_si128( (__m128i*)( dst + col + 4 ), f1 );
        }
      }
      src += srcStride;
      dst += dstStride;
    }
    return;
  }
#endif
#elif VECTOR_CODING__INTERPOLATION_FILTER && (RExt__HIGH_BIT_DEPTH_SUPPORT==0)
  if( bitDepth <= 10 )
  {
#if TCOM_IF_HAVE_NEON
    const int32x4_t vOffset = vdupq_n_s32( offset );
    const int32x4_t vNegShift = vdupq_n_s32( -shift );
    if( N == 8 && !( width & 0x0F ) )
    {
      int16x8_t neonCoeff[8];
      const int16x8_t vMin = vdupq_n_s16( 0 );
      const int16x8_t vMax = vdupq_n_s16( maxVal );
      for( Int n = 0 ; n < 8 ; n++ )
        neonCoeff[n] = vdupq_n_s16( c[n] );
      for( row = 0 ; row < height ; row++ )
      {
        for( col = 0 ; col < width ; col += 16 )
        {
          int16x8_t f0, f1;
          neonInterpolateLuma16( src + col , cStride , neonCoeff , vOffset , vNegShift , f0 , f1 );
          if( isLast )
          {
            f0 = neonClip3( vMin , vMax , f0 );
            f1 = neonClip3( vMin , vMax , f1 );
          }
          vst1q_s16( dst + col + 0 , f0 );
          vst1q_s16( dst + col + 8 , f1 );
        }
        src += srcStride;
        dst += dstStride;
      }
      return;
    }
    else if( N == 8 && !( width & 0x07 ) )
    {
      int16x8_t neonCoeff[8];
      const int16x8_t vMin = vdupq_n_s16( 0 );
      const int16x8_t vMax = vdupq_n_s16( maxVal );
      for( Int n = 0 ; n < 8 ; n++ )
        neonCoeff[n] = vdupq_n_s16( c[n] );
      for( row = 0 ; row < height ; row++ )
      {
        for( col = 0 ; col < width ; col += 8 )
        {
          int16x8_t filtered = neonInterpolateLuma8( src + col , cStride , neonCoeff , vOffset , vNegShift );
          if( isLast )
          {
            filtered = neonClip3( vMin , vMax , filtered );
          }
          vst1q_s16( dst + col , filtered );
        }
        src += srcStride;
        dst += dstStride;
      }
      return;
    }
    else if( N == 8 && !( width & 0x03 ) )
    {
      int16x4_t neonCoeff[8];
      const int16x4_t vMin = vdup_n_s16( 0 );
      const int16x4_t vMax = vdup_n_s16( maxVal );
      for( Int n = 0 ; n < 8 ; n++ )
        neonCoeff[n] = vdup_n_s16( c[n] );
      for( row = 0 ; row < height ; row++ )
      {
        for( col = 0 ; col < width ; col += 4 )
        {
          int16x4_t filtered = neonInterpolateLuma4( src + col , cStride , neonCoeff , vOffset , vNegShift );
          if( isLast )
          {
            filtered = neonClip3_4( vMin , vMax , filtered );
          }
          vst1_s16( dst + col , filtered );
        }
        src += srcStride;
        dst += dstStride;
      }
      return;
    }
    else if( N == 4 && !( width & 0x03 ) )
    {
      int16x4_t neonCoeff[4];
      const int16x4_t vMin = vdup_n_s16( 0 );
      const int16x4_t vMax = vdup_n_s16( maxVal );
      for( Int n = 0 ; n < 4 ; n++ )
        neonCoeff[n] = vdup_n_s16( c[n] );
      for( row = 0 ; row < height ; row++ )
      {
        for( col = 0 ; col < width ; col += 4 )
        {
          int16x4_t filtered = neonInterpolateChroma4( src + col , cStride , neonCoeff , vOffset , vNegShift );
          if( isLast )
          {
            filtered = neonClip3_4( vMin , vMax , filtered );
          }
          vst1_s16( dst + col , filtered );
        }
        src += srcStride;
        dst += dstStride;
      }
      return;
    }
    else if( N == 2 && !( width & 0x0F ) )
    {
      int16x8_t neonCoeff[2];
      const int16x8_t vMin = vdupq_n_s16( 0 );
      const int16x8_t vMax = vdupq_n_s16( maxVal );
      for( Int n = 0 ; n < 2 ; n++ )
        neonCoeff[n] = vdupq_n_s16( c[n] );
      for( row = 0 ; row < height ; row++ )
      {
        for( col = 0 ; col < width ; col += 16 )
        {
          int16x8_t f0, f1;
          neonInterpolateLuma2P16( src + col , cStride , neonCoeff , vOffset , vNegShift , f0 , f1 );
          if( isLast )
          {
            f0 = neonClip3( vMin , vMax , f0 );
            f1 = neonClip3( vMin , vMax , f1 );
          }
          vst1q_s16( dst + col + 0 , f0 );
          vst1q_s16( dst + col + 8 , f1 );
        }
        src += srcStride;
        dst += dstStride;
      }
      return;
    }
    else if( N == 2 && !( width & 0x07 ) )
    {
      int16x8_t neonCoeff[2];
      const int16x8_t vMin = vdupq_n_s16( 0 );
      const int16x8_t vMax = vdupq_n_s16( maxVal );
      for( Int n = 0 ; n < 2 ; n++ )
        neonCoeff[n] = vdupq_n_s16( c[n] );
      for( row = 0 ; row < height ; row++ )
      {
        for( col = 0 ; col < width ; col += 8 )
        {
          int16x8_t filtered = neonInterpolateLuma2P8( src + col , cStride , neonCoeff , vOffset , vNegShift );
          if( isLast )
          {
            filtered = neonClip3( vMin , vMax , filtered );
          }
          vst1q_s16( dst + col , filtered );
        }
        src += srcStride;
        dst += dstStride;
      }
      return;
    }
    else if( N == 2 && !( width & 0x03 ) )
    {
      int16x4_t neonCoeff[2];
      const int16x4_t vMin = vdup_n_s16( 0 );
      const int16x4_t vMax = vdup_n_s16( maxVal );
      for( Int n = 0 ; n < 2 ; n++ )
        neonCoeff[n] = vdup_n_s16( c[n] );
      for( row = 0 ; row < height ; row++ )
      {
        for( col = 0 ; col < width ; col += 4 )
        {
          int16x4_t filtered = neonInterpolateLuma2P4( src + col , cStride , neonCoeff , vOffset , vNegShift );
          if( isLast )
          {
            filtered = neonClip3_4( vMin , vMax , filtered );
          }
          vst1_s16( dst + col , filtered );
        }
        src += srcStride;
        dst += dstStride;
      }
      return;
    }
#else
    if( N == 8 && !( width & 0x07 ) )
    {
      Short minVal = 0;
      __m128i mmOffset = _mm_set1_epi32( offset );
      __m128i mmCoeff[8];
      __m128i mmMin = _mm_set1_epi16( minVal );
      __m128i mmMax = _mm_set1_epi16( maxVal );
      for( Int n = 0 ; n < 8 ; n++ )
        mmCoeff[n] = _mm_set1_epi16( c[n] );
      for( row = 0 ; row < height ; row++ )
      {
        for( col = 0 ; col < width ; col += 8 )
        {
          __m128i mmFiltered = simdInterpolateLuma8( src + col , cStride , mmCoeff , mmOffset , shift );
          if( isLast )
          {
            mmFiltered = simdClip3( mmMin , mmMax , mmFiltered );
          }
          _mm_storeu_si128( ( __m128i * )( dst + col ) , mmFiltered );
        }
        src += srcStride;
        dst += dstStride;
      }
      return;
    }
    else if( N == 8 && !( width & 0x03 ) )
    {
      Short minVal = 0;
      __m128i mmOffset = _mm_set1_epi32( offset );
      __m128i mmCoeff[8];
      __m128i mmMin = _mm_set1_epi16( minVal );
      __m128i mmMax = _mm_set1_epi16( maxVal );
      for( Int n = 0 ; n < 8 ; n++ )
        mmCoeff[n] = _mm_set1_epi16( c[n] );
      for( row = 0 ; row < height ; row++ )
      {
        for( col = 0 ; col < width ; col += 4 )
        {
          __m128i mmFiltered = simdInterpolateLuma4( src + col , cStride , mmCoeff , mmOffset , shift );
          if( isLast )
          {
            mmFiltered = simdClip3( mmMin , mmMax , mmFiltered );
          }
          _mm_storel_epi64( ( __m128i * )( dst + col ) , mmFiltered );
        }
        src += srcStride;
        dst += dstStride;
      }
      return;
    }
    else if( N == 4 && !( width & 0x03 ) )
    {
      Short minVal = 0;
      __m128i mmOffset = _mm_set1_epi32( offset );
      __m128i mmCoeff[8];
      __m128i mmMin = _mm_set1_epi16( minVal );
      __m128i mmMax = _mm_set1_epi16( maxVal );
      for( Int n = 0 ; n < 4 ; n++ )
        mmCoeff[n] = _mm_set1_epi16( c[n] );
      for( row = 0 ; row < height ; row++ )
      {
        for( col = 0 ; col < width ; col += 4 )
        {
          __m128i mmFiltered = simdInterpolateChroma4( src + col , cStride , mmCoeff , mmOffset , shift );
          if( isLast )
          {
            mmFiltered = simdClip3( mmMin , mmMax , mmFiltered );
          }
          _mm_storel_epi64( ( __m128i * )( dst + col ) , mmFiltered );
        }
        src += srcStride;
        dst += dstStride;
      }
      return;
    }
    else if( N == 2 && !( width & 0x07 ) )
    {
      Short minVal = 0;
      __m128i mmOffset = _mm_set1_epi32( offset );
      __m128i mmCoeff[2];
      __m128i mmMin = _mm_set1_epi16( minVal );
      __m128i mmMax = _mm_set1_epi16( maxVal );
      for( Int n = 0 ; n < 2 ; n++ )
        mmCoeff[n] = _mm_set1_epi16( c[n] );
      for( row = 0 ; row < height ; row++ )
      {
        for( col = 0 ; col < width ; col += 8 )
        {
          __m128i mmFiltered = simdInterpolateLuma2P8( src + col , cStride , mmCoeff , mmOffset , shift );
          if( isLast )
          {
            mmFiltered = simdClip3( mmMin , mmMax , mmFiltered );
          }
          _mm_storeu_si128( ( __m128i * )( dst + col ) , mmFiltered );
        }
        src += srcStride;
        dst += dstStride;
      }
      return;
    }
    else if( N == 2 && !( width & 0x03 ) )
    {
      Short minVal = 0;
      __m128i mmOffset = _mm_set1_epi32( offset );
      __m128i mmCoeff[8];
      __m128i mmMin = _mm_set1_epi16( minVal );
      __m128i mmMax = _mm_set1_epi16( maxVal );
      for( Int n = 0 ; n < 2 ; n++ )
        mmCoeff[n] = _mm_set1_epi16( c[n] );
      for( row = 0 ; row < height ; row++ )
      {
        for( col = 0 ; col < width ; col += 4 )
        {
          __m128i mmFiltered = simdInterpolateLuma2P4( src + col , cStride , mmCoeff , mmOffset , shift );
          if( isLast )
          {
            mmFiltered = simdClip3( mmMin , mmMax , mmFiltered );
          }
          _mm_storel_epi64( ( __m128i * )( dst + col ) , mmFiltered );
        }
        src += srcStride;
        dst += dstStride;
      }
      return;
    }
#endif
  }
#endif

  for (row = 0; row < height; row++)
  {
    for (col = 0; col < width; col++)
    {
      Int sum;

      sum  = src[ col + 0 * cStride] * c[0];
      sum += src[ col + 1 * cStride] * c[1];
      if ( N >= 4 )
      {
        sum += src[ col + 2 * cStride] * c[2];
        sum += src[ col + 3 * cStride] * c[3];
      }
      if ( N >= 6 )
      {
        sum += src[ col + 4 * cStride] * c[4];
        sum += src[ col + 5 * cStride] * c[5];
      }
      if ( N == 8 )
      {
        sum += src[ col + 6 * cStride] * c[6];
        sum += src[ col + 7 * cStride] * c[7];
      }

      Pel val = ( sum + offset ) >> shift;
      if ( isLast )
      {
        val = ( val < 0 ) ? 0 : val;
        val = ( val > maxVal ) ? maxVal : val;
      }
      dst[col] = val;
    }

    src += srcStride;
    dst += dstStride;
  }
}

/**
 * \brief Filter a block of samples (horizontal)
 *
 * \tparam N          Number of taps
 * \param  bitDepth   Bit depth of samples
 * \param  src        Pointer to source samples
 * \param  srcStride  Stride of source samples
 * \param  dst        Pointer to destination samples
 * \param  dstStride  Stride of destination samples
 * \param  width      Width of block
 * \param  height     Height of block
 * \param  isLast     Flag indicating whether it is the last filtering operation
 * \param  coeff      Pointer to filter taps
 */
template<Int N>
Void TComInterpolationFilter::filterHor(Int bitDepth, Pel *src, Int srcStride, Pel *dst, Int dstStride, Int width, Int height, Bool isLast, TFilterCoeff const *coeff)
{
  if ( isLast )
  {
    filter<N, false, true, true>(bitDepth, src, srcStride, dst, dstStride, width, height, coeff);
  }
  else
  {
    filter<N, false, true, false>(bitDepth, src, srcStride, dst, dstStride, width, height, coeff);
  }
}

/**
 * \brief Filter a block of samples (vertical)
 *
 * \tparam N          Number of taps
 * \param  bitDepth   Bit depth
 * \param  src        Pointer to source samples
 * \param  srcStride  Stride of source samples
 * \param  dst        Pointer to destination samples
 * \param  dstStride  Stride of destination samples
 * \param  width      Width of block
 * \param  height     Height of block
 * \param  isFirst    Flag indicating whether it is the first filtering operation
 * \param  isLast     Flag indicating whether it is the last filtering operation
 * \param  coeff      Pointer to filter taps
 */
template<Int N>
Void TComInterpolationFilter::filterVer(Int bitDepth, Pel *src, Int srcStride, Pel *dst, Int dstStride, Int width, Int height, Bool isFirst, Bool isLast, TFilterCoeff const *coeff)
{
  if ( isFirst && isLast )
  {
    filter<N, true, true, true>(bitDepth, src, srcStride, dst, dstStride, width, height, coeff);
  }
  else if ( isFirst && !isLast )
  {
    filter<N, true, true, false>(bitDepth, src, srcStride, dst, dstStride, width, height, coeff);
  }
  else if ( !isFirst && isLast )
  {
    filter<N, true, false, true>(bitDepth, src, srcStride, dst, dstStride, width, height, coeff);
  }
  else
  {
    filter<N, true, false, false>(bitDepth, src, srcStride, dst, dstStride, width, height, coeff);
  }
}

// ====================================================================================================================
// Public member functions
// ====================================================================================================================

/**
 * \brief Filter a block of Luma/Chroma samples (horizontal)
 *
 * \param  compID     Chroma component ID
 * \param  src        Pointer to source samples
 * \param  srcStride  Stride of source samples
 * \param  dst        Pointer to destination samples
 * \param  dstStride  Stride of destination samples
 * \param  width      Width of block
 * \param  height     Height of block
 * \param  frac       Fractional sample offset
 * \param  isLast     Flag indicating whether it is the last filtering operation
 * \param  fmt        Chroma format
 * \param  bitDepth   Bit depth
 */
Void TComInterpolationFilter::filterHor(const ComponentID compID, Pel *src, Int srcStride, Pel *dst, Int dstStride, Int width, Int height, Int frac, Bool isLast, const ChromaFormat fmt, const Int bitDepth )
{
  if ( frac == 0 )
  {
    filterCopy(bitDepth, src, srcStride, dst, dstStride, width, height, true, isLast );
  }
  else if (isLuma(compID))
  {
    assert(frac >= 0 && frac < LUMA_INTERPOLATION_FILTER_SUB_SAMPLE_POSITIONS);
    filterHor<NTAPS_LUMA>(bitDepth, src, srcStride, dst, dstStride, width, height, isLast, m_lumaFilter[frac]);
  }
  else
  {
    const UInt csx = getComponentScaleX(compID, fmt);
    assert(frac >=0 && csx<2 && (frac<<(1-csx)) < CHROMA_INTERPOLATION_FILTER_SUB_SAMPLE_POSITIONS);
    filterHor<NTAPS_CHROMA>(bitDepth, src, srcStride, dst, dstStride, width, height, isLast, m_chromaFilter[frac<<(1-csx)]);
  }
}


/**
 * \brief Filter a block of Luma/Chroma samples (vertical)
 *
 * \param  compID     Colour component ID
 * \param  src        Pointer to source samples
 * \param  srcStride  Stride of source samples
 * \param  dst        Pointer to destination samples
 * \param  dstStride  Stride of destination samples
 * \param  width      Width of block
 * \param  height     Height of block
 * \param  frac       Fractional sample offset
 * \param  isFirst    Flag indicating whether it is the first filtering operation
 * \param  isLast     Flag indicating whether it is the last filtering operation
 * \param  fmt        Chroma format
 * \param  bitDepth   Bit depth
 */
Void TComInterpolationFilter::filterVer(const ComponentID compID, Pel *src, Int srcStride, Pel *dst, Int dstStride, Int width, Int height, Int frac, Bool isFirst, Bool isLast, const ChromaFormat fmt, const Int bitDepth )
{
  if ( frac == 0 )
  {
    filterCopy(bitDepth, src, srcStride, dst, dstStride, width, height, isFirst, isLast );
  }
  else if (isLuma(compID))
  {
    assert(frac >= 0 && frac < LUMA_INTERPOLATION_FILTER_SUB_SAMPLE_POSITIONS);
    filterVer<NTAPS_LUMA>(bitDepth, src, srcStride, dst, dstStride, width, height, isFirst, isLast, m_lumaFilter[frac]);
  }
  else
  {
    const UInt csy = getComponentScaleY(compID, fmt);
    assert(frac >=0 && csy<2 && (frac<<(1-csy)) < CHROMA_INTERPOLATION_FILTER_SUB_SAMPLE_POSITIONS);
    filterVer<NTAPS_CHROMA>(bitDepth, src, srcStride, dst, dstStride, width, height, isFirst, isLast, m_chromaFilter[frac<<(1-csy)]);
  }
}

//! \}
