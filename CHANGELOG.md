# Changelog

All notable changes to **TramiLoop** follow [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and [SemVer](https://semver.org/spec/v2.0.0.html).

## [1.5.0] - 2026-12-26

### Added
- **6 New Built-in Effects**: Trami Saturator, Chorus, Filter, Utility, Gate, and Lo-Fi.
- **2 New Built-in Synths**: Trami Keys (FM E-Piano, Bell & Organ) and Trami Bass (Mono/808 with Glide).
- **Trami Sampler**: Chromatic sampler with waveform view, drag-and-drop audio loading, trim, loop, and filter.
- **Stock Plugin Presets**: Save, load, and delete reusable presets across all songs for every built-in effect and synth.

### Changed
- **Live MIDI Hot-Plugging**: Connected, removed, and renamed MIDI controllers now update automatically in real time.
- **Stable MIDI Device Profiles**: Saved MIDI roles and controller mappings stay linked even if you rename a port or use identical keyboards.

### Fixed
- **Clean Silent Audio Export**: Offline WAV/MP3 bounces are now completely silent during export, glitch-free, and properly matched to the export sample rate.
- **Song Name on Save**: Saving a new project automatically replaces "Unnamed Song" with your chosen project name.
- **Windows Floating Panels**: Detached panels can now be maximized and snapped via the Windows title bar just like on macOS.

## [1.4.0] - 2026-12-22

### Added
- **Built-in Stock FX & Instruments**: Trami EQ, Compressor, Reverb, Delay, Limiter, 16-voice Trami Synth, and GM Trami Drums.
- **MIDI File (`.mid`) Import & Export**: Drag-and-drop or import/export multi-track Standard MIDI Files.
- **Portable Projects (`.trami-zip`)**: Export and open self-contained project archives with all samples bundled.
- **Master LUFS Meter**: Live momentary loudness readout on the Mixer Master strip.
- **Export Tags & Convenience**: Title, Artist, and Album metadata tags, persisted export settings, and Open Folder on completion.
- **Dockable Transport & Grid Bar**: Dock or detach the Transport Bar, plus a one-click segmented grid selector (`Off` to `1/32`).
- **Explorer Favorites & Filter**: Live search filter, pinned favorite folders, and faster keyboard navigation.
- **About Changelog & Help Links**: Built-in changelog viewer, Copy System Info, and quick User Guide / Bug Report links.

### Changed
- **Refreshed Transport & Grid**: Larger `60 px` Transport Bar, zoom-adaptive measure lines, and auto-detected dragged loops.
- **Streamlined Workflow**: Simplified track types (`Loop` and `One-Shot`), frictionless `Cmd/Ctrl+S` saving, and editable Bus readouts.

### Fixed
- **Editing & Playback Polish**: Playhead-synced Explorer preview, clickable zoomed-out clips, multi-file drop, Virtual Keyboard shortcuts, and undo ordering.

## [1.3.0] - 2026-12-16

### Added
- **Multi-Format Audio Export**: Export WAV, MP3, FLAC, AIFF, or OGG with Loop Region, Stems, and Folder modes.
- **Per-Device MIDI Roles**: Separate `Notes` and `Control` toggles plus saved controller profiles per keyboard.
- **Explorer Preview & Wave Slicing**: Non-blocking waveform preview with seek, volume slider, and drag-to-timeline slicing.
- **Alignment Guides & Bus Routing**: Magnetic clip-edge guides and right-click quick bus creation/routing.
- **Async ACID Import**: Non-blocking `.acd` / `.acd-zip` import that safely skips unreadable disc sectors.

### Changed
- **Consistent UI & Menus**: Unified typography scaling and themed Windows menu bar.

### Fixed
- **FX Tails, Clip Join & Cloud Drives**: Wet clip FX tails ring out cleanly, clip join merges waveforms, and cloud folders scan asynchronously.

## [1.2.0] - 2026-12-14

### Added
- **More Audio Formats**: Native FLAC, MP3, OGG, AIFF, and Audio CD (`.cda`) import.
- **Explorer Folder Tree**: Hierarchical folder tree with quick jump to the active project folder.
- **Free Placement & Beats**: `Grid: Off` mode and Beats selector in the Wave Editor.

### Changed
- **Instant Startup**: Cached, on-demand background plugin scanning.

### Fixed
- **MIDI & Wave Editor**: Resolved stuck notes on shared instruments and improved Wave Editor selection dragging.

## [1.1.0] - 2026-12-11

### Added
- **Crash-Safe Plugin Scanning**: Isolated scan worker with hang timeout and automatic blacklisting.
- **Live MIDI Recording**: Loop overdub, punch-in/out recording, pre-roll capture, and Piano Roll Panic button.
- **Playhead Drag & Shared Tracks**: Direct playhead cap dragging and linked Volume/Pan for shared MIDI tracks.

### Changed
- **Performance**: Parallel multi-core MIDI rendering, Piano Roll paste at playhead, and single-instance launch.

### Fixed
- **Instrument Stability**: Preserved live plugins across track reorder/delete and live WAV edits during playback.

## [1.0.0] - 2026-12-10

### Added
- **MIDI Remote & Learn**: MMC transport and wait-free MIDI Learn for transport, mixer, and tracks.
- **Mixer Inserts & Plugin Picker**: Inline FX/instrument slots and searchable VST3/AU plugin picker.
- **Named Projects**: `<Name>.trami` files, Rename Project, recent projects menu, and UI font size (`10–16 pt`).

### Changed
- **Real-Time Audio Engine**: Lock-free multi-core MIDI synth pool, atomic PDC, and sample-accurate live MIDI.

## [0.8.0] - 2026-12-08

### Added
- **Group Buses & Light Theme**: Up to 16 submix buses, shared multi-channel instruments, Light Theme, FX thumbnails, and update checks.

### Changed
- **3-Zone Transport Bar**: Redesigned Transport Bar, streamlined toolbar, and unified Piano Roll / Wave Editor zoom corners.

## [0.7.0] - 2026-12-05

### Added
- **Track Folders & Tab Docking**: Collapsible color-coded folders, drag-and-drop docking (Bottom/Left/Right/Floating), and international Virtual Keyboard layouts.

## [0.6.0] - 2026-12-01

### Added
- **MIDI Tracks & Piano Roll**: VST3/AU instrument hosting, Piano Roll & GM Drum Editor, Virtual MIDI Keyboard (`Cmd/Ctrl+K`), and saved layouts.

## [0.5.0] - 2026-11-26

### Added
- **PDC, Wave Editor & Recording**: Automatic Plugin Delay Compensation, docked Wave Editor with stretch markers, and live audio recording.

## [0.4.0] - 2026-11-22

### Added
- **Installers & Branding**: Signed macOS `.dmg` and Windows installers with TramiLoop branding.

## [0.3.0] - 2026-11-22

### Added
- **Unified Bottom Dock**: Explorer, Properties, Mixer with Master strip, horizontal FX Rack, and custom time signatures.

## [0.2.0] - 2026-11-20

### Added
- **Track Colors & Multi-Select**: 32-color picker, linked multi-track controls, and zoom scrollbars.

## [0.1.0] - 2026-11-19

### Added
- **Initial Release**: Multitrack Rubber Band loop DAW with VST3/AU hosting, envelopes, sample browser, recording, `.trami` projects, and WAV export.
