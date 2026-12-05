# Changelog

All notable changes to **TramiLoop** (`trami-loop`) will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [0.7.0] - 2026-12-05

### Added
- **Collapsible Track Folders**: Create named, color-coded folders for tracks (`+ Track → Add Track Folder`, right-click → **Create Folder from Selected Tracks**, or **Create Empty Folder**), drag tracks directly in and out of folders, collapse/expand with miniature child clip overview bars in the timeline lane, mute/solo all folder tracks together, and persist folders in `.trami` projects with Undo/Redo support.
- **Direct Panel Tab Drag-and-Drop & Multi-Tab Floating Windows**: Drag any panel tab directly from the Bottom, Left, Right, or Floating docks to dock along any edge, detach/tear off into a new floating window, or drop onto another floating window to combine panels into a tabbed detached view (persisted in workspace layouts).
- **Track-Wide MIDI Piano Roll & Clip Selection Highlighting**: Displays all notes across every MIDI clip on the selected MIDI track in song timeline coordinates, automatically switches to the newly selected MIDI track, and highlights selected timeline clip regions and their notes.
- **MIDI Overdub Recording**: Recording over an existing MIDI clip now merges/overdubs the newly recorded notes and CCs into the existing clip instead of stacking overlapping clips.
- **Virtual MIDI Keyboard Track Sync & Layout Support**: Automatically follows the selected MIDI track (live routing, channel, track badge, and GM drum octave for drum tracks), adds **QWERTY / QWERTZ / AZERTY** layout support with regional auto-detection, and upgrades the toolbar steppers and sculpted 3D piano keys.

### Changed
- **Top Ruler Click / Pan / Zoom**: Single-clicking the timeline ruler places the playhead, dragging left/right pans the timeline view, and dragging up/down zooms horizontally — with each action locking out the others until mouse-up.
- **Thumb-Only Volume Sliders**: Track, Mixer, Bus, and Master volume sliders now respond only to dragging their knob/fader cap (never jumping on rail clicks), so clicking anywhere else on a track header simply selects the track.
- **User Layouts Only**: Removed built-in view presets from **View → Layouts** so only saved user layouts are listed.

### Fixed
- **Empty-State Onboarding Hint**: Dynamically sized and wrapped the empty-timeline hint banner so it no longer truncates at startup.

## [0.6.0] - Unreleased

### Added
- Hybrid sample storage: imported library files are referenced in place (no more copying every WAV into the project); recordings, edited waves and slices are still stored in `samples/`. `File → Collect All Samples and Save` makes a project fully self-contained.
- `File → Find Missing Samples...` searches a folder (recursively) and relinks missing audio; offered automatically when opening a project with missing samples.
- **MIDI Tracks, External VST3/AU Instruments & Piano Roll / Drum Editor**:
  - Added pure-C++ MIDI track model (`TrackType::Midi`, `MidiNote`, `MidiCCEvent`, per-track `instrument` slot, MIDI input device/channel routing, and per-track `drumMode`), backwards-compatible `.trami` JSON serialization, and offline WAV export support.
  - Added external VST3/AU instrument hosting (`PluginHost`), lock-free `MidiInputQueue`, hardware/virtual MIDI input configuration (`Settings → MIDI Settings...`), live real-time MIDI recording with live note preview on the timeline clip, and live instrument monitoring even when a MIDI track is unarmed.
  - Added docked **MIDI Piano Roll & GM Drum Editor** (`MIDI` tab) featuring:
    - Switchable **Piano** and **Drum** modes (remembered per MIDI track) with GM drum pad names (`Kick`, `Snare`, `Closed Hat`, etc.), track-colored notes and drum diamonds, single-click & paint-drag hit entry in Drum Mode, and multi-note velocity ramp drawing.
    - **Scale Highlighting & Fold Mode**: Root + Scale selector (`Major`, `Minor`, `Dorian`, `Mixolydian`, `Harm. Minor`, `Pent. Maj`, `Pent. Min`, `Blues`) with in-scale shading, root markers, and row folding to scale or used notes.
    - Absolute grid snap on move/resize (hold `Shift` to bypass), direct **Quantize** button (`Q`) + **Quantize Mode** dropdown (`Starts`, `Starts + Len`, `50% Human`), marquee group selection, `Cmd+C/X/V/D`, right-click **`Select all on note/drum`**, measure-ruler drag zoom + pinch-to-zoom, and vertical zoom (`Alt + Wheel` or scrolling on the key strip).
  - Added always-on-top **Virtual MIDI Keyboard** (`View → Virtual MIDI Keyboard`, `Cmd+K`) with key forwarding from the main window and floating panels.
  - Added recessed **MIDI** activity indicator LCD next to **Performance** in the Transport Bar.
- **Multi-Zone Docking, Detachable Floating Panels & Stored View Layouts**:
  - All 6 dock panels (`Explorer`, `Properties`, `Wave`, `MIDI`, `Mixer`, `FX`) can be docked in **Bottom**, **Left**, or **Right** zones (each with draggable resize splitters and independent open/close controls) or detached into native floating windows with global shortcut forwarding and a `Dock Back` header button.
  - Added `LayoutManager` (`View → Layouts`) with built-in presets (*Default (All Docked)*, *Studio Layout (Side Docks)*, *Dual Screen - Mixer*, *Dual Screen - MIDI & Mixer*, *Focus Timeline*), custom saved layouts, multi-monitor bounds clamping, and automatic last-session restore.
- **Project Safety, Recent Projects & Keyboard Shortcuts**:
  - Added unsaved changes indicator (`*` in the window title) with **Save / Don't Save / Cancel** confirmation before quitting or opening another project.
  - Added **`File → Open Recent`** (persisting the last 8 projects across sessions) and **`Help → Keyboard Shortcuts...`** (`Cmd+/`).
- **Native Menu Bar (`File` | `Edit` | `View` | `Settings` | `Help`)**:
  - Added a cross-platform application menu bar (native macOS system menu bar via `setMacMainMenu`, in-window menu bar on Windows/Linux) with `File`, `Edit`, `View` (`Panels`, `Layouts`, `Virtual MIDI Keyboard`, `Follow Playhead`), `Settings` (`Audio Settings`, `MIDI Settings`), and `Help` (`Keyboard Shortcuts`).
- **Timeline Marker Selection & Delete Key**:
  - Clicking a timeline marker selects it (highlighted flag border) so pressing **Delete** / **Backspace** removes it directly with Undo/Redo support; right-clicking opens **Marker Properties...** and **Delete Marker**.
- **Wave Editor Measure-Ruler Zoom**:
  - Added click-and-drag vertical zoom in the Wave Editor's measure bar matching the Piano Roll.
- **Master Meter Peak-Hold & Empty-Timeline Prompt**:
  - Added ~0.8s peak-hold markers with smooth decay on the Master stereo peak meter alongside the clickable `CLIP` reset badge.
  - Added a centered empty-state onboarding hint when a timeline has no clips yet.

### Changed
- **Rotary Pan Knobs & Editable Pan Readouts**:
  - Replaced horizontal pan sliders in Track Headers and Mixer channel strips with dark circular rotary pan knobs (270° outer arc, bipolar accent fill from 12 o'clock center) paired with editable pan text fields (`C`, `L50`, `R100`, etc.).
- **Toolbar Save Button & Per-Dock Open/Close Controls**:
  - Renamed the toolbar `Save As` button to **`Save`** (prompts for a location on first save; asks to confirm overwrite on subsequent saves).
  - Removed the global toolbar `Dock` toggle in favor of per-dock close buttons and slim clickable edge reopen strips.
- **Plain-English Low Latency Mode**:
  - Reframed the FX Rack `PDC` button into **`Low Latency`** (lit amber when active for responsive live recording) with a plain-English tooltip explaining automatic delay compensation and total plugin latency in ms.
- **Responsive Side-Docked Explorer**:
  - Added a stacked vertical layout in `SampleBrowserPanel` when docked in narrow Left/Right sidebars (`< 460px`).
- **Cleaner Segmented Workspace Toolbar**:
  - Removed the redundant top header bar and moved `New`, `Open`, `Save`, `Export`, and `Audio Settings` into the Menu Bar.
  - Replaced nested button boxes with calm, flat segmented troughs (`History`, icon-only `Edit Tools`, `Actions`, `Edit Modes`, and right-aligned `Grid`, `View`, and `Wave` scale) where accent color is reserved cleanly for active states.
  - Moved **`+ Track`** and **`+ MIDI`** next to the song title in the track header corner and removed duplicate `+ Add Track` buttons.
- **MIDI Track Defaults & Context Menus**:
  - Newly added MIDI tracks default to unarmed (`armed = false`) and present MIDI-tailored right-click menus and Track Properties.

### Fixed
- **macOS "Open With" & CLI Project Loading**: Implemented `anotherInstanceStarted(...)`, CLI project path parsing in `initialise(...)`, and `CFBundleDocumentTypes` (`DOCUMENT_EXTENSIONS`) so opening `.trami` / `.acd` files from Finder loads the project instead of an empty song.
- **Existing Clips Resizing on Grid Change**: Decoupled `PatternGrid::clipSpan()` from `rasterSteps_` so changing the timeline Grid resolution never resizes existing One-Shot or missing-sample clips.
- **Desktop-Wide Tooltips**: Switched `TooltipWindow` to desktop-level parenting so tooltips appear reliably on detached floating panels, dialogs, and near window edges.
- **MIDI Recording, Playback & Piano Roll Polish**: Fixed MIDI recording finalization and unwanted measure expansion on playback, prevented idle stopped audio blocks from cutting off live held MIDI notes (`All Notes Off` now only triggers on Stop/Seek/Rewind/Loop-Wrap), auto-centered Piano Roll pitch scroll on clip notes, auto-grew MIDI clip bounds when notes extend past the end, and anchored the Piano Roll context menu at the cursor.
- **UI Encoding & Track Reorder Mix Sync**: Replaced remaining raw non-ASCII `·` literals with clean `|` separators across UI panels and synced audio engine track mixes after drag-to-reorder.
- **Peak Meter Decay to Zero**: Fixed a floating-point decay deadzone across Track Headers, Master Bus, and Mixer channel/master peak meters that left volume indicators stuck at ~−40 dB instead of returning cleanly to `0` on silence or stop.

## [0.5.0] - 2026-11-26

### Added
- **Plugin Delay Compensation (PDC) Per Channel & Per Project**:
  - Automatic sample-accurate delay compensation across channels with differing VST3/AU plugin latencies using 65,536-sample per-channel circular delay lines in `Sequencer`.
  - Queries live `AudioPluginInstance::getLatencySamples()` on Clips, Tracks, and the Master Bus and syncs reported latencies into the song model and `.trami` project file (`pdcEnabled`, `projectLatencySamples`, per-track `latencySamples`, and per-slot `latencySamples`).
  - Offline WAV mixdown export (`WavExporter`) automatically prerolls and strips total project PDC latency so exported audio starts on sample 0.
  - Added `PDC` toggle and per-slot, per-channel, and project latency readouts in the FX Rack, Mixer, and Track Properties panels.
- **Per-Track Recording Input & Mono/Stereo Selection with Live Input Metering**:
  - Added per-track hardware input channel (`inputChannel`) and Mono/Stereo mode (`inputStereo`) selection in Track Headers (`In 1 M` / `In 1-2 S` button and context menu), Mixer channel strips, and Track Properties → General, persisted in `.trami` project files.
  - Real-time per-channel input peak measurement in `AudioRecorder` (even while stopped/idle) reflects live incoming levels on armed tracks in the track Volume Slider capsule LEDs, the track header bottom peak meter (unified Mono bar vs. dual Stereo bars), and the Mixer channel strip vertical meter.
- **Transport Bar Performance Indicator**:
  - Studio One–style `Performance` LCD box in the transport bar displaying dual stacked horizontal load meters (real-time Audio CPU/DSP callback load and Voice/Peak load) with a detailed live tooltip (Audio CPU %, Voice/Peak Load %, Active Voices, and PDC Latency).
- **Alternating Second-Measure Background Shading**:
  - Shaded every second measure (Measures 2, 4, 6, …) with a lighter background column overlay and brighter bar boundary lines across the Track View grid, Bar Ruler, Master Bus automation lane, and Arranger grid.
- **Toolbar Button Vector Icons**:
  - Added custom vector icons to all Track View toolbar tool and mode buttons (`Select`, `Paint`, `Erase`, `Split`, `Join`, `Marker`, `X-Fade`, `Env Lock`, and `Ripple`) matching the top application toolbar styling.
- **Docked Wave Editor Tab (`Wave`)**:
  - Added a dedicated `Wave` tab in the bottom dock (`Explorer` | `Properties` | `Wave` | `Mixer` | `FX`) supporting both **Track Sample** (destructive, Undo/Redoable across all clips using the sample) and **Selected Clip** (non-destructive) editing scopes, plus clip double-click to open directly in the Wave Editor.
  - Waveform region editing: drag to mark a region, drag left/right borders to resize the marked region, drag up/down inside a marked region for live visual + dB volume adjustment (with `Shift` for fine control), plus **Trim**, **Delete** (`Delete`/`Backspace`), **Silence**, **Normalize**, **Fade In/Out**, **Gain + Apply**, **Clip Trim**, **Reverse**, and **Make Unique**.
  - **Create track from selection**: extract any marked waveform slice (e.g., a single drum hit from a full beat) into a new `OneShot` sample and track with full Undo/Redo support.
  - **Independent Wave Playhead & Transport**: click the waveform or top beat ruler to place/scrub the wave playhead, use dedicated vector symbol **Play/Stop** (`▶`/`■`) and **Loop** buttons (or press `Space` while the Wave Editor is focused) to audition from the placed playhead or loop the marked selection.
  - Moved **Stretch Marker** tools into a clearly grouped **`Stretch:`** bar (`Auto-Detect`, `Beat Grid`, `Clear`) inside the Wave Editor with zoom/pan controls.
- **Live Recording Enhancements**:
  - Independent, time-signature-aware **Pre-Count** (`PRE 1 / N` readout in the Transport Bar) that counts a full measure with audible count-in clicks independent of the metronome toggle and holds the playhead until count-in completes.
  - Live growing **`REC`** clip with real-time waveform preview on the timeline while recording, plus automatic measure appending when recording approaches the end of the timeline.
  - Hardware-aware input source menus showing only real channels of the active audio input device (no synthetic stereo pairs on mono mics), active device header, mono clamping on 1-channel inputs, and an `Audio Settings...` shortcut.
- **Clip Waveform Display Size Slider**:
  - Added a `Wave:` scale slider (`0.5x–4.0x`) in the Track View toolbar to boost or reduce waveform display amplitude across all timeline clips.
- **Project Name in Application Title Bar**:
  - Displayed the currently open project name in the native OS window title bar (`TramiLoop v0.5.0 - <Project Name>`), updating automatically on New, Open, Save, Undo/Redo, and song rename.

### Changed
- **Unified Track Properties View**: Combined the General and Summary tabs in Track Properties into a single two-column layout.
- **Empty New Tracks**: Newly added tracks now start `[empty]` instead of being assigned a random sample.
- **Single Open FX Plugin UI**: Opening or inserting a VST3/AU effect plugin automatically opens its editor and closes any previously open effect UI so only one plugin window is open at a time; filtered plugin scanning to audio effects only (excluding synths/instruments/MIDI generators).
- **Playhead & Loop Playback Behavior**:
  - Starting playback outside a loop region now plays from the playhead's current position (entering and looping once it reaches the loop region, or playing to song end if past it).
  - Adjusting the loop region while playing updates the audio engine in real time.
  - Dragging the playhead or loop region past the left/right viewport edge smoothly auto-scrolls the main timeline.
  - Clicking **Stop** (or pressing `0` / Numpad `0`) when playback is already stopped resets the playhead to the start of the active loop region if looping is enabled, or to the beginning of the track if looping is off.
- **Timeline Marker Interactions**: Single-clicking a marker now jumps the playhead to the marker position without opening the dialog; dragging moves the marker, and double-clicking opens the marker properties/rename window.
- **UI Readability & Ergonomics**:
  - Enlarged font sizes in the Explorer right-hand file browser and the FX Rack / VST plugin list.
  - Widened the track color bar click target in Track Headers and added `Track Color...` to the track right-click menu.
  - Removed unnecessary 32nd-note step position HUD tooltips when dragging or resizing clips.
  - Clearing a clip selection or clicking another clip automatically clears the Wave Editor's marked region.

### Fixed
- **Wave Editor Loop Playback**: Fixed Wave Editor looping so enabling **Loop** always loops the marked selection (even if the playhead was parked outside it), live-updates loop bounds when resizing or re-selecting a region during playback, and highlights the Loop symbol button clearly when active.
- **Multi-Clip Copy, Cut, Duplicate & Paste**:
  - Fixed `Cmd+C`, `Cmd+X`, `Cmd+D`, and right-click Copy collapsing multi-clip selections down to a single clip.
  - Preserved exact relative timing, clip count, and track alignment when pasting multiple clips (growing pattern length automatically instead of wrapping clips via `fmod`).
- **ACID `strc` Stretch Marker Parsing**: Fixed ACID project `strc` chunk parsing to compute dynamic slice record strides and detect monotonic frame offsets across 24-byte slice records instead of clustering markers in the first ~25% of the waveform.
- **Project Reload & Mixer Selection**:
  - Fixed opening `.trami` / ACID projects occasionally displaying an empty timeline due to `resetPlayhead()` clearing `currentPattern_`.
  - Polished Mixer multi-channel selection (`Shift+click` anchor preservation, ignoring child right-clicks, linked typed dB volume, and clearing stale selections on pattern change).
- **UI Encoding**: Fixed remaining UTF-8 em-dash mojibake in the Transport Bar, FX Rack, and Sample Browser.
- **Reversed Clip Waveform & Multi-Point Curve Reversal**:
  - Fixed reversed clip waveform rendering in `PatternGrid` for both Loop and One-Shot/Disk clips (`offsetSteps` and wrap-around sample indexing).
  - Reversing a clip with **Envelope Lock** (`Env Lock`) enabled now automatically mirrors the clip's multi-point volume and pan envelopes, swaps `fadeInSteps` and `fadeOutSteps` (inverting `Fast` $\leftrightarrow$ `Slow` curve shapes), and reverses track automation points within the clip's span.
  - Fixed `Song::splitClip` audio offsets when slicing a reversed clip.

## [0.4.0] - 2026-11-22

### Added
- **macOS `.dmg` & Windows Inno Setup Installers**: Added automated GitHub Release installer packaging (`TramiLoop-v<version>-macOS.dmg` with `/Applications` drag-and-drop symlink and `TramiLoop-v<version>-Windows-Setup.exe` per-user installer with Start Menu shortcut and `.trami` file association) alongside portable `.zip` archives.
- **Custom Application Icon**: Added custom tilted neon loop application icon across macOS `.icns`, Windows `.ico`, runtime window/dock icon, and top-left toolbar badge.
- **Code Signing Support**: Added optional macOS Developer ID + Apple Notarization and Windows Authenticode / SignPath Foundation code signing support in CI.
- **README Screenshot & Installation Guide**: Added a 2x Retina workspace screenshot (`assets/screenshot.png`) and first-launch Gatekeeper/SmartScreen instructions to `README.md`.

### Changed
- **TramiLoop Branding**: Renamed the application display name, bundle (`TramiLoop.app` / `TramiLoop.exe`), window title, toolbar label, and installer packages to **TramiLoop** (while keeping the GitHub repository URL as `trami-loop`).

### Fixed
- **Master Volume Envelope Zoom Scaling**: Synced `MasterBusLane::stepPx_` with `PatternGrid::getStepWidth()` on initial construction and every zoom change so the Master volume automation curve scales in lockstep with timeline zoom.
- **Viewport Stability on Undo/Redo**: Replaced `scrollToKeepPlayheadVisible()` during Undo/Redo when playback is stopped with direct horizontal and vertical scroll offset preservation so undoing/redoing envelope points never shifts the track view.

## [0.3.0] - 2026-11-22

### Added
- **Multi-Purpose Bottom Dock (`Explorer` | `Properties` | `Mixer` | `FX`)**: Consolidated all detached windows into a single resizable tabbed dock at the bottom of the workspace with a live context readout and collapse toggle.
- **ACID-Style Dual-Pane Explorer**: Left folder-only directory tree with draggable splitter and right multi-column audio file & subfolder browser (double-click or press Enter to open subfolders, drag audio files directly onto tracks, compact audition/waveform bar at the bottom).
- **Docked Track Mixer**: Side-by-side horizontally scrollable track channel strips with track color bars, `FX` buttons (left-click to inspect, right-click/`Alt+click` to bypass), `M` and `S` buttons, pan sliders, vertical volume faders, live 30 Hz stereo peak meters, editable dB readouts, bidirectional selection sync with track headers, and a pinned **Master** channel strip.
- **Signal-Flow FX Rack View**: Replaced the detached FX dialog and plugin dropdown with a docked **searchable VST3/AU Plugin Browser** (live filter + `+` / double-click insert) paired with a horizontal hardware-style **FX Rack** (`IN → [Module] → OUT`) supporting **`Track FX`**, **`Clip FX`**, and **`Master FX`** scopes with one-click cross-switching and timeline jump actions.
- **Floating Non-Modal Plugin Editors**: External VST3/AU plugin UI windows now stay floating above the main window (`alwaysOnTop`) while remaining completely modeless.
- **Selectable Time Signatures**: Click the Time Signature button in the transport bar to select `2/4`, `3/4`, `4/4`, `5/4`, `6/4`, `7/4`, `3/8`, `6/8`, `7/8`, `9/8`, `12/8`, `2/2`, or **Custom...** (1–16 beats per bar, beat unit 2/4/8/16); updates ruler/grid/Master bar lines, metronome bar-1 accents, transport bar/beat readouts, empty-project bar length, and `.trami` project persistence.
- **Stretch View Zoom & Pan**: Added `-` / `1.0x` / `+` / `1:1` zoom controls (`1.0x`–`16.0x`), mouse-wheel and pinch-to-zoom anchored at the cursor, horizontal panning, and a draggable overview scrollbar in the docked Properties → Stretch view.
- **Expanded Undo/Redo Coverage**: Point-by-point Undo/Redo for Master Volume automation, track/clip multi-point envelopes, track envelope toggles, and Stretch transient marker edits.

### Changed
- **Toolbar Cleanup**: Removed the redundant Groove preset dropdown in favor of the Transport Bar's Swing control.
- **Inactive Loop Indicator**: Greyed out the ruler loop bar and vertical loop region shading when loop playback is turned off.

### Fixed
- **Mid-Clip Loop Wrap-Around**: Chased active mid-clip voices at the exact loop boundary offset on loop wrap so tracks that start before the loop region continue playing on the 2nd and subsequent loop passes.
- **Master Clip Indicator**: Synced `CLIP` LED state cleanly between `Sequencer`, `MasterBusLane`, and the Mixer's Master strip, wired click-to-reset to clear the latched state in both views, and changed clip detection to `> 1.0001f` to avoid false-positive clipping on normalized `0.0 dBFS` loops.
- **Explorer Subfolder Crash**: Fixed a use-after-free crash when opening a subfolder from the Explorer's right-hand multi-column list.
- **Stretch Marker Clear**: Removed automatic transient re-detection inside `loadFromModel()` so clicking **Clear Markers** leaves zero markers instead of repopulating 24 detected transients.

## [0.2.0] - 2026-11-20

### Added
- **32-Color Track Picker**: Click any track's left color bar to choose from 32 curated colors (or reset to Auto); colors apply to the track header, all clips on that track, paint previews, and the FX Rack, and persist in `.trami` projects.
- **Multi-Track Selection & Linked Controls**: Select multiple tracks (`Cmd/Ctrl+click` to toggle, `Shift+click` for range) to Mute, Solo, Record-Arm, change track color, and adjust Volume or Pan **relatively** across all selected tracks.
- **Zoomable Scrollbars**: Custom horizontal and vertical scrollbars with draggable left/right and top/bottom end-caps for 1:1 smooth zooming.
- **FX Rack Workflow Improvements**:
  - Single modeless floating FX Rack window (updates in place when switching between Clip, Track, and Master FX) with matching color coding and target banner.
  - **`Bypass All`** button inside the FX Rack plus quick right-click / `Alt+click` bypass on Track, Clip, and Master `fx` badges and context menus.
  - **`Jump to Clip`**, **`Jump to Track`**, and **`Track N FX`** navigation buttons in the FX Rack header.
  - Clear Clip/Track identification (`Clip FX: <name> (Track N, Bar X.Y)`).
- **Track Rename Propagation**: Renaming a track immediately updates clip names across that track.

### Fixed
- **Windows Stack Overflow**: Moved `Sequencer` audio-thread scratch buffers to flat heap-allocated vectors (`sizeof(ScratchBuffers)` ~96 bytes) so Windows' 1 MB default stack no longer overflows.
- **Windows & macOS VST3/AU Stability**:
  - Added Windows SEH crash protection (`__try`/`__except`), OS error dialog suppression, dead-man's-pedal blacklisting, and non-blocking incremental plugin scanning.
  - Fixed audio-thread `PluginHost` map/chain data race during `syncFromPattern` and added 16-channel stereo/sidechain-safe `processBlock` bus handling.
- **Loop-Off Playback**: Clips starting inside a blue loop region now play their full length when loop playback is turned off.
- **Ruler Horizontal Zoom**: Restored vertical drag below the blue loop bar in the timeline ruler to zoom horizontally.
- **UI Encoding**: Replaced raw UTF-8 em-dash literals that caused mojibake (`â`) in window titles and tooltips.

## [0.1.0] - 2026-11-19

### Added
- **External VST3 / AudioUnit Plugin Hosting**: Host third-party VST3 (macOS & Windows) and AudioUnit (macOS) effect plugins on Clips, Tracks, and the Master Bus with directory scanning, bypass, reordering, native plugin editor windows, and Base64 state persistence (zero built-in effects).
- **Master Bus Track & Automation**: Docked Master Bus lane at the bottom of the timeline with Master Mute All (`M`), Master Solo All (`S`), Master Volume slider + editable dB readout, Master `fx` rack, `Env` toggle, live stereo peak meter with latched `CLIP` indicator (click to reset), and drawable Master Volume Automation curve.
- **Per-Track Live Peak Meters & FX**: 30 Hz smooth-decay stereo peak meters and per-track `fx` rack buttons in every track header.
- **Per-Clip FX & Bottom Bar**: Clip bottom bar with clip name, clickable `fx` badge, and clickable pitch/transpose selector.
- **Groove Quantize / Groove Pool Selector**: Built-in 16th-note swing, 8th-note shuffle, MPC, and triplet feel presets in the song toolbar.
- **Workflow Toolbar Toggles**: Auto-Crossfade (`X-Fade`), Envelope Lock (`Env Lock`), and Ripple Edit (`Ripple`).
- **Multitrack Song Timeline**: Select (`V`), Paint (`P`), Erase (`E`), Split (`S`), Join (`J`), Reverse (`R`), timeline Markers (`M`), multi-point clip/track envelopes, paint-to-set loop region in the ruler, resizable splitters, and window-relative zoom.
- **Audio Engine & I/O**: Tempo-synced Rubber Band time-stretching (`LOOP`, `1-SHOT`, `DISK` modes), live hot-swap editing during playback (reversing, transposing, gain/envelope changes heard immediately), sample browser with audition preview, in-place recording with count-in & latency compensation, self-contained `.trami` project bundles, undo/redo, and offline WAV mixdown export.
- **Packaging & Versioning**: Single-source `VERSION` file embedded in app UI, macOS `Info.plist`, Windows `.exe` metadata, and GitHub Release archives; 100% standalone Windows `.exe` (`/MT` static CRT) and macOS Universal Binary (`arm64;x86_64`) with macOS microphone and VST3/AU entitlements.
