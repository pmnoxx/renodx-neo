// Photo mode color filter (white balance, exposure, contrast, saturation, vignette). The original
// saturates its input and its exposure result, capping photo mode at game paper white; both are removed.
// Unity shader: Hidden/Lens Render Pipeline/PostProcess/PhotoFilter
#include "./shared.h"

Texture2D<float4> t0 : register(t0);
SamplerState s0_s : register(s0);

cbuffer cb0 : register(b0) {
  float4 cb0[130];
}

void main(
    float4 v0: SV_POSITION0,
    float2 v1: TEXCOORD0,
    out float4 o0: SV_Target0) {
  float3 color = renodx::color::srgb::DecodeSafe(t0.Sample(s0_s, v1.xy).rgb * cb0[121].w);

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

  float y = max(0.f, dot(color, float3(0.212673, 0.715152, 0.072175)));
  float sy = sqrt(y);
  float w = (max(0.f, 1.f - sy * 3.333333) * (cb0[123].x - 1.f) + 1.f)
            * (saturate((sy - 0.55f) * 2.222222) * (cb0[123].y - 1.f) + 1.f);
  color *= w;
  float l = dot(color, float3(0.212673, 0.715152, 0.072175));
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
  o0.rgb = enc;
  o0.w = 1.f;
}
