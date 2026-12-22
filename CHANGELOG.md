# Changelog

All notable changes to **TramiLoop** follow [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and [SemVer](https://semver.org/spec/v2.0.0.html).

## [1.4.0] - 2026-12-22

### Added
- **Modular Built-in Stock FX, Synth & Drums**: Included 5 built-in effects (**Trami EQ**, **Trami Compressor**, **Trami Reverb**, **Trami Delay**, **Trami Limiter**), a 16-voice **Trami Synth** (`Sine`, `Saw`, `Square`, `Triangle`, `SuperSaw`, resonant filter, ADSR), and a GM-mapped **Trami Drums** synthesizer (Kick, Snare, Clap, Hi-Hats with choke, Toms, Rim, Cymbals, Cowbell) — all sharing a clean TramiLoop UI with live meters and full state persistence.
- **Standard MIDI File (`.mid`) Import & Export**: Import multi-track `.mid` files via **File → Import MIDI File** or drag-and-drop onto the timeline (preserving tempo, time signature, channels, drums, notes, and CCs), and export MIDI tracks via **File → Export MIDI File**.
- **Portable Project Sharing (`.trami-zip`)**: Bundle the project and all used audio samples into a single self-contained `.trami-zip` archive (**File → Export Portable Project**) and open `.trami-zip` archives directly with zero missing files.
- **Master LUFS Loudness Meter**: Live momentary LUFS readout (`--.- LUFS`, color-coded for streaming/podcast targets) directly on the Mixer Master strip.
- **Export Metadata Tags & Persistence**: Optional *Title*, *Artist*, and *Album* fields in **Export Audio** (written to MP3 ID3v2 and WAV/FLAC/OGG/AIFF tags), persisted export settings, `Enter` to export, and **Open Folder** on completion.
- **Help Community Links & Copy System Info**: Added **User Guide & Website** and **Report a Bug / Request a Feature** under **Help**, plus **Copy System Info** in **About TramiLoop**.
- **Dockable & Detachable Transport Bar**: Dock at Bottom, Below Top Toolbar, or Detach to an always-on-top floating window (persisted across sessions), plus clickable `CPU`/`MIDI` settings shortcuts and `Shift+Click` Tap Tempo on BPM.
- **One-Click Segmented Grid Bar**: Instant `Off | 1B | 1/2 | 1/4 | 1/8 | 1/16 | 1/32` grid selector in the toolbar.
- **Explorer Filter, Pinned Favorites & Navigation**: Live filter box, **Pin** favorite folders (persisted), type-ahead jump, `Backspace` parent folder, and vertical wheel scrolling across columns.
- **New-Track Drop Guide**: Vertical guide, target drop box, and `+ New Track @ Bar X.Y` label when dragging below the last track.
- **In-App Changelog**: Embedded scrollable changelog in **Help → About TramiLoop**.
- **Piano Roll, Wave Editor, FX Rack & Mixer Shortcuts**: Arrow-key transpose/nudge, `Alt+Drag` duplicate & `Esc` deselect in Piano Roll; `Cmd+A`/`Esc`/`L`/`+`/`-`/`0` in Wave Editor; `Enter`/`Esc` in FX Rack search; Mixer **Rename Track** & overflow FX slot popup.

### Changed
- **Larger Transport Bar**: Taller `60 px` bar with larger transport buttons, icons, and position readout.
- **Zoom-Adaptive Grid & Clearer Measures**: Stronger measure shading/lines that automatically coarsen when zoomed out instead of blurring.
- **Simplified Track Types**: Removed redundant **Disk-Based** UI mode (`Loop` and `One-Shot` only; legacy disk tracks load as `One-Shot`).
- **Auto-Detect Dragged Loops**: Dragged loop files automatically set track type to `Loop` with estimated bars and BPM.
- **Frictionless Save & New Project**: `Cmd+S` saves directly without an overwrite modal; **New Project** opens a blank project immediately with standard Save/Discard confirmation.
- **Editable Mixer Bus Readouts & Stable Zoom**: Click-to-type Bus Volume/Pan, `Ripple ON *` toolbar highlight, preserved zoom when toggling side docks, and folder-delete confirmation.

### Fixed
- **Playhead-Synced Explorer Preview & Stop on Drop**: Sync previews match current playhead phase and stop immediately when dropping or importing a sample.
- **Clickable Zoomed-Out Clips**: Minimum `10 px` hit/visual width with crisp borders so tiny clips stay visible and selectable.
- **Timeline Right-Click, Loop Slide & Multi-Drop**: Restored ruler and empty-lane right-click menus, enabled sliding existing loop regions, imported all files on multi-file drop, and fixed `Cut N Clips` and `S` split position.
- **Virtual Keyboard, Bottom Dock `B` & Tab Detach**: Forwarded transport/global shortcuts from Virtual MIDI Keyboard and preserved state on `Cmd+K`; wired `B` shortcut; prevented active-tab double-click from collapsing Bottom Dock; fixed narrow tab overlap.
- **Undo, FX Rack, Track Properties & Wave Editor**: Fixed undo ordering on track rename/recolor, folder-aware jump scrolling, FX Rack double-click triple-toggle, non-preset beat-count preservation + undo in Track Properties, Transport loop preset start preservation, and guarded Explorer Wave Edit against editing hidden track stretch markers.

## [1.3.0] - 2026-12-16

### Added
- **Multi-Format Audio Export Dialog**: Export WAV, MP3 (built-in LAME), FLAC, AIFF, or OGG with sample rate, Loop Region, Stems, and Folder-merged modes.
- **Per-Device MIDI Roles & Profiles**: Separate `Notes` / `Control` toggles per MIDI device and saved controller profiles per keyboard.
- **Non-Blocking Explorer Preview & Wave Edit**: Async decoding, persisted Preview Volume slider, click-to-seek waveform, and **Wave Edit** slicing with drag-to-timeline.
- **Clip-Edge Alignment Guides & Quick Bus Routing**: Light magnetic snap guides across tracks and right-click **Add Bus for Selected Tracks** / **Route Output**.
- **Async Cancelable ACID Import**: Background `.acd` / `.acd-zip` loading that skips unreadable CD sectors without freezing.

### Changed
- **Consistent Typography & Menus**: Unified readable font scaling across header/pickers, consolidated **View** options, and themed Windows menu bar.

### Fixed
- **Clip FX Tails & Audio Clip Join**: Wet FX tails ring out past clip boundaries; joining audio clips consolidates all selected clips into one waveform.
- **Cloud Drives & Editing Polish**: Async Explorer scanning for Google Drive/iCloud with right-pane subfolders, overlapping volume-handle priority, loop-off stop position, and smooth Erase tool playback.

## [1.2.0] - 2026-12-14

### Added
- **FLAC, MP3, OGG, AIFF & Audio CD (`.cda`) Support**: Built-in decoding and direct Audio CD sample import.
- **Explorer Folder Tree & Project Root**: Lazy-loaded hierarchical folder tree with quick jump to the active project folder.
- **Grid Off & Wave Editor Beats**: `Grid: Off` mode for free placement, Beats selector in Wave Editor, and already-running instance notice.

### Changed
- **On-Demand Plugin Scanning**: Instant startup with cached, headless, crash-safe background plugin scanning.

### Fixed
- **Multi-Channel MIDI & Wave Editor**: Fixed 6 stuck-note causes on shared instruments, held notes across loop wrap, overlapping clip dragging, direct `0.0 dB` selection volume handle, and smooth Wave Editor selection dragging.

## [1.1.0] - 2026-12-11

### Added
- **Crash-Safe Plugin Scanning**: Isolated worker process with 15 s hang timeout and automatic crash blacklisting.
- **Live MIDI Recording**: Loop MIDI overdub, punch-in/punch-out recording, pre-roll first-note capture, and Piano Roll **Panic** button.
- **Playhead Cap Drag & Linked Shared Tracks**: Direct playhead cap dragging and live-linked Volume/Pan for shared MIDI instrument tracks.

### Changed
- **Performance & Shortcuts**: Parallel multi-core MIDI rendering, split-button instrument slot, Piano Roll paste at playhead, `Shift+R` clip reverse, and single-instance enforcement.

### Fixed
- **Live Instrument Stability**: Preserved hosted plugins across track delete/reorder, smooth MIDI release on stop, live WAV edits during playback, and main window layout persistence.

## [1.0.0] - 2026-12-10

### Added
- **MIDI Remote, Learn & MMC**: Universal MMC transport and wait-free MIDI Learn for transport, mixer, and track controls.
- **Inline Mixer Inserts & Searchable Plugin Picker**: Console-style FX/Instrument slots in Mixer and searchable VST3/AU popover.
- **Named Projects & Multi-Track Actions**: `<Name>.trami` project files, **Rename Project**, recent projects menu, multi-track move/delete, base font size (`10–16 pt`), and Audio DSP/Latency readout.

### Changed
- **Real-Time Audio Engine**: Lock-free multi-core MIDI synth pool, atomic PDC caches, sample-accurate live MIDI, consistent `Space` playback, and mute/solo excluded from undo.

## [0.8.0] - 2026-12-08

### Added
- **Group Buses, Shared Instruments & Light Theme**: Up to 16 submix buses with Bus FX, shared multi-channel VST3/AU instruments, Light Theme, FX thumbnails, and GitHub update checks.
- **Unified Zoom & Folder Colors**: Bottom-right zoom corners in Piano Roll & Wave Editor, resizable key strip, and folder track recoloring.

### Changed
- **3-Zone Transport Bar & MIDI Clip Cleanup**: Redesigned 3-zone Transport Bar, streamlined top toolbar, and dedicated MIDI clip controls.

## [0.7.0] - 2026-12-05

### Added
- **Collapsible Track Folders & Tab Drag-and-Drop**: Color-coded folders, drag-and-drop docking across Bottom/Left/Right/Floating windows, track-wide Piano Roll, MIDI overdub, and QWERTY/QWERTZ/AZERTY Virtual Keyboard.

## [0.6.0] - 2026-12-01

### Added
- **MIDI Tracks, Piano Roll & Multi-Zone Docking**: VST3/AU instruments, Piano/Drum editor, Virtual MIDI Keyboard (`Cmd+K`), hybrid sample storage with missing-sample relink, saved workspace layouts, and native menu bar.

## [0.5.0] - 2026-11-26

### Added
- **PDC, Wave Editor & Live Recording**: Automatic Plugin Delay Compensation, docked Wave Editor with stretch markers, per-track hardware input metering, and live recording waveforms.

## [0.4.0] - 2026-11-22

### Added
- **Installers & TramiLoop Branding**: Automated macOS `.dmg` and Windows installers with code signing.

## [0.3.0] - 2026-11-22

### Added
- **Unified Bottom Dock**: Explorer, Track Properties, Track Mixer with pinned Master strip, horizontal VST3/AU FX Rack, and custom time signatures.

## [0.2.0] - 2026-11-20

### Added
- **Track Colors, Multi-Select & Zoom Scrollbars**: 32-color picker, linked multi-track controls, and end-cap zoom scrollbars.

## [0.1.0] - 2026-11-19

### Added
- **Initial Release**: Multitrack Rubber Band loop DAW with VST3/AU hosting, envelopes, sample browser, recording, `.trami` projects, and WAV export.
