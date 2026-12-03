// Direct check of TComInterpolationFilter (public filterHor / filterVer) against a plain C reference.
// Covers luma (8-tap) and chroma (4-tap) at every fractional position, widths that are and are not multiples of 4/8,
// bit depths 8..16, all isFirst/isLast combinations, unaligned sources, and verifies nothing is written outside the block.
// Links against whichever backend the library was built with (SSE4.1 / NEON / scalar), so the same test serves all.
#include "TComInterpolationFilter.h"
#include "TComRom.h"

#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

static int g_fail = 0, g_checks = 0;
#define TCHECK(cond, ...) do { g_checks++; if (!(cond)) { if (g_fail++ < 20) { std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } } while (0)

static std::mt19937_64 rng(777);
static int rnd(int lo, int hi) { return lo + (int)(rng() % (uint64_t)(hi - lo + 1)); }

static const int lumaTap[4][8] = { {0,0,0,64,0,0,0,0}, {-1,4,-10,58,17,-5,1,0}, {-1,4,-11,40,40,-11,4,-1}, {0,1,-5,17,58,-10,4,-1} };
static const int chromaTap[8][4] = { {0,64,0,0}, {-2,58,10,-2}, {-4,54,16,-2}, {-6,46,28,-4}, {-4,36,36,-4}, {-4,28,46,-6}, {-2,16,54,-4}, {-2,10,58,-2} };

// 64-bit reference of one filtered sample; mirrors the arithmetic of TComInterpolationFilter::filter<>.
static int64_t refSample(const Pel* src, int stride, bool vertical, int N, const int* c, int bitDepth, bool isFirst, bool isLast)
{
  const int cStride = vertical ? stride : 1;
  int64_t sum = 0;
  for (int k = 0; k < N; k++) sum += (int64_t)src[(k - (N / 2 - 1)) * cStride] * c[k];
  const int headRoom = std::max(2, IF_INTERNAL_PREC - bitDepth);
  int shift = IF_FILTER_PREC;
  int64_t offset;
  int64_t maxVal = 0;
  if (isLast)
  {
    shift += isFirst ? 0 : headRoom;
    offset = (int64_t)1 << (shift - 1);
    offset += isFirst ? 0 : ((int64_t)IF_INTERNAL_OFFS << IF_FILTER_PREC);
    maxVal = ((int64_t)1 << bitDepth) - 1;
  }
  else
  {
    shift -= isFirst ? headRoom : 0;
    offset = isFirst ? -((int64_t)IF_INTERNAL_OFFS << shift) : 0;
  }
  int64_t v = (sum + offset) >> shift;
  if (isLast) v = v < 0 ? 0 : (v > maxVal ? maxVal : v);
  return v;
}

// frac==0 path (filterCopy)
static int64_t refCopy(Pel s, int bitDepth, bool isFirst, bool isLast)
{
  if (isFirst == isLast) return s;
  const int shift = std::max(2, IF_INTERNAL_PREC - bitDepth);
  if (isFirst) return ((int64_t)s << shift) - IF_INTERNAL_OFFS;
  int64_t v = ((int64_t)s + IF_INTERNAL_OFFS + ((int64_t)1 << (shift - 1))) >> shift;
  const int64_t mx = ((int64_t)1 << bitDepth) - 1;
  return v < 0 ? 0 : (v > mx ? mx : v);
}

static void runCase(TComInterpolationFilter& f, bool luma, bool vertical, int frac, int w, int h, int bd, bool isFirst, bool isLast, int off, int mode)
{
  const int N = luma ? 8 : 4;
  const int pad = 8, stride = w + 2 * pad + 5, rows = h + 2 * pad;
  std::vector<Pel> srcBuf((size_t)stride * rows + 16);
  const int mx = (1 << bd) - 1;
  // First-stage inputs are samples; later-stage inputs are 14-bit-style intermediates (can be negative).
  const bool intermediate = vertical && !isFirst;
  const int ir = 1 << (bd > 12 ? 19 : 15);   // 16-bit first-stage output is not limited to 16 bits (shift is only 4)
  const int lo = intermediate ? -ir : 0, hi = intermediate ? ir : mx;
  for (auto& p : srcBuf) p = mode == 0 ? rnd(lo, hi) : mode == 1 ? lo : mode == 2 ? hi : ((&p - &srcBuf[0]) & 1 ? hi : lo);

  Pel* src = srcBuf.data() + off + (size_t)pad * stride + pad;
  const int dstStride = w + 7;
  const Pel sentinel = 0x5A5A5A;
  std::vector<Pel> dst((size_t)dstStride * (h + 2), sentinel);
  Pel* d = dst.data() + dstStride;      // one guard row above and below

  // 4:2:0 so the chroma filter index equals frac (1/8 sample units); 4:4:4 would use frac << 1
  if (vertical) f.filterVer(luma ? COMPONENT_Y : COMPONENT_Cb, src, stride, d, dstStride, w, h, frac, isFirst, isLast, CHROMA_420, bd);
  else          f.filterHor(luma ? COMPONENT_Y : COMPONENT_Cb, src, stride, d, dstStride, w, h, frac, isLast, CHROMA_420, bd);

  const bool hor_first = !vertical ? true : isFirst;
  for (int y = 0; y < h; y++)
  {
    for (int x = 0; x < w; x++)
    {
      int64_t want;
      if (frac == 0) want = refCopy(src[y * stride + x], bd, hor_first, isLast);
      else
      {
        int c[8];
        for (int k = 0; k < N; k++) c[k] = luma ? lumaTap[frac][k] : chromaTap[frac][k];
        want = refSample(src + y * stride + x, stride, vertical, N, c, bd, hor_first, isLast);
      }
      TCHECK((int64_t)d[y * dstStride + x] == want, "%s %s frac=%d w=%d h=%d bd=%d first=%d last=%d off=%d mode=%d (%d,%d) got=%lld want=%lld",
             luma ? "luma" : "chroma", vertical ? "ver" : "hor", frac, w, h, bd, isFirst, isLast, off, mode, x, y, (long long)d[y * dstStride + x], (long long)want);
    }
    for (int x = w; x < dstStride; x++)
      TCHECK(d[y * dstStride + x] == sentinel, "wrote outside block: %s %s w=%d x=%d y=%d bd=%d", luma ? "luma" : "chroma", vertical ? "ver" : "hor", w, x, y, bd);
  }
  for (int x = 0; x < dstStride; x++)
    TCHECK(d[-dstStride + x] == sentinel && d[h * dstStride + x] == sentinel, "wrote outside block (guard rows): w=%d", w);
}

int main()
{
  TComInterpolationFilter f;
  const int widths[]  = { 1, 2, 3, 4, 6, 8, 12, 16, 20, 24, 32, 48, 64 };
  const int heights[] = { 1, 2, 4, 8 };
  for (int bd = 8; bd <= 16; bd += (bd < 12 ? 2 : 4))        // 8, 10, 12, 16
  {
    for (int luma = 0; luma < 2; luma++)
    {
      const int nFrac = luma ? 4 : 8;
      for (int vertical = 0; vertical < 2; vertical++)
        for (int frac = 0; frac < nFrac; frac++)
          for (int w : widths) for (int h : heights)
            for (int stage = 0; stage < 4; stage++)
            {
              const bool isFirst = (stage & 1) != 0 || !vertical, isLast = (stage & 2) != 0;
              if (!vertical && stage & 1) continue;                // horizontal is always the first stage
              for (int off = 0; off < 2; off++)
                for (int mode = 0; mode < 4; mode++)
                  runCase(f, luma, vertical, frac, w, h, bd, isFirst, isLast, off, mode);
            }
    }
  }
  std::printf("%s: %d checks, %d failures\n", g_fail ? "FAILED" : "PASSED", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
