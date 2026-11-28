// Unity shader: Hidden/Lens Render Pipeline/PostProcess/PhotoFilter (photo mode filters).
// Every variant saturates its input (and Composite its exposure result), capping photo mode at game
// paper white. Variants select their keywords with defines before including this file:
//   PF_LUT (pass LutFilter, else Composite), PF_SOFTLIGHT, PF_GRAIN, PF_ADDTEX.
// Blends that only work in [0,1] run on the in-range part; the excess is added back afterwards.
#include "../shared.h"

Texture2D<float4> t0 : register(t0);
Texture2D<float4> t1 : register(t1);
Texture2D<float4> t2 : register(t2);
SamplerState s0_s : register(s0);
SamplerState s1_s : register(s1);

cbuffer cb0 : register(b0) {
  float4 cb0[130];
}

static const float3 kLum = float3(0.212673, 0.715152, 0.072175);

#ifndef PF_LUT

void main(
    float4 v0: SV_POSITION0,
    float2 v1: TEXCOORD0,
    out float4 o0: SV_Target0) {
  float3 content = t0.Sample(s0_s, v1.xy).rgb;
#ifdef PF_SOFTLIGHT
  {
    float3 g = renodx::math::SignPow(content, 0.4545);
    float3 a = saturate(g);
    float3 b = pow(saturate(t1.Sample(s0_s, v1.xy).rgb), 0.4545);
    float3 x = b >= 0.5f ? 1.f - 2.f * (1.f - a) * (1.f - b) : 2.f * a * b;
    float3 sc = 1.f - (1.f - a) * (1.f - x);
    float3 sl = sc >= 0.5f ? sqrt(a) * (2.f * sc - 1.f) + 2.f * a * (1.f - sc)
                           : a * a * (1.f - 2.f * sc) + 2.f * a * sc;
    g += cb0[120].y * (max((b + a) * 0.5f, sl) - a);
    content = renodx::math::SignPow(g, 2.2);
  }
#endif
  float3 color = renodx::color::srgb::DecodeSafe(content * cb0[121].w);

  // White balance in LMS.
  float3 lms = mul(float3x3(0.390405, 0.549941, 0.008926,
                            0.070842, 0.963172, 0.001358,
                            0.023108, 0.128021, 0.936245), color) * cb0[122].xyz;
  color = mul(float3x3(2.858470, -1.628790, -0.024891,
                       -0.210182, 1.158200, 0.000324,
                       -0.041812, -0.118169, 1.068670), lms) * cb0[121].x;

  // Log contrast around 0.18; negatives (wide gamut) bypass it with sign kept.
  float3 s = sign(color);
  float3 a = abs(color);
  float3 lc = log2(a * 5.555556 + 0.047996) * 0.0735 - 0.027552;
  color = s * (exp2((lc * cb0[121].z + 0.027552) * 13.605482) - 0.047996) * 0.18;

  float y = max(0.f, dot(color, kLum));
  float sy = sqrt(y);
  float w = (max(0.f, 1.f - sy * 3.333333) * (cb0[123].x - 1.f) + 1.f)
            * (saturate((sy - 0.55f) * 2.222222) * (cb0[123].y - 1.f) + 1.f);
  color *= w;
  float l = dot(color, kLum);
  color = lerp(l, color, cb0[121].y);

  float3 enc = renodx::color::srgb::EncodeSafe(color);
  if (cb0[123].z > 0.f) {
    float2 d = v1.xy - 0.5f;
    float inner = max(cb0[123].w, 0.0001f);
    float lo = max(0.f, cb0[122].w - inner);
    float hi = max(min(inner + cb0[122].w, 1.f), lo + 0.0001f);
    float t = saturate((dot(abs(d), abs(d)) - lo) / (hi - lo));
    t = saturate(t * t * (3.f - 2.f * t) * cb0[123].z);
    enc = lerp(enc, cb0[129].xyz, t);
  }
#ifdef PF_GRAIN
  {
    float n = (t2.Sample(s1_s, cb0[124].xy * v1.xy).w - 0.5f) * 2.f;
    // Original weight 1-sqrt(Y) goes negative above paper white and would invert the grain.
    float gw = saturate(1.f - sqrt(max(0.f, dot(enc, kLum))));
    enc += enc * n * cb0[124].z * gw;
  }
#endif
  o0.rgb = enc;
  o0.w = 1.f;
}

#else  // PF_LUT

float3 PFHueSatVal(float3 c) {
  float4 k = c.y >= c.z ? float4(c.yz, 0.f, -1.f / 3.f) : float4(c.zy, -1.f, 2.f / 3.f);
  float4 q = c.x >= k.x ? float4(c.x, k.yz, k.x) : float4(k.xyw, c.x);
  float d = q.x - min(q.w, q.y);
  return float3(q.z + (q.w - q.y) / (d * 6.f + 0.0001f), d / (q.x + 0.0001f), q.x);
}

void main(
    float4 v0: SV_POSITION0,
    float2 v1: TEXCOORD0,
    out float4 o0: SV_Target0) {
  float3 input = t0.Sample(s0_s, v1.xy).rgb;
  float3 g = renodx::math::SignPow(input, 0.4545);
  float3 gs = saturate(g);

  // Selection mask: hue and color distance to cb0[128], blended by the target's saturation.
  float3 target = PFHueSatVal(cb0[128].xyz);
  float hd = abs(PFHueSatVal(gs).x) - abs(target.x);
  hd = min(min(abs(hd + 1.f), abs(hd)), abs(hd - 1.f));
  float mh = saturate((hd - cb0[126].x) / -cb0[126].x);
  mh = mh * mh * (3.f - 2.f * mh);
  float cr = min(1.f, cb0[126].x);
  float mc = saturate((dot(abs(gs - cb0[128].xyz), kLum) - cr) / -cr);
  mc = mc * mc * (3.f - 2.f * mc);
  float ms = saturate((target.y - 0.1f) * 4.99999952f);
  ms = ms * ms * (3.f - 2.f * ms);
  float mask = lerp(mc, mh, ms);

  // 2D strip LUT.
  if (cb0[125].w > 0.f) {
    float3 e = renodx::color::srgb::Encode(gs);
    float3 uvw = e.zxy * cb0[125].z;
    float shift = floor(uvw.x);
    float2 uv = uvw.yz * cb0[125].xy + 0.5f * cb0[125].xy;
    uv.x += shift * cb0[125].y;
    float3 l0 = t1.SampleLevel(s0_s, uv, 0).rgb;
    float3 l1 = t1.SampleLevel(s0_s, uv + float2(cb0[125].y, 0.f), 0).rgb;
    e = lerp(e, lerp(l0, l1, uvw.x - shift), cb0[125].w);
    g += renodx::color::srgb::DecodeSafe(e) - gs;
  }
#ifdef PF_ADDTEX
  {
    float2 uv = cb0[127].xy * v1.xy * cb0[118].xy * cb0[127].w * 1080.f / cb0[118].x;
    g *= (t2.Sample(s1_s, uv).rgb - 1.f) * cb0[127].z + 1.f;
  }
#endif
  float3 graded = renodx::math::SignPow(g, 2.2);
  o0.rgb = lerp(graded, input, mask * cb0[126].y);
  o0.w = 1.f;
}

#endif  // PF_LUT
