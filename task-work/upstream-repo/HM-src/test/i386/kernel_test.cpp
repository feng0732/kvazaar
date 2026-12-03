// Standalone check of the TComRdCost SIMD kernels against plain C references.
// Includes TComRdCost.cpp directly so the file-local kernels are reachable. Build with the same flags as the
// library (-DRExt__HIGH_BIT_DEPTH_SUPPORT=1 for the 32-bit Pel kernels) and link libTLibCommon.a.
// The full encode cannot reach every kernel (e.g. simdHADs8x8 never changes the bitstream at the sizes used there),
// so this covers widths, bit depths up to 16 and extreme values directly.
#include "TComRdCost.cpp"

#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

#if !VECTOR_CODING__DISTORTION_CALCULATIONS
int main() { std::puts("SIMD distortion kernels disabled in this build; nothing to test"); return 0; }
#else

static int g_fail = 0, g_checks = 0;
#define TCHECK(cond, ...) do { g_checks++; if (!(cond)) { if (g_fail++ < 20) { std::printf("FAIL %s:%d ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } } while (0)

static std::mt19937_64 rng(12345);
static int rnd(int lo, int hi) { return lo + (int)(rng() % (uint64_t)(hi - lo + 1)); }

// ---- references ----
static int64_t refSad(const Pel* a, const Pel* b, int n) { int64_t s = 0; for (int i = 0; i < n; i++) s += std::llabs((int64_t)a[i] - b[i]); return s; }
static uint64_t refSse(const Pel* a, const Pel* b, int n) { uint64_t s = 0; for (int i = 0; i < n; i++) { int64_t d = (int64_t)a[i] - b[i]; s += (uint64_t)(d * d); } return s; }

static uint64_t refHad8x8(const Pel* o, const Pel* c, int so, int sc)
{
  int64_t m[8][8], t[8][8];
  for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) m[y][x] = (int64_t)o[y * so + x] - c[y * sc + x];
  for (int pass = 0; pass < 2; pass++)
  {
    for (int y = 0; y < 8; y++)           // 1-D 8-point Hadamard on each row
      for (int len = 4; len >= 1; len >>= 1)
        for (int base = 0; base < 8; base += 2 * len)
          for (int i = base; i < base + len; i++) { int64_t u = m[y][i], v = m[y][i + len]; m[y][i] = u + v; m[y][i + len] = u - v; }
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) t[x][y] = m[y][x];   // transpose
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) m[y][x] = t[y][x];
  }
  uint64_t s = 0;
  for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) s += (uint64_t)std::llabs(m[y][x]);
  return (s + 2) >> 2;   // same normalisation as xCalcHADs8x8
}

// ---- line kernels (SAD / SSE) ----
static void fill(std::vector<Pel>& v, int lo, int hi, int mode)
{
  for (size_t i = 0; i < v.size(); i++)
    v[i] = mode == 0 ? rnd(lo, hi) : mode == 1 ? ((i & 1) ? hi : lo) : mode == 2 ? lo : hi;
}

static void testLineKernels()
{
  const int depths[] = { 8, 10, 12, 14, 16 };
  for (int bd : depths)
  {
    const int mx = (1 << bd) - 1;
    for (int signedRange = 0; signedRange < 2; signedRange++)   // Pel can be negative in intermediate uses
    {
      const int lo = signedRange ? -mx : 0, hi = mx;
      for (int w = 4; w <= 64; w += 4)
      {
        for (int off = 0; off < 4; off++)            // unaligned starts
        {
          for (int modeA = 0; modeA < 4; modeA++)
          {
            for (int modeB = 0; modeB < 4; modeB++)
            {
              std::vector<Pel> a(w + 8), b(w + 8);
              fill(a, lo, hi, modeA); fill(b, lo, hi, modeB);
              const Pel* pa = a.data() + off; const Pel* pb = b.data() + off;
              const int64_t sad = refSad(pa, pb, w);
              const uint64_t sse = refSse(pa, pb, w);
              TCHECK((int64_t)simdSADLine4n(pa, pb, w) == sad, "SAD4n bd=%d w=%d got=%lld want=%lld", bd, w, (long long)simdSADLine4n(pa, pb, w), (long long)sad);
              TCHECK(simdSSELine4n(pa, pb, w) == sse, "SSE4n bd=%d w=%d", bd, w);
              if ((w & 7) == 0)
              {
                TCHECK((int64_t)simdSADLine8n(pa, pb, w) == sad, "SAD8n bd=%d w=%d", bd, w);
                TCHECK(simdSSELine8n(pa, pb, w) == sse, "SSE8n bd=%d w=%d", bd, w);
              }
            }
          }
        }
      }
    }
  }
}

// ---- 8x8 Hadamard ----
static void testHad()
{
  const int depths[] = { 8, 10, 12, 14, 16 };
  for (int bd : depths)
  {
    const int mx = (1 << bd) - 1;
    for (int iter = 0; iter < 2000; iter++)
    {
      const int so = 8 + rnd(0, 5), sc = 8 + rnd(0, 5);
      std::vector<Pel> o(so * 8), c(sc * 8);
      const int kind = iter % 6;
      for (size_t i = 0; i < o.size(); i++) o[i] = kind == 0 ? rnd(0, mx) : kind == 1 ? mx : kind == 2 ? 0 : (rng() & 1) ? mx : 0;
      for (size_t i = 0; i < c.size(); i++) c[i] = kind == 0 ? rnd(0, mx) : kind == 1 ? 0 : kind == 2 ? mx : (rng() & 1) ? mx : 0;
      if (kind == 5) for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) { o[y * so + x] = ((x + y) & 1) ? mx : 0; c[y * sc + x] = 0; }   // checkerboard
      const uint64_t want = refHad8x8(o.data(), c.data(), so, sc);
      const uint64_t got = simdHADs8x8(o.data(), c.data(), so, sc);
      TCHECK(got == want, "HAD8x8 bd=%d kind=%d got=%llu want=%llu", bd, kind, (unsigned long long)got, (unsigned long long)want);
    }
  }
}

int main()
{
  testLineKernels();
  testHad();
  std::printf("%s: %d checks, %d failures\n", g_fail ? "FAILED" : "PASSED", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
#endif
