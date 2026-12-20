# UX and Reliability Audit

**Repository:** Suushian/Vortex-Plugin  
**Base:** `main` at `b6c06b50ceb87fb5e1c0ab75847476afb32214d5`  
**Review type:** Static source review of the JUCE desktop-plugin UI, keyboard interaction, accessibility metadata, cancellation, and WAV export/recovery. The project pins JUCE 9.0.7.

## Findings

### Fixed — High: custom controls lacked a complete keyboard and accessibility path
- **Locations:** `Source/Plugin/PluginEditor.h`, `Source/Plugin/PluginEditor.cpp`, `Source/Plugin/UI/OnyxControls.cpp`.
- **User impact:** controls implemented primarily with mouse callbacks were not reliably discoverable or operable through keyboard navigation or assistive technology.
- **Changes:**
  - Added an explicit keyboard-focus container and deterministic Tab order for the editor's interactive controls and dynamically-created variation tiles.
  - Enabled keyboard focus for custom controls and added visible high-contrast focus outlines that repaint on focus transitions.
  - Added JUCE accessibility handlers with appropriate button/slider roles, meaningful names and descriptions, and press actions for custom controls.
  - Added a ranged numeric value interface for the Bars, Grid, and Transpose knobs.
  - Added Space/Enter activation for audition and primary actions; arrow keys adjust knobs, Home/End select their limits, and R resets a knob.
  - Added E on the main-loop row and variation tiles to reveal the corresponding already-rendered WAV in the system file manager. Mouse drag-to-host remains available.
  - Added screen-reader announcements for status transitions and accessible context for the editor and waveform.
  - Updated the Load sample control's accessible name and description when it changes to Cancel.
- **Verification:** implementation was checked against the JUCE 9.0.7 accessibility and component APIs. This is a source-level/API review, not a substitute for compiling the plugin or testing Narrator/VoiceOver in a host.

### Fixed — Medium: variation export failures were silent
- **Location:** `Source/Plugin/PluginEditor.cpp`, `VortexAudioProcessorEditor::exportRenderedLoop()`.
- **Evidence:** failed calls to `vortex::io::exportLoop()` for a variation previously executed `continue` without recording a failure or surfacing a notice.
- **User impact:** the main loop could be reported as ready while one or more variation WAVs were missing, with no explanation or recovery hint.
- **Change:** count failed variation exports and surface an actionable notice to check the Renders directory permissions and available disk space. Successful variations and the main loop remain usable.
- **Additional recovery:** missing variation WAVs are regenerated individually by matching the selected variation's style, without rebuilding the tile collection. This avoids destroying a tile while its mouse or keyboard callback is still executing and preserves the correct selection when other variation exports have failed.
- **Regression coverage:** the existing automated test suite does not directly exercise this editor export-notice branch.

### Fixed — Medium: no explicit cancel/recovery control during long operations
- **Locations:** `Source/Plugin/PluginEditor.cpp`, editor constructor, `keyPressed()`, `applyStateToUi()`, and `cancelJobFromUi()`.
- **Change:** the existing Load sample control changes to **Cancel** while a worker is active. Activating it retires the worker through the existing non-blocking cancellation path, invalidates its job ID so late callbacks are ignored, restores the normal UI state, and displays a recovery message. Escape provides the same action.
- **Regression coverage:** runtime verification is still required for cancel/restart during both decoding and rendering, repeated cancellation, and late callbacks.

## Validation still required

The source changes above are implemented, but the following checks have **not** been run in this environment:

1. Build the VST3 target with the repository's pinned JUCE 9.0.7 toolchain and run both existing test executables (`VortexCoreTests` and `VortexTests`).
2. Open the plugin in a supported DAW and verify focus order, focus visibility, Space/Enter/arrow/Home/End/R shortcuts, cancel/restart, file reveal, and mouse drag-to-host.
3. Verify the accessibility tree and spoken names/values/status announcements with Windows Narrator and macOS VoiceOver.
4. Verify behavior at the plugin's fixed 900x620 editor size and on each supported operating system/host combination.

No claim of WCAG 2.2 AA conformance is made until the keyboard and assistive-technology checks above have passed.

## Scope and limitations

- Reviewed the JUCE editor, custom control implementation, export flow, processor-facing UI state, project build configuration, and the pinned JUCE accessibility API.
- The latest recorded CI result on `main` predates this branch and is not evidence that these changes compile or pass tests.
- No build, GitHub Actions run, GUI screenshot, plugin-host interaction, screen-reader session, macOS/Linux build, or DAW drag-and-drop session was performed. The repository's push trigger only includes `main` and `phase/**`; this `fix/**` branch does not match it, and no PR was opened. The available GitHub connection did not expose a workflow-dispatch action.
- No PR, merge, or release was created.
