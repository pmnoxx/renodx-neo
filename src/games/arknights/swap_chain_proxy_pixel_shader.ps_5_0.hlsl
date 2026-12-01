/*
 * Copyright (C) 2024 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#define RENODX_SWAP_CHAIN_DECODING renodx::draw::ENCODING_NONE
#define RENODX_SWAP_CHAIN_OUTPUT_PRESET renodx::draw::SWAP_CHAIN_OUTPUT_PRESET_HDR10
#define RENODX_SWAP_CHAIN_SCALING_NITS 203.f
#define RENODX_SWAP_CHAIN_CLAMP_NITS 1000.f
#include "../../shaders/draw.hlsl"

Texture2D<float4> source_color : register(t0);

float4 main(float4 position : SV_Position) : SV_Target {
  float3 color = renodx::color::srgb::DecodeSafe(source_color.Load(int3(int2(position.xy), 0)).rgb);

  // Leave colors inside SDR white alone and compress only the recovered highlight range.
  const float headroom = RENODX_SWAP_CHAIN_CLAMP_NITS / RENODX_SWAP_CHAIN_SCALING_NITS - 1.f;
  float peak = max(1.f, max(color.r, max(color.g, color.b)));
  float excess = peak - 1.f;
  float mapped_peak = 1.f + headroom * excess / (headroom + excess);
  color *= mapped_peak / peak;

  return float4(renodx::draw::SwapChainPass(color, position.xy), 1.f);
}
