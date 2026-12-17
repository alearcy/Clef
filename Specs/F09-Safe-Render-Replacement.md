# F09 — Safe render replacement and format validation

Extends [D80](D80-Render-Mixdown-Stems.md). [Evidence](../Evidence/F09-Safe-Render-Replacement.md).

## Contract

A render owns a destination only after a complete, verified file has replaced it. Apply this to Render and Render Again, mix and stems, every range, speed and format. The unit of success is one file. Keep earlier successful files if a later file fails. Preserve the existing Replace all, Keep both and Cancel choices, naming, gains, dither and import rules.

- WAV supports 16/24-bit PCM and 32-bit float. AIFF and FLAC support 16/24-bit PCM. MP3 uses LAME and a bitrate. Share the capability check between settings, dialog and encoder. Apply the existing FLAC fallback of 24 bits to obsolete AIFF float presets and last settings in memory. Leave the project untouched on load. Reject an unsupported direct encoder request before opening any output.
- Reuse the [approved D80 dialog](../UI/Library/views/render.md) and its disabled bit-depth state. Identify the selected format in its tooltip. No new control or command.
- Encode to a unique sibling on the destination volume. Check input reads, encoding, finalization and the resulting file before publishing. Reopen the result and verify channels, rate, word length and frame count for lossless formats. For MP3 allow codec delay, padding and rate conversion. Reject empty, unreadable or incomplete output.
- Use one atomic rename. Never delete or truncate the old file first or fall back to copying over it. On failure or cancellation before publication remove only the temporary output, report the error and exclude the failed file from the outcome. Keep disk work off the audio callback. A process killed before rename may leave a temporary sibling. Power-loss durability and all-or-nothing batch replacement are outside this fix.

## Verification

1. Reproduce the old AIFF 24 → 32 overwrite on disposable files. Check the original bytes after rejection. Check successful replacement and publication to a new name.
2. Exercise encoder failure after the temporary file exists and a failed final rename. Check the destination and absence of temporary debris. Cancel before publication. Test both a fresh destination and an existing one.
3. Exercise WAV, AIFF, FLAC and LAME when installed. Retain the D80 null, normalization and preset regressions. Confirm obsolete presets, format switching, Render Again and Keep both through real components.
4. Build the app. Run RenderPlayback and RenderUI, compare the dialog state with the approved view, and record local results separately from CI. No audio graph change.
