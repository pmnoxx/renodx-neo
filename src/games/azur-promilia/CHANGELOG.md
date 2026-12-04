# Changelog

## 1.2.9 — 2026-12-04

- Hue Shift defaults to 0, and every preset (Vanilla, HDR Look, HDR Look 2) sets it to 0. Hue shift taken from the SDR grade turned brightly lit skin yellow-green.

## 1.2.8 — 2026-12-04

- **HDR Look 2** preset Hue Shift set to 50. At 100, brightly lit skin in cutscene close-ups turned yellow-green.
- **User Interface → Ping Opacity** fades or hides the bottom-left latency readout and signal bars, independent of **UID Text**.

## 1.2.7 — 2026-11-29

- Check for updates against the published snapshot version. CI publishes the version after verifying the matching signed add-on.

## 1.2.6 — 2026-11-29

- Fixed UID Text remaining visible when set to Hidden. Hiding the UID changes only text opacity, preserving nearby HUD controls.

## 1.2.5 — 2026-11-29

- UID Text defaults to Visible.

## 1.2.4 — 2026-11-29

- Fixed Anima cards and counts being clipped or hidden when UID Text was set to Hidden.

## 1.2.3 — 2026-11-28

- **Misc** section: **Changelog** button opens this file on GitHub.

## 1.2.2 — 2026-11-28

- **HDR Look 2** preset saturation set to 67.
- **Misc** section: **Check for Updates** compares the installed version with GitHub and offers a download.

## 1.2.1 — 2026-11-28

- Grass no longer turns black when **Flare** is raised.
- **HDR Look** and **HDR Look 2** presets use Flare 40.
- Display Commander debug pipe can read and change addon settings (`RenoDXDebugCommand` export).

## 1.2.0 — 2026-11-28

- Photo mode saves are no longer black.
- **Vanilla** and **HDR Look 2** presets.
- Removed the Resource Upgrades and Display Proxy settings from the UI.

## 1.1.0 — 2026-11-28

- Photo mode soft light, grain, and color LUT filters (`0x47483AE3`, `0x9ABC5801`, `0x39F8E689`, `0xCF1767F7`, `0xD467FF28`) keep HDR highlights instead of clamping to paper white.
- The final anti-aliasing pass (`0xF7657A0B`) no longer clamps its output.

## 1.0.0 — 2026-11-28

- Photo mode no longer caps highlights at paper white: the photo color filter (`0x2C2757D1`) keeps HDR values through exposure, white balance, contrast, and saturation.

## 0.4.0 — 2026-11-27

- Preserve HDR highlights through all four `PostProcess2D` shader variants, including when the game applies a color LUT.

## 0.2.0 — 2026-11-27

- Display the addon version in the final **Misc** section of the settings UI.
- Update the exported addon description to RenoDX for Azur Promilia v0.2.0.
- Default `R8G8B8A8_TYPELESS`, `R8G8B8A8_UNORM`, and `R8G8B8A8_UNORM_SRGB` resource upgrades to Output size.

## 0.1.0 — 2026-11-27

- Initial Azur Promilia addon with HDR tone mapping and optional UID hiding.
