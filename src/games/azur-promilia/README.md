# RenoDX for Azur Promilia

**Version:** 1.2.7

An experimental RenoDX addon for Azur Promilia. It upgrades the game's post-processing and UI resources for HDR output and provides tone mapping, color grading, display output, and optional UI ID hiding controls.

## Resource upgrades

The following resource upgrades are enabled by default at output size:

- `R8G8B8A8_TYPELESS`
- `R8G8B8A8_UNORM`
- `R8G8B8A8_UNORM_SRGB`

Other resource format upgrades default to Off. The resource upgrade controls are available in Advanced settings.

The addon version is also shown at the bottom of the settings UI under **Misc**.

## Build

Build the `azur-promilia` target. The expected artifact is `renodx-azur-promilia.addon64`.

The version check reads `renodx-azur-promilia-version.txt` from the GitHub snapshot release. CI uploads it after verifying that the release contains the signed add-on from the same build.

## Manual verification

Load the addon through ReShade in Azur Promilia, confirm the RenoDX settings appear, and check that the three listed resource upgrades use Output size by default. Verify HDR output and tone mapping in game.

On a fresh configuration, confirm **User Interface → UID Text** defaults to **Visible** and the UID appears. In gameplay with a controller, switch **UID Text** between **Visible** and **Hidden** while the controller's **L** icon is visible directly above the UID. Check that the entire UID disappears in **Hidden** and returns in **Visible**. The full **L** icon and ping readout should remain visible in both states. Repeat with the Anima card HUD open and check all five cards and their counts.

Repeat the toggle on the screen with the **Details** (`詳細`) tab selected and the **LB** prompt visible. The selected tab's background and label should stay intact. In gameplay with keyboard prompts, check that the **Enter**, **Tab**, and **X** controls remain intact and that no triangles stretch out from the HUD.

With RenoDRT enabled, check a bright scene that uses a `PostProcess2D` color LUT. Highlights should exceed Game Brightness while the LUT still affects the image. Switch to Vanilla to check the original SDR behavior.
