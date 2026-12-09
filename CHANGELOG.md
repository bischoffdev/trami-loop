# Changelog

All notable changes to **TramiLoop** (`trami-loop`) are documented here.
Format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [0.9.0] - 2026-12-09

### Added
- **Startup Splash Screen & Incremental Plugin Scan**: Frameless studio splash screen showing the TramiLoop logo, version badge, animated waveform/progress bar, automatic scan for newly installed VST3/AU plugins (skipping already-cached ones), and smooth fade-out.
- **Searchable MIDI Instrument & FX Picker**: Replaced the flat instrument menu with a floating searchable popover (`All` / `VST3` / `AU` filters, vendor labels, cached plugin thumbnails, shared-track shortcuts, and keyboard navigation).
- **Console-Style Inline Mixer Inserts**: Track, Bus, and Master Mixer strips now display inline FX slots (plus the MIDI Instrument slot on MIDI tracks) with click-to-open UI, power-dot/`Alt+click` bypass, right-click reorder/remove, and `+ FX` searchable insert without leaving the Mixer.
- **Piano Roll Ruler Seek & Solo (`S`)**: Single-clicking the Piano Roll ruler seeks the main playhead (dragging still zooms), and a toolbar `S` button solos the active MIDI track.
- **Named Project Files & Rename Project**: Projects now save as `<ProjectName>/<ProjectName>.trami` (backwards-compatible with legacy `project.trami`), with **File → Rename Project...** to rename the folder, `.trami` file, song title, and Recent Projects entry together.

### Changed
- **Consistent `Space` Playback**: `Space` now plays the main timeline everywhere including the Wave Editor (`Shift+Space` or the local `▶` button auditions the sample/slice in isolation).

## [0.8.0] - 2026-12-08

### Added
- **GitHub Update Notifications**: Background startup check, **Help → Check for Updates...**, and top update banner with **Download** and **Skip Version**.
- **Shared MIDI Instruments & Channels**: Share one VST3/AU instrument across tracks on MIDI channels 1–16 with a one-click `Ch` selector and widened instrument pill.
- **Group / Submix Buses**: Up to 16 buses with mixer strips, **Bus FX**, PDC, WAV export, and `.trami` persistence.
- **FX Rack Plugin Thumbnails**: Automatic cached editor previews on VST3/AU FX cards.
- **Light Theme**: **Settings → Light Theme** with high-contrast Piano Roll note labels.
- **Unified Zoom Controls**: Added bottom-right horizontal/vertical zoom sliders and reset corner to both the **Piano Roll** and **Wave Editor**.
- **Piano Roll Key Strip & Auto-Scroll**: Wider, resizable key strip with note names and edge auto-scrolling when dragging notes.
- **Folder Track Recoloring**: Right-click any folder to apply its color or pick a color for all tracks inside.
- **Interactive Onboarding Links**: Hover/click **Explorer** or **+ Track** in the empty-timeline hint to highlight or open them.

### Changed
- **3-Zone Transport Bar**: Left (`BPM | 4/4 | Key | Swing`), Center (5-button transport + unified position/loop LCD), and Right (`Metronome / Pre-count` + status).
- **Top Toolbar**: Restored **Open**, **Save**, and **Save As** with captions on all toolbar buttons; removed **Join** button (`J` shortcut and right-click remain).
- **MIDI Clip Cleanup**: Removed audio-only controls (transpose, clip FX, volume/pan envelopes, fades) from MIDI clips so single-clicking selects cleanly; enabled **Reverse (`R`)** and **Paint (`P`)** for MIDI clips.
- **Piano Roll Left-Strip Scroll**: Scrolling on the key/drum strip scrolls vertically (`Alt + Scroll` zooms).

### Fixed
- **MIDI Clip Editing**: Fixed MIDI clip split, join, reverse, copy/paste/duplicate, left-edge trim alignment in Piano Roll, and blocked cross-type MIDI/Audio move & paste.
- **Loop Region Indicator**: Preserved the visual loop bar across refreshes/edits so it stays synced with playback.
- **Folder Header & Color Picker**: Matched folder color bar width to tracks and fixed the folder color picker clipping behind the header.
- **Duplicate Track**: Captures live VST3/AU instrument and FX states before cloning.
- **Piano Roll Toolbar**: Fixed truncated dropdown captions.

## [0.7.0] - 2026-12-05

### Added
- **Collapsible Track Folders**: Color-coded track folders with drag-and-drop, collapsed clip overview bars, folder mute/solo, undo/redo, and `.trami` persistence.
- **Panel Tab Drag-and-Drop & Tabbed Floating Windows**: Drag any dock tab between Bottom, Left, Right, or combined floating windows.
- **Track-Wide Piano Roll & Clip Highlighting**: Shows all clips on the selected MIDI track in song coordinates with selected clip/note highlighting.
- **MIDI Overdub Recording**: Recording over an existing MIDI clip merges new notes and CCs into it.
- **Virtual MIDI Keyboard Sync & Layouts**: Follows the selected MIDI track and supports QWERTY / QWERTZ / AZERTY keyboards.

### Changed
- **Top Ruler Gestures**: Click seeks playhead, drag left/right pans, drag up/down zooms horizontally.
- **Thumb-Only Volume Sliders**: Clicking the slider rail no longer jumps volume.
- **User Layouts Only**: Removed built-in presets from **View → Layouts**.

### Fixed
- **Empty-Timeline Hint**: Wrapped text dynamically so it no longer truncates at startup.

## [0.6.0] - Unreleased

### Added
- **Hybrid Sample Storage & Missing Sample Relink**: External samples stay referenced in place; added **File → Collect All Samples and Save** and recursive **File → Find Missing Samples...**.
- **MIDI Tracks, VST3/AU Instruments & Piano Roll / Drum Editor**: External instrument hosting, live MIDI input/recording, docked Piano & GM Drum editor (scales, fold mode, quantize, velocity lane), **Virtual MIDI Keyboard** (`Cmd+K`), and Transport MIDI LED.
- **Multi-Zone Docking & Layouts**: Bottom/Left/Right dock zones, detachable floating panels, and saved workspace layouts with last-session restore.
- **Menu Bar & Project Safety**: Native menu bar (`File` | `Edit` | `View` | `Settings` | `Help`), unsaved changes confirmation (`*`), **Open Recent**, and **Keyboard Shortcuts...** (`Cmd+/`).
- **Timeline & Meter Polish**: Selectable/deletable markers, Wave Editor ruler zoom, and Master meter peak-hold.

### Changed
- **Rotary Pan Knobs**: Circular rotary pan knobs with editable text readouts across Track Headers and Mixer.
- **Cleaner Workspace UI**: Segmented toolbar, **Low Latency** FX Rack toggle, stacked narrow Explorer layout, and unarmed MIDI track defaults.

### Fixed
- **macOS Open With & CLI Loading**: Opening `.trami` / `.acd` files from Finder or CLI now loads the project.
- **Grid & MIDI Stability**: Changing Grid snap no longer resizes existing clips; fixed MIDI note cutoff on idle, clip auto-growth, desktop-wide tooltips, and peak meters decaying cleanly to zero.

## [0.5.0] - 2026-11-26

### Added
- **Plugin Delay Compensation (PDC)**: Automatic per-channel sample-accurate delay compensation across Clips, Tracks, and Master (including offline WAV export).
- **Per-Track Recording Input & Live Metering**: Hardware input channel and Mono/Stereo selection with live armed input metering.
- **Docked Wave Editor (`Wave`)**: Sample and clip editing scopes (trim, delete, silence, normalize, fades, gain, reverse, make unique, slice to new track), independent wave transport, and stretch marker tools.
- **Live Recording & UI**: Time-signature-aware pre-count (`PRE 1 / N`), live growing `REC` clip waveform, Transport Performance LCD, alternating measure shading, waveform display scale slider, and project name in window title.

### Changed
- **Playback & Editing UX**: Playhead starts from current position outside loops, live loop updates, edge auto-scroll, single open FX window, empty new tracks, and unified Track Properties.

### Fixed
- **Wave Editor Loop & Multi-Clip Copy/Paste**: Fixed selection looping and preserved relative timing across multi-clip copy/paste/duplicate.
- **ACID Import & Reversed Clips**: Fixed ACID `strc` stretch marker parsing, reversed waveform/envelope mirroring with Envelope Lock, project reload clearing, and Mixer multi-select.

## [0.4.0] - 2026-11-22

### Added
- **Installers & Branding**: Automated macOS `.dmg` and Windows Inno Setup installers, custom app icon, and optional macOS/Windows code signing in CI.

### Changed
- **TramiLoop Branding**: Renamed app, bundles, and packages to **TramiLoop**.

### Fixed
- **Master Automation Zoom & Undo Scroll**: Synced Master envelope zoom with timeline zoom and preserved viewport scroll on Undo/Redo.

## [0.3.0] - 2026-11-22

### Added
- **Unified Bottom Dock (`Explorer` | `Properties` | `Mixer` | `FX`)**: Dual-pane file Explorer, horizontally scrollable Track Mixer with pinned Master strip, and horizontal VST3/AU FX Rack with searchable plugin browser.
- **Time Signatures & Stretch Zoom**: Selectable/custom time signatures, Stretch view zoom/pan, floating non-modal plugin editors, and expanded Undo/Redo.

### Changed
- **Toolbar & Loop Visuals**: Removed duplicate Groove dropdown and dimmed loop shading when looping is off.

### Fixed
- **Loop Wrap & Stability**: Fixed mid-clip loop wrap-around, Master `CLIP` indicator sync, Explorer subfolder crash, and Clear Stretch Markers.

## [0.2.0] - 2026-11-20

### Added
- **32-Color Track Picker & Multi-Track Selection**: Color-coded tracks/clips and linked relative Volume/Pan/Mute/Solo/Arm across selected tracks.
- **Zoomable Scrollbars & FX Rack Navigation**: End-cap zoom scrollbars, `Bypass All`, and jump-to-clip/track navigation.

### Fixed
- **Windows & Plugin Stability**: Fixed Windows audio-thread stack overflow, added VST3/AU crash protection and thread-safe syncing, fixed loop-off playback, ruler zoom, and UTF-8 mojibake.

## [0.1.0] - 2026-11-19

### Added
- **Initial Release**: Multitrack Rubber Band time-stretching DAW with external VST3/AU plugin hosting (Clip/Track/Master), Master Bus automation, live stereo peak meters, clip/track envelopes, sample browser with auditioning, live recording, `.trami` project bundles, offline WAV export, and macOS Universal / standalone Windows builds.
