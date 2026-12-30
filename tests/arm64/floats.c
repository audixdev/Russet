// SPDX-License-Identifier: GPL-3.0-or-later
// Floating point where arm64 and x86-64 differ: conversions out of range, NaNs, fused multiply-add, rounding, minimum
// and maximum, and vectors. Bit patterns are printed, so nothing hides in formatting.
#include <arm_neon.h>
#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint64_t bits(double d) { uint64_t b; memcpy(&b, &d, 8); return b; }
static uint32_t bitsf(float d) { uint32_t b; memcpy(&b, &d, 4); return b; }
#define SHOW(x) printf("%-28s %016llx\n", #x, (unsigned long long)bits(x))

int main(void) {
  volatile double zero = 0, one = 1, big = 1e300, tiny = 5e-324, third = 1.0 / 3, nan1 = NAN;
  SHOW(zero / zero);
  SHOW(-one / zero);
  SHOW(sqrt(-one));
  SHOW(big * big - big * big);
  SHOW(fma(third, 3.0, -one));
  SHOW(third * 3.0 - one);
  SHOW(tiny / 2);
  SHOW(fmin(nan1, one));
  SHOW(fmax(-zero, zero));
  SHOW(sin(big));
  SHOW(exp(one));
  SHOW(pow(1.1, 1000));
  printf("%lld %lld %lld\n", (long long)vcvtd_s64_f64(big), (long long)vcvtd_s64_f64(-big), (long long)vcvtd_s64_f64(nan1));
  printf("%llu %u %d\n", (unsigned long long)vcvtd_u64_f64(-one), vcvts_u32_f32(5e9f), vcvts_s32_f32(-5e9f));
  const int modes[] = {FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO};
  for (int i = 0; i < 4; i++) {
    fesetround(modes[i]);
    printf("round %d: %016llx %016llx %g %g\n", i, (unsigned long long)bits(one / 3.0 * zero + one / (third * 9)),
           (unsigned long long)bits(-one / 10), rint(2.5), rint(-2.5));
  }
  fesetround(FE_TONEAREST);
  feclearexcept(FE_ALL_EXCEPT);
  volatile double r = one / zero; (void)r;
  printf("division by zero raised: %d\n", !!fetestexcept(FE_DIVBYZERO));

  float a[4] = {1.5f, -2.25f, 1e30f, 0.1f}, b[4] = {4, 5, 1e30f, 0.2f}, out[4];
  float32x4_t va = vld1q_f32(a), vb = vld1q_f32(b);
  vst1q_f32(out, vfmaq_f32(va, va, vb));
  printf("fma   %08x %08x %08x %08x\n", bitsf(out[0]), bitsf(out[1]), bitsf(out[2]), bitsf(out[3]));
  vst1q_f32(out, vrecpeq_f32(vb));
  printf("recpe %08x %08x %08x %08x\n", bitsf(out[0]), bitsf(out[1]), bitsf(out[2]), bitsf(out[3]));
  vst1q_f32(out, vrsqrteq_f32(vb));
  printf("rsqrt %08x %08x %08x %08x\n", bitsf(out[0]), bitsf(out[1]), bitsf(out[2]), bitsf(out[3]));
  uint8_t t[16], idx[16], res[16];
  for (int i = 0; i < 16; i++) t[i] = i * 3, idx[i] = (i * 5) % 20;
  vst1q_u8(res, vqtbl1q_u8(vld1q_u8(t), vld1q_u8(idx)));
  for (int i = 0; i < 16; i++) printf("%d ", res[i]);
  int16x8_t s = vdupq_n_s16(30000);
  printf("\nsaturate %d %d\n", vgetq_lane_s16(vqaddq_s16(s, s), 0), vgetq_lane_s16(vqdmulhq_s16(s, s), 3));
  printf("popcount %d\n", vaddvq_u8(vcntq_u8(vld1q_u8(t))));
  return 0;
}
