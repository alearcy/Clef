# UI18 — Clef application icon

[Approved B3–B5 artwork](../UI/Brand/Clef-Dock.svg) · [Icon rules](../UI/Library/components/icons.md#application-identity) · [Evidence](../Evidence/UI18-Clef-Icon.md)

Use the approved hybrid as the macOS application icon in Finder and the Dock.
Bundle `Clef-Dock.icns` with ClefApp and reference it from `CFBundleIconFile`.
Keep the [installer artwork](../UI/Brand/Clef-Installer.svg) and its ICNS file separate
from the application. Preserve the existing bundle identifier and project associations.

## Acceptance

Check the 1× and 2× representations of both icons at 16, 32, 128, 256 and 512 points.
Verify the Debug and RelWithDebInfo bundles, compare the macOS icon to the approved
artwork and confirm the icon in Finder and the Dock after launch. Require green CI
on the revision merged into main.
