# Changelog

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
