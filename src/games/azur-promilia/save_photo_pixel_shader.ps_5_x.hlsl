Texture2D<float4> scene : register(t0);

float4 main(float4 position : SV_POSITION, float2 uv : TEXCOORD0) : SV_TARGET {
  // CPU readback (photo mode) expects 8-bit storage; clip the float clone to SDR range.
  return saturate(scene.Load(int3(uint2(position.xy), 0)));
}
