# Arknights EN RenoDX

This experimental D3D11 mod preserves combat highlights in FP16 through Unity's post-processing and UI composite. It decodes the resulting sRGB image and presents BT.2020 PQ on an HDR10 swapchain. SDR white maps to 203 nits and recovered highlights roll off toward 1,000 nits.

## Verification

1. Build `arknights` and `devkit` with the x64 preset. Install `renodx-arknights.addon64` and `renodx-devkit.addon64` beside `Arknights.exe` in a ReShade installation with add-on support.
2. Enable Windows HDR, launch the game, and check the ReShade log for both add-ons and the HDR10 swapchain.
3. In a combat stage, verify that the UI and combat effects display correctly. With DevKit, capture a frame with additive effects and confirm that the final blit reads from FP16 and retains RGB values above 1.0.
