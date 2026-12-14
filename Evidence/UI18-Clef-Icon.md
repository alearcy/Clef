# UI18 — Clef application icon

## 2026-12-13

The composer selected the B3–B5 hybrid from the [approved artwork](../UI/Brand/Clef-Dock.svg).
The original Debug bundle had an empty `CFBundleIconFile`. No installer target was present.

### Assets

- Rendered the approved SVGs with `@resvg/resvg-js` 2.6.2 at 16, 32, 128, 256 and 512 points,
  each at 1× and 2×. Used `Clef-Dock-Small.svg` for widths of 16 and 32 pixels.
  The 1024 px renders and the 32 px Dock render matched the approved PNGs byte for byte.
- Ran `rtk proxy iconutil -c icns` on each iconset and `rtk proxy iconutil -c iconset`
  on both results. All 20 representations had the expected dimensions, alpha and opaque
  colours. Only the RGB values of translucent edge pixels in 16 and 32 pt 1× images
  changed during conversion. The build consumes the finished ICNS directly so the full
  set of representations survives packaging.

### Bundle checks

- `rtk proxy cmake --build build-tracktion-matched --target ClefApp --parallel 6`
  and `rtk proxy cmake --build build-release --target ClefApp --parallel 4` passed.
  Both builds used the JUCE checkout under the pinned Tracktion tree.
- Compared both Info.plist dictionaries against the original Debug one. Only
  `CFBundleIconFile` changed. The referenced resources matched `UI/Brand/Clef-Dock.icns`
  byte for byte. The installer box remains a separate distribution asset.
- Rendered the [macOS file icon](../UI/Library/snapshots/ui18-clef-icon.png) at 256 px
  with `NSWorkspace.icon(forFile:)`. Debug and RelWithDebInfo returned identical PNGs.
  The system adds a slight edge highlight. The curls, yellow diamond and fourth line,
  and staggered white lines match the selected design.
- Repeated the resource and macOS icon checks after linking. The open Debug session
  was left running.

### Dock follow-up

The composer still saw the generic icon in the Dock. The pinned item referenced
the Debug build. Its bundle directory still had the November timestamp, although
the executable, plist and resource were newer. Clef had exited before the refresh.
Updated both bundle directory timestamps, registered the Debug bundle with
`lsregister -f` and restarted the Dock with `rtk proxy killall -TERM Dock`.
The Dock restarted with the same Clef entry and path. Finder's Get Info window
showed the hybrid in its header and preview. Direct Dock inspection timed out.
The composer confirmed the new icon was visible in the Dock after the refresh.
Branch CI and merge into main remain pending.
