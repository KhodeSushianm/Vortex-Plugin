# UX and Reliability Audit

**Repository:** Suushian/Vortex-Plugin  
**Base:** `main` at `b6c06b50ceb87fb5e1c0ab75847476afb32214d5`  
**Review type:** Static source review of the JUCE desktop-plugin UI and export flow. No DAW host or rendered UI session was available.

## Findings

### Fixed — Medium: variation export failures were silent
- **Location:** `Source/Plugin/PluginEditor.cpp`, `VortexAudioProcessorEditor::exportRenderedLoop()`
- **Evidence:** failed calls to `vortex::io::exportLoop()` for a variation previously executed `continue` without recording a failure or surfacing a notice.
- **User impact:** the main loop could be reported as ready while one or more variation WAVs were missing, with no explanation or recovery hint.
- **Change:** count failed variation exports and surface an actionable notice to check the Renders directory permissions and available disk space. Successful variations and the main loop remain usable.
- **Regression coverage:** build/CI is required; the current automated test suite exercises the core engine and JUCE integration, but does not directly exercise this editor export-notice branch.

### Open — High: custom controls have no demonstrated keyboard/screen-reader path
- **Locations:** `Source/Plugin/PluginEditor.h` custom controls (`VortexKnob`, `VortexHeroButton`, `VortexMainRow`, `VortexResultTile`); `Source/Plugin/PluginEditor.cpp` editor constructor and `keyPressed()`.
- **Evidence:** interaction is primarily implemented through mouse callbacks; the editor handles Space and Return, but the reviewed declarations do not expose dedicated accessible names/roles or a complete keyboard interaction model for the custom controls.
- **User impact:** users relying on keyboard navigation or assistive technology may not be able to discover or operate the primary controls.
- **Recommended follow-up:** implement JUCE accessibility handlers/roles and focus traversal; provide keyboard-operable value adjustment and visible focus indication; verify with a screen reader and keyboard-only session. This requires runtime validation before claiming WCAG conformance.

### Open — Medium: no explicit cancel/recovery control during long operations
- **Locations:** `Source/Plugin/PluginEditor.h` editor controls; `Source/Plugin/PluginEditor.cpp` `beginLoad()`, `beginSlice()`, `cancelJob()`, `applyStateToUi()`.
- **Evidence:** worker cancellation exists internally, but no visible cancel action is wired into the editor; controls including sample loading are disabled while a job is active.
- **User impact:** a user who selects the wrong sample or starts an unwanted render has no obvious in-product way to stop and recover without closing/reopening the editor.
- **Recommended follow-up:** add a clearly labelled Cancel action during load/render, confirm cancellation state, and test thread retirement and late-callback handling under repeated cancel/restart.

## Scope and limitations

- Reviewed the JUCE editor, processor-facing UI declarations, export flow, project README and build/test configuration.
- The repository's latest recorded CI run passed the two existing test suites (2/2); that result predates this branch's changes and is not evidence that this patch passes CI.
- No GUI screenshot, plugin-host interaction, screen-reader session, macOS/Linux build, or DAW drag-and-drop session was performed.
- No claim of full accessibility conformance or host compatibility is made.
