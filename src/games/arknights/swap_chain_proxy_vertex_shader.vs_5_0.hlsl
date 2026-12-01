/*
 * Copyright (C) 2024 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

float4 main(uint vertex_id : SV_VertexID) : SV_Position {
  float2 vertex = float2((vertex_id << 1) & 2u, vertex_id & 2u);
  return float4(vertex * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.f, 1.f);
}
