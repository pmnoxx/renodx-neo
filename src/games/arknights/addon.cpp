/*
 * Copyright (C) 2024 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#include <windows.h>

#include <embed/shaders.h>
#include <include/reshade.hpp>

#include "../../mods/swapchain_v2.hpp"
#include "../../utils/resource.hpp"

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX (Arknights)";
extern "C" __declspec(dllexport) constexpr const char* DESCRIPTION = "Native HDR10 output for Arknights EN.";

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
  namespace swapchain = renodx::mods::swapchain::v2;

  switch (reason) {
    case DLL_PROCESS_ATTACH: {
      if (!reshade::register_addon(module)) return FALSE;

      swapchain::SetUseHDR10();
      swapchain::use_resource_cloning = true;
      swapchain::swap_chain_proxy_vertex_shader = __swap_chain_proxy_vertex_shader;
      swapchain::swap_chain_proxy_pixel_shader = __swap_chain_proxy_pixel_shader;

      // Unity uses full-size RGBA8 render textures for scene color, post processing, and UI composition.
      // Preserve over-range additive effects through the final blit while retaining the original blend states.
      using Upgrade = renodx::utils::resource::ResourceUpgradeInfo;
      swapchain::resource_upgrade_infos.push_back({
          .old_format = reshade::api::format::r8g8b8a8_typeless,
          .new_format = reshade::api::format::r16g16b16a16_float,
          .use_resource_view_cloning = true,
          .dimensions = {.width = Upgrade::BACK_BUFFER, .height = Upgrade::BACK_BUFFER, .depth = 1},
          .usage_include = reshade::api::resource_usage::render_target,
          .name = "Unity full-size color targets",
      });
      swapchain::Use(reason);
      break;
    }
    case DLL_PROCESS_DETACH:
      swapchain::Use(reason);
      reshade::unregister_addon(module);
      break;
  }

  return TRUE;
}
