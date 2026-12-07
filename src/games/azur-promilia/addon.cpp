/*
 * Copyright (C) 2024 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#define ImTextureID ImU64

#define DEBUG_LEVEL_0
#define RENODX_UPDATE_IN_CUSTOM_SETTINGS

// Keep in sync with version.txt, which CI publishes after the snapshot add-on.
#define MOD_VERSION "1.2.9"
#define RENODX_UPDATE_BACKUP_VERSION MOD_VERSION

#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <windows.h>

#include <algorithm>

#ifndef RENODX_UPDATE_ASSET
#include <urlmon.h>
#pragma comment(lib, "urlmon.lib")

#include <atomic>
#include <cstdio>
#include <string>
#include <thread>
#endif

#include <embed/shaders.h>

#ifdef RENODX_UPDATE_ASSET
#include "../../utils/addon_update.hpp"
#endif

#include "../../mods/shader.hpp"
#include "../../mods/swapchain.hpp"
#include "../../utils/platform.hpp"
#include "../../utils/render.hpp"
#include "../../utils/resource_upgrade.hpp"
#include "../../utils/settings.hpp"
#include "./shared.h"

namespace {

#ifndef RENODX_UPDATE_ASSET
// 0 idle, 1 checking, 2 done; update_result / update_available are written before the store of 2.
std::atomic<int> update_state = 0;
std::string update_result;
bool update_available = false;

int VersionNumber(const char* v) {
  int a = 0;
  int b = 0;
  int c = 0;
  sscanf_s(v, "%d.%d.%d", &a, &b, &c);
  return (((a * 1000) + b) * 1000) + c;
}

void CheckForUpdates() {
  std::string result = "Could not check the published snapshot version";
  bool available = false;
  const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
  // Tick query skips the local URL cache.
  const std::string url = "https://github.com/pmnoxx/renodx-neo/releases/download/snapshot/renodx-azur-promilia-version.txt?t="
                          + std::to_string(GetTickCount64());
  IStream* stream = nullptr;
  if (SUCCEEDED(URLOpenBlockingStreamA(nullptr, url.c_str(), &stream, 0, nullptr))) {
    std::string body;
    char buf[4096];
    ULONG n = 0;
    while (SUCCEEDED(stream->Read(buf, sizeof(buf), &n)) && n > 0) body.append(buf, n);
    stream->Release();
    const std::string latest = body.substr(0, body.find_first_of("\r\n"));
    if (VersionNumber(latest.c_str()) > 0) {
      const int diff = VersionNumber(latest.c_str()) - VersionNumber(MOD_VERSION);
      available = diff > 0;
      result = available   ? "Update available: " + latest + " (installed " MOD_VERSION ")"
               : diff == 0 ? "Up to date (" MOD_VERSION ")"
                           : "Installed " MOD_VERSION " is newer than snapshot " + latest;
    } else {
      result = "The published snapshot has no valid version";
    }
  }
  if (com) CoUninitialize();
  update_result = result;
  update_available = available;
  update_state = 2;
}
#endif

// uberpost/: all 22 desktop UberPost variants; 0xC8BC5058 / 0x29D16C42: sign-safe sRGB blits;
// photofilter/: photo mode Composite (4 keyword variants) and LutFilter (2) without their SDR clamps;
// 0xF7657A0B: FinalPost AA without its output clamp;
// 0x32A3A775: TMP vertex shader (UID and ping text); 0xBDA4C736: UI vertex shader (ping icon).
renodx::mods::shader::CustomShaders custom_shaders = {__ALL_CUSTOM_SHADERS};

ShaderInjectData shader_injection;

float current_settings_mode = 0;

renodx::utils::settings::Settings settings = {
    new renodx::utils::settings::Setting{
        .key = "SettingsMode",
        .binding = &current_settings_mode,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .can_reset = false,
        .label = "Settings Mode",
        .labels = {"Simple", "Intermediate", "Advanced"},
        .is_global = true,
    },
    new renodx::utils::settings::Setting{
        .key = "ToneMapType",
        .binding = &shader_injection.tone_map_type,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 3.f,
        .can_reset = true,
        .label = "Tone Mapper",
        .section = "Tone Mapping",
        .tooltip = "Sets the tone mapper type",
        .labels = {"Vanilla", "None", "ACES", "RenoDRT"},
        .is_visible = []() { return current_settings_mode >= 1; },
    },
    new renodx::utils::settings::Setting{
        .key = "ToneMapPeakNits",
        .binding = &shader_injection.peak_white_nits,
        .default_value = 1000.f,
        .can_reset = false,
        .label = "Peak Brightness",
        .section = "Tone Mapping",
        .tooltip = "Sets the value of peak white in nits",
        .min = 48.f,
        .max = 4000.f,
    },
    new renodx::utils::settings::Setting{
        .key = "ToneMapGameNits",
        .binding = &shader_injection.diffuse_white_nits,
        .default_value = 203.f,
        .label = "Game Brightness",
        .section = "Tone Mapping",
        .tooltip = "Sets the value of 100% white in nits",
        .min = 48.f,
        .max = 500.f,
    },
    new renodx::utils::settings::Setting{
        .key = "ToneMapUINits",
        .binding = &shader_injection.graphics_white_nits,
        .default_value = 203.f,
        .label = "UI Brightness",
        .section = "Tone Mapping",
        .tooltip = "Sets the brightness of UI and HUD elements in nits",
        .min = 48.f,
        .max = 500.f,
    },
    new renodx::utils::settings::Setting{
        .key = "GammaCorrection",
        .binding = &shader_injection.gamma_correction,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 1.f,
        .label = "Gamma Correction",
        .section = "Tone Mapping",
        .tooltip = "Emulates a display EOTF.",
        .labels = {"Off", "2.2", "BT.1886"},
        .is_visible = []() { return current_settings_mode >= 1; },
    },
    new renodx::utils::settings::Setting{
        .key = "ToneMapScaling",
        .binding = &shader_injection.tone_map_per_channel,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Scaling",
        .section = "Tone Mapping",
        .tooltip = "Luminance scales colors consistently while per-channel saturates and blows out sooner",
        .labels = {"Luminance", "Per Channel"},
        .is_enabled = []() { return shader_injection.tone_map_type >= 1; },
        .is_visible = []() { return current_settings_mode >= 2; },
    },
    new renodx::utils::settings::Setting{
        .key = "ToneMapWorkingColorSpace",
        .binding = &shader_injection.tone_map_working_color_space,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Working Color Space",
        .section = "Tone Mapping",
        .labels = {"BT709", "BT2020", "AP1"},
        .is_enabled = []() { return shader_injection.tone_map_type >= 1; },
        .is_visible = []() { return current_settings_mode >= 2; },
    },
    new renodx::utils::settings::Setting{
        .key = "ToneMapHueProcessor",
        .binding = &shader_injection.tone_map_hue_processor,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Hue Processor",
        .section = "Tone Mapping",
        .tooltip = "Selects hue processor",
        .labels = {"OKLab", "ICtCp", "darkTable UCS"},
        .is_enabled = []() { return shader_injection.tone_map_type >= 1; },
        .is_visible = []() { return current_settings_mode >= 2; },
    },
    new renodx::utils::settings::Setting{
        .key = "ToneMapHueCorrection",
        .binding = &shader_injection.tone_map_hue_correction,
        .default_value = 100.f,
        .label = "Hue Correction",
        .section = "Tone Mapping",
        .tooltip = "Hue retention strength.",
        .min = 0.f,
        .max = 100.f,
        .is_enabled = []() { return shader_injection.tone_map_type >= 1; },
        .parse = [](float value) { return value * 0.01f; },
        .is_visible = []() { return current_settings_mode >= 2; },
    },
    new renodx::utils::settings::Setting{
        .key = "ToneMapHueShift",
        .binding = &shader_injection.tone_map_hue_shift,
        .default_value = 0.f,
        .label = "Hue Shift",
        .section = "Tone Mapping",
        .tooltip = "Hue-shift emulation strength.",
        .min = 0.f,
        .max = 100.f,
        .is_enabled = []() { return shader_injection.tone_map_type >= 1; },
        .parse = [](float value) { return value * 0.01f; },
        .is_visible = []() { return current_settings_mode >= 1; },
    },
    new renodx::utils::settings::Setting{
        .key = "ToneMapClampColorSpace",
        .binding = &shader_injection.tone_map_clamp_color_space,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Clamp Color Space",
        .section = "Tone Mapping",
        .tooltip = "Hue-shift emulation strength.",
        .labels = {"None", "BT709", "BT2020", "AP1"},
        .is_enabled = []() { return shader_injection.tone_map_type >= 1; },
        .parse = [](float value) { return value - 1.f; },
        .is_visible = []() { return current_settings_mode >= 2; },
    },
    new renodx::utils::settings::Setting{
        .key = "ToneMapClampPeak",
        .binding = &shader_injection.tone_map_clamp_peak,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Clamp Peak",
        .section = "Tone Mapping",
        .tooltip = "Hue-shift emulation strength.",
        .labels = {"None", "BT709", "BT2020", "AP1"},
        .is_enabled = []() { return shader_injection.tone_map_type >= 1; },
        .parse = [](float value) { return value - 1.f; },
        .is_visible = []() { return current_settings_mode >= 2; },
    },
    new renodx::utils::settings::Setting{
        .key = "ColorGradeExposure",
        .binding = &shader_injection.tone_map_exposure,
        .default_value = 1.f,
        .label = "Exposure",
        .section = "Color Grading",
        .max = 2.f,
        .format = "%.2f",
        .is_visible = []() { return current_settings_mode >= 1; },
    },
    new renodx::utils::settings::Setting{
        .key = "ColorGradeHighlights",
        .binding = &shader_injection.tone_map_highlights,
        .default_value = 50.f,
        .label = "Highlights",
        .section = "Color Grading",
        .max = 100.f,
        .parse = [](float value) { return value * 0.02f; },
        .is_visible = []() { return current_settings_mode >= 1; },
    },
    new renodx::utils::settings::Setting{
        .key = "ColorGradeShadows",
        .binding = &shader_injection.tone_map_shadows,
        .default_value = 50.f,
        .label = "Shadows",
        .section = "Color Grading",
        .max = 100.f,
        .parse = [](float value) { return value * 0.02f; },
        .is_visible = []() { return current_settings_mode >= 1; },
    },
    new renodx::utils::settings::Setting{
        .key = "ColorGradeContrast",
        .binding = &shader_injection.tone_map_contrast,
        .default_value = 50.f,
        .label = "Contrast",
        .section = "Color Grading",
        .max = 100.f,
        .parse = [](float value) { return value * 0.02f; },
    },
    new renodx::utils::settings::Setting{
        .key = "ColorGradeSaturation",
        .binding = &shader_injection.tone_map_saturation,
        .default_value = 50.f,
        .label = "Saturation",
        .section = "Color Grading",
        .max = 100.f,
        .parse = [](float value) { return value * 0.02f; },
    },
    new renodx::utils::settings::Setting{
        .key = "ColorGradeHighlightSaturation",
        .binding = &shader_injection.tone_map_highlight_saturation,
        .default_value = 50.f,
        .label = "Highlight Saturation",
        .section = "Color Grading",
        .tooltip = "Adds or removes highlight color.",
        .max = 100.f,
        .is_enabled = []() { return shader_injection.tone_map_type >= 1; },
        .parse = [](float value) { return value * 0.02f; },
        .is_visible = []() { return current_settings_mode >= 1; },
    },
    new renodx::utils::settings::Setting{
        .key = "ColorGradeBlowout",
        .binding = &shader_injection.tone_map_blowout,
        .default_value = 0.f,
        .label = "Blowout",
        .section = "Color Grading",
        .tooltip = "Controls highlight desaturation due to overexposure.",
        .max = 100.f,
        .parse = [](float value) { return value * 0.01f; },
    },
    new renodx::utils::settings::Setting{
        .key = "ColorGradeFlare",
        .binding = &shader_injection.tone_map_flare,
        .default_value = 0.f,
        .label = "Flare",
        .section = "Color Grading",
        .tooltip = "Flare/Glare Compensation",
        .max = 100.f,
        .is_enabled = []() { return shader_injection.tone_map_type == 3; },
        .parse = [](float value) { return value * 0.02f; },
    },
    new renodx::utils::settings::Setting{
        .key = "ColorGradeScene",
        .binding = &shader_injection.color_grade_strength,
        .default_value = 100.f,
        .label = "Scene Grading",
        .section = "Color Grading",
        .tooltip = "Scene grading as applied by the game",
        .max = 100.f,
        .is_enabled = []() { return shader_injection.tone_map_type > 0; },
        .parse = [](float value) { return value * 0.01f; },
    },
    new renodx::utils::settings::Setting{
        .key = "HideUid",
        .binding = &shader_injection.custom_hide_uid,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "UID Text",
        .section = "User Interface",
        .tooltip = "Hides the UID label in the bottom-left corner",
        .labels = {"Visible", "Hidden"},
    },
    new renodx::utils::settings::Setting{
        .key = "PingOpacity",
        .binding = &shader_injection.custom_ping_fade,
        .default_value = 100.f,
        .label = "Ping Opacity",
        .section = "User Interface",
        .tooltip = "Sets the opacity of the ping display in the bottom-left corner",
        .format = "%.0f%%",
        .parse = [](float value) { return 1.f - std::clamp(value, 0.f, 100.f) * 0.01f; },
    },
    new renodx::utils::settings::Setting{
        .key = "SwapChainCustomColorSpace",
        .binding = &shader_injection.swap_chain_custom_color_space,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Custom Color Space",
        .section = "Display Output",
        .tooltip = "Selects output color space"
                   "\nUS Modern for BT.709 D65."
                   "\nJPN Modern for BT.709 D93."
                   "\nUS CRT for BT.601 (NTSC-U)."
                   "\nJPN CRT for BT.601 ARIB-TR-B9 D93 (NTSC-J)."
                   "\nDefault: US CRT",
        .labels = {
            "US Modern",
            "JPN Modern",
            "US CRT",
            "JPN CRT",
        },
        .is_visible = []() { return settings[0]->GetValue() >= 1; },
    },
    new renodx::utils::settings::Setting{
        .key = "IntermediateDecoding",
        .binding = &shader_injection.intermediate_encoding,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        // None: the game's final blit writes linear values to the swap chain.
        .default_value = 1.f,
        .label = "Intermediate Encoding",
        .section = "Display Output",
        .labels = {"Auto", "None", "SRGB", "2.2", "2.4"},
        .is_enabled = []() { return shader_injection.tone_map_type >= 1; },
        .parse = [](float value) {
            if (value == 0) return shader_injection.gamma_correction + 1.f;
            return value - 1.f; },
        .is_visible = []() { return current_settings_mode >= 2; },
    },
    new renodx::utils::settings::Setting{
        .key = "SwapChainDecoding",
        .binding = &shader_injection.swap_chain_decoding,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Swapchain Decoding",
        .section = "Display Output",
        .labels = {"Auto", "None", "SRGB", "2.2", "2.4"},
        .is_enabled = []() { return shader_injection.tone_map_type >= 1; },
        .parse = [](float value) {
            if (value == 0) return shader_injection.intermediate_encoding;
            return value - 1.f; },
        .is_visible = []() { return current_settings_mode >= 2; },
    },
    new renodx::utils::settings::Setting{
        .key = "SwapChainGammaCorrection",
        .binding = &shader_injection.swap_chain_gamma_correction,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Gamma Correction",
        .section = "Display Output",
        .labels = {"None", "2.2", "2.4"},
        .is_enabled = []() { return shader_injection.tone_map_type >= 1; },
        .is_visible = []() { return current_settings_mode >= 2; },
    },
    new renodx::utils::settings::Setting{
        .key = "SwapChainClampColorSpace",
        .binding = &shader_injection.swap_chain_clamp_color_space,
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 2.f,
        .label = "Clamp Color Space",
        .section = "Display Output",
        .labels = {"None", "BT709", "BT2020", "AP1"},
        .is_enabled = []() { return shader_injection.tone_map_type >= 1; },
        .parse = [](float value) { return value - 1.f; },
        .is_visible = []() { return current_settings_mode >= 2; },
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Vanilla",
        .section = "Color Grading Templates",
        .group = "button-line-1",
        .tint = 0x452F7A,
        .on_change = []() {
          renodx::utils::settings::UpdateSetting("ToneMapType", 3.f);
          renodx::utils::settings::UpdateSetting("ToneMapScaling", 0.f);
          renodx::utils::settings::UpdateSetting("ToneMapWorkingColorSpace", 0.f);
          renodx::utils::settings::UpdateSetting("ToneMapHueProcessor", 0.f);
          renodx::utils::settings::UpdateSetting("ToneMapHueShift", 0.f);
          renodx::utils::settings::UpdateSetting("ToneMapHueCorrection", 100.f);
          renodx::utils::settings::UpdateSetting("ColorGradeExposure", 1.f);
          renodx::utils::settings::UpdateSetting("ColorGradeHighlights", 50.f);
          renodx::utils::settings::UpdateSetting("ColorGradeShadows", 50.f);
          renodx::utils::settings::UpdateSetting("ColorGradeContrast", 50.f);
          renodx::utils::settings::UpdateSetting("ColorGradeSaturation", 50.f);
          renodx::utils::settings::UpdateSetting("ColorGradeBlowout", 0.f);
          renodx::utils::settings::UpdateSetting("ColorGradeFlare", 0.f);
          renodx::utils::settings::UpdateSetting("ColorGradeScene", 100.f);
        },
    },
    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "HDR Look",
        .section = "Color Grading Templates",
        .group = "button-line-1",
        .tint = 0xF8CB7C,
        .on_change = []() {
          renodx::utils::settings::UpdateSetting("ToneMapType", 3.f);
          renodx::utils::settings::UpdateSetting("ToneMapWorkingColorSpace", 2.f);
          renodx::utils::settings::UpdateSetting("ToneMapHueProcessor", 1.f);
          renodx::utils::settings::UpdateSetting("ToneMapHueShift", 0.f);
          renodx::utils::settings::UpdateSetting("ToneMapHueCorrection", 0.f);
          renodx::utils::settings::UpdateSetting("ColorGradeExposure", 1.f);
          renodx::utils::settings::UpdateSetting("ColorGradeHighlights", 50.f);
          renodx::utils::settings::UpdateSetting("ColorGradeShadows", 47.f);
          renodx::utils::settings::UpdateSetting("ColorGradeContrast", 50.f);
          renodx::utils::settings::UpdateSetting("ColorGradeSaturation", 55.f);
          renodx::utils::settings::UpdateSetting("ColorGradeBlowout", 35.f);
          renodx::utils::settings::UpdateSetting("ColorGradeFlare", 40.f);
          renodx::utils::settings::UpdateSetting("ColorGradeScene", 100.f);
        },
    },    new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "HDR Look 2",
        .section = "Color Grading Templates",
        .group = "button-line-1",
        .tint = 0xDB9D47,
        .on_change = []() {
          renodx::utils::settings::UpdateSetting("ToneMapType", 3.f);
          renodx::utils::settings::UpdateSetting("ToneMapScaling", 0.f);
          renodx::utils::settings::UpdateSetting("ToneMapWorkingColorSpace", 2.f);
          renodx::utils::settings::UpdateSetting("ToneMapHueProcessor", 1.f);
          renodx::utils::settings::UpdateSetting("ToneMapHueShift", 0.f);
          renodx::utils::settings::UpdateSetting("ToneMapHueCorrection", 100.f);
          renodx::utils::settings::UpdateSetting("ColorGradeExposure", 1.f);
          renodx::utils::settings::UpdateSetting("ColorGradeHighlights", 50.f);
          renodx::utils::settings::UpdateSetting("ColorGradeShadows", 40.f);
          renodx::utils::settings::UpdateSetting("ColorGradeContrast", 42.f);
          renodx::utils::settings::UpdateSetting("ColorGradeSaturation", 67.f);
          renodx::utils::settings::UpdateSetting("ColorGradeBlowout", 35.f);
          renodx::utils::settings::UpdateSetting("ColorGradeFlare", 40.f);
          renodx::utils::settings::UpdateSetting("ColorGradeScene", 100.f);
        },
    },
};

void OnPresetOff() {
  //   renodx::utils::settings::UpdateSetting("toneMapType", 0.f);
  //   renodx::utils::settings::UpdateSetting("toneMapPeakNits", 203.f);
  //   renodx::utils::settings::UpdateSetting("toneMapGameNits", 203.f);
  //   renodx::utils::settings::UpdateSetting("toneMapUINits", 203.f);
  //   renodx::utils::settings::UpdateSetting("toneMapGammaCorrection", 0);
  //   renodx::utils::settings::UpdateSetting("colorGradeExposure", 1.f);
  //   renodx::utils::settings::UpdateSetting("colorGradeHighlights", 50.f);
  //   renodx::utils::settings::UpdateSetting("colorGradeShadows", 50.f);
  //   renodx::utils::settings::UpdateSetting("colorGradeContrast", 50.f);
  //   renodx::utils::settings::UpdateSetting("colorGradeSaturation", 50.f);
  //   renodx::utils::settings::UpdateSetting("colorGradeLUTStrength", 100.f);
  //   renodx::utils::settings::UpdateSetting("colorGradeLUTScaling", 0.f);
}


bool initialized = false;

// The photo readback copies an upgraded float texture into the game's 8-bit staging texture. D3D11
// drops copies between format families, so the photo came out black. Convert through an 8-bit
// temporary and copy that instead. Returns the temporary, or 0 when the copy needs no help.
reshade::api::resource ConvertReadbackSource(reshade::api::command_list* cmd_list, reshade::api::resource source,
                                             reshade::api::resource destination) {
  auto* device = cmd_list->get_device();
  auto desc = device->get_resource_desc(destination);
  if (desc.heap == reshade::api::memory_heap::gpu_only) return {0u};
  const auto source_desc = device->get_resource_desc(source);
  const auto source_format = source_desc.texture.format;
  if (reshade::api::format_to_typeless(source_format) == reshade::api::format_to_typeless(desc.texture.format)) return {0u};
  // shortcut: same-size readbacks only (the photo's case); a scaling pass would be needed otherwise.
  if (source_desc.texture.width != desc.texture.width || source_desc.texture.height != desc.texture.height) return {0u};

  const auto target_format = desc.texture.format;
  desc.heap = reshade::api::memory_heap::gpu_only;
  desc.texture.format = reshade::api::format_to_typeless(target_format);
  desc.usage = reshade::api::resource_usage::render_target | reshade::api::resource_usage::copy_source;
  desc.flags = reshade::api::resource_flags::none;
  reshade::api::resource temp = {0u};
  if (!device->create_resource(desc, nullptr, reshade::api::resource_usage::render_target, &temp)) {
    reshade::log::message(reshade::log::level::warning, "Azur photo readback: temporary texture failed");
    return {0u};
  }

  // The game writes 8-bit typeless targets through sRGB views (linear rendering), so encode on write.
  renodx::utils::render::RenderPass pass;
  pass.render_target_slots.resources = {temp};
  pass.render_target_slots.view_descs = {reshade::api::resource_view_desc(
      (desc.texture.format == target_format) ? reshade::api::format_to_default_typed(target_format, 1) : target_format)};
  pass.shader_resource_slots.resources = {source};
  pass.shader_resource_slots.view_descs = {reshade::api::resource_view_desc(reshade::api::format_to_default_typed(source_format, 0))};
  pass.pipeline_subobjects.vertex_shader = __swap_chain_proxy_vertex_shader_dx11;
  pass.pipeline_subobjects.pixel_shader = __save_photo_pixel_shader_dx11;
  pass.render_target_load_op = reshade::api::render_pass_load_op::discard;
  const bool rendered = pass.Render(cmd_list);
  pass.DestroyAll(cmd_list);
  if (!rendered) {
    reshade::log::message(reshade::log::level::warning, "Azur photo readback: conversion failed");
    device->destroy_resource(temp);
    return {0u};
  }
  return temp;
}

// Returning true skips the game's copy, which would fail anyway.
bool OnCopyResource(reshade::api::command_list* cmd_list, reshade::api::resource source, reshade::api::resource destination) {
  const auto temp = ConvertReadbackSource(cmd_list, source, destination);
  if (temp.handle == 0u) return false;
  cmd_list->copy_resource(temp, destination);
  cmd_list->get_device()->destroy_resource(temp);  // D3D11 keeps it alive until the copy is done
  return true;
}

bool OnCopyTextureRegion(reshade::api::command_list* cmd_list, reshade::api::resource source,
                         uint32_t source_subresource, const reshade::api::subresource_box* source_box,
                         reshade::api::resource destination, uint32_t destination_subresource,
                         const reshade::api::subresource_box* destination_box, reshade::api::filter_mode filter) {
  if (source_subresource != 0u) return false;  // the temporary has a single subresource
  const auto temp = ConvertReadbackSource(cmd_list, source, destination);
  if (temp.handle == 0u) return false;
  cmd_list->copy_texture_region(temp, 0u, source_box, destination, destination_subresource, destination_box, filter);
  cmd_list->get_device()->destroy_resource(temp);
  return true;
}

}  // namespace

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX";
extern "C" __declspec(dllexport) constexpr const char* DESCRIPTION = "RenoDX for Azur Promilia v" MOD_VERSION;

BOOL APIENTRY DllMain(HMODULE h_module, DWORD fdw_reason, LPVOID lpv_reserved) {
  switch (fdw_reason) {
    case DLL_PROCESS_ATTACH:
      if (!reshade::register_addon(h_module)) return FALSE;

      if (!initialized) {
        renodx::mods::shader::force_pipeline_cloning = true;
        renodx::mods::shader::expected_constant_buffer_space = 50;
        renodx::mods::shader::expected_constant_buffer_index = 13;
        renodx::mods::shader::allow_multiple_push_constants = true;

        renodx::mods::swapchain::expected_constant_buffer_index = 13;
        renodx::mods::swapchain::expected_constant_buffer_space = 50;
        renodx::mods::swapchain::use_resource_cloning = true;
        renodx::mods::swapchain::swap_chain_proxy_shaders = {
            {
                reshade::api::device_api::d3d11,
                {
                    .vertex_shader = __swap_chain_proxy_vertex_shader_dx11,
                    .pixel_shader = __swap_chain_proxy_pixel_shader_dx11,
                },
            },
            {
                reshade::api::device_api::d3d12,
                {
                    .vertex_shader = __swap_chain_proxy_vertex_shader_dx12,
                    .pixel_shader = __swap_chain_proxy_pixel_shader_dx12,
                },
            },
        };

        {
          auto* setting = new renodx::utils::settings::Setting{
              .key = "SwapChainForceBorderless",
              .value_type = renodx::utils::settings::SettingValueType::INTEGER,
              .default_value = 0.f,
              .label = "Force Borderless",
              .section = "Display Output",
              .tooltip = "Forces fullscreen to be borderless for proper HDR",
              .labels = {
                  "Disabled",
                  "Enabled",
              },
              .on_change_value = [](float previous, float current) { renodx::mods::swapchain::force_borderless = (current == 1.f); },
              .is_global = true,
              .is_visible = []() { return current_settings_mode >= 2; },
          };
          renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
          renodx::mods::swapchain::force_borderless = (setting->GetValue() == 1.f);
          settings.push_back(setting);
        }

        {
          auto* setting = new renodx::utils::settings::Setting{
              .key = "SwapChainPreventFullscreen",
              .value_type = renodx::utils::settings::SettingValueType::INTEGER,
              .default_value = 0.f,
              .label = "Prevent Fullscreen",
              .section = "Display Output",
              .tooltip = "Prevent exclusive fullscreen for proper HDR",
              .labels = {
                  "Disabled",
                  "Enabled",
              },
              .on_change_value = [](float previous, float current) { renodx::mods::swapchain::prevent_full_screen = (current == 1.f); },
              .is_global = true,
              .is_visible = []() { return current_settings_mode >= 2; },
          };
          renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
          renodx::mods::swapchain::prevent_full_screen = (setting->GetValue() == 1.f);
          settings.push_back(setting);
        }

        {
          auto* setting = new renodx::utils::settings::Setting{
              .key = "SwapChainEncoding",
              .binding = &shader_injection.swap_chain_encoding,
              .value_type = renodx::utils::settings::SettingValueType::INTEGER,
              .default_value = 4.f,
              .label = "Encoding",
              .section = "Display Output",
              .labels = {"None", "SRGB", "2.2", "2.4", "HDR10", "scRGB"},
              .is_enabled = []() { return shader_injection.tone_map_type >= 1; },
              .on_change_value = [](float previous, float current) {
                bool is_hdr10 = current == 4;
                shader_injection.swap_chain_encoding_color_space = (is_hdr10 ? 1.f : 0.f);
                // return void
              },
              .is_global = true,
              .is_visible = []() { return current_settings_mode >= 2; },
          };
          renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
          bool is_hdr10 = setting->GetValue() == 4;
          renodx::mods::swapchain::SetUseHDR10(is_hdr10);
          renodx::mods::swapchain::use_resize_buffer = setting->GetValue() < 4;
          shader_injection.swap_chain_encoding_color_space = is_hdr10 ? 1.f : 0.f;
          settings.push_back(setting);
        }

        // UI composite target after UberPost (Utils/Blit sRGB->linear writes it through an sRGB view,
        // the final blit copies it to the swap chain). It is at render resolution, which can differ
        // from the swap chain size, so match by aspect ratio.
        renodx::mods::swapchain::swap_chain_upgrade_targets.push_back({
            .old_format = reshade::api::format::r8g8b8a8_typeless,
            .new_format = reshade::api::format::r16g16b16a16_typeless,
            .use_resource_view_cloning = true,
            .aspect_ratio = static_cast<float>(renodx::mods::swapchain::SwapChainUpgradeTarget::BACK_BUFFER),
            .usage_include = reshade::api::resource_usage::render_target,
        });

        settings.push_back(new renodx::utils::settings::Setting{
            .value_type = renodx::utils::settings::SettingValueType::TEXT,
            .label = "Version: " MOD_VERSION,
            .section = "Misc",
        });

        settings.push_back(new renodx::utils::settings::Setting{
            .value_type = renodx::utils::settings::SettingValueType::CUSTOM,
            .section = "Misc",
            .on_draw = []() {
#ifndef RENODX_UPDATE_ASSET
              const int state = update_state.load();
              if (state == 1) {
                ImGui::TextUnformatted("Checking for updates...");
                return false;
              }
              if (ImGui::Button("Check for Updates")) {
                update_state = 1;
                // shortcut: detached thread, unloading the addon mid-check (a few seconds) could crash; join on detach if that shows up.
                std::thread(CheckForUpdates).detach();
              }
              ImGui::SameLine();
#endif
              if (ImGui::Button("Changelog")) {
                renodx::utils::platform::LaunchURL("https://github.com/pmnoxx/renodx-neo/blob/master/src/games/azur-promilia/CHANGELOG.md");
              }
#ifdef RENODX_UPDATE_ASSET
              renodx::utils::addon_update::DrawOverlay();
#else
              if (state == 2) {
                ImGui::SameLine();
                ImGui::TextUnformatted(update_result.c_str());
                if (update_available && ImGui::Button("Download")) {
                  renodx::utils::platform::LaunchURL("https://github.com/pmnoxx/renodx-neo/releases/download/snapshot/renodx-azur-promilia.addon64");
                }
              }
#endif
              return false;
            },
        });

        reshade::register_event<reshade::addon_event::copy_resource>(OnCopyResource);
        reshade::register_event<reshade::addon_event::copy_texture_region>(OnCopyTextureRegion);

        initialized = true;
      }

      break;
    case DLL_PROCESS_DETACH:
      reshade::unregister_event<reshade::addon_event::copy_resource>(OnCopyResource);
      reshade::unregister_event<reshade::addon_event::copy_texture_region>(OnCopyTextureRegion);
      reshade::unregister_addon(h_module);
      break;
  }

  renodx::utils::settings::Use(fdw_reason, &settings, &OnPresetOff);
  renodx::mods::swapchain::Use(fdw_reason, &shader_injection);
  renodx::mods::shader::Use(fdw_reason, custom_shaders, &shader_injection);

  return TRUE;
}
