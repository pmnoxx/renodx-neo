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

In update-enabled builds, **Misc → Update** downloads the Azur Promilia add-on from the GitHub Snapshot release into the current add-on directory. It verifies the Authenticode signature against the public key built from `renodx-neo-signing-public-key.pem` and checks the signed add-on identity and build version. It then renames the current add-on to `.addon64.version_1_2_7` (using the installed version) and puts the verified download at the original path. If that backup name already exists, it adds the installed file's build number to preserve the earlier backup.

Restart the game to load the updated add-on. If DevKit is installed, use a compatible build before restarting. Builds compiled without the updater keep the version check and download link.

## Manual verification

In an update-enabled build with a newer signed Snapshot available, click **Update** in **Misc** and confirm the original file becomes the versioned backup and the new file occupies the original name. Restart and confirm ReShade loads the new build. A file signed with another key, a tampered download, or an older build should leave the installed add-on in place.

Load the addon through ReShade in Azur Promilia, confirm the RenoDX settings appear, and check that the three listed resource upgrades use Output size by default. Verify HDR output and tone mapping in game.

On a fresh configuration, confirm **User Interface → UID Text** defaults to **Visible** and the UID appears. In gameplay with a controller, switch **UID Text** between **Visible** and **Hidden** while the controller's **L** icon is visible directly above the UID. Check that the entire UID disappears in **Hidden** and returns in **Visible**. The full **L** icon and ping readout should remain visible in both states. Repeat with the Anima card HUD open and check all five cards and their counts.

Repeat the toggle on the screen with the **Details** (`詳細`) tab selected and the **LB** prompt visible. The selected tab's background and label should stay intact. In gameplay with keyboard prompts, check that the **Enter**, **Tab**, and **X** controls remain intact and that no triangles stretch out from the HUD.

With RenoDRT enabled, check a bright scene that uses a `PostProcess2D` color LUT. Highlights should exceed Game Brightness while the LUT still affects the image. Switch to Vanilla to check the original SDR behavior.
