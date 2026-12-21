# Changelog

All notable changes to **TramiLoop** (`trami-loop`) are documented here.
Format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [1.4.0] - Unreleased

### Added
- **Dockable & Detachable Transport Bar**: Attach the Play Bar at the **Bottom**, **Below Top Toolbar**, or **Detach to Floating Window** (always-on-top) via the new dock button on the right of the bar, right-clicking the bar background, or **View → Transport Bar**, with position and floating window bounds persisted across sessions.
- **One-Click Segmented Grid Bar**: Replaced the scrolling **Grid** dropdown in the main toolbar with a recessed segmented selector (`Off | 1B | 1/2 | 1/4 | 1/8 | 1/16 | 1/32`) for instant one-click grid snap switching.
- **New-Track Drag-and-Drop Placement Indicator**: Dragging an audio file below existing tracks now renders a vertical alignment guide from the ruler, a highlighted target drop box at the snapped step, and a `+ New Track @ Bar X.Y` label before releasing the mouse.
- **In-App Changelog in About Dialog**: Embedded `CHANGELOG.md` into the application binary and added a formatted, scrollable **Changelog** section directly inside **Help → About TramiLoop**.

### Changed
- **Larger Transport Bar & Buttons**: Increased Transport Bar height (`60 px`) with larger, easier-to-hit Rewind, Stop, Play, Record, Loop, Metronome, and Pre-count buttons, scaled-up vector icons, and a larger position readout.
- **Zoom-Adaptive Timeline Grid & Clearer Measure Lines**: Improved visual hierarchy for measure boundaries (stronger alternating measure shading and crisp bar/phrase lines) and added zoom-adaptive line thinning so subdivisions, beats, and bars automatically coarsen when zoomed out instead of blurring together.
- **Simplified Track Types (`Loop` & `One-Shot`)**: Removed the redundant legacy **Disk-Based** track type from the Explorer, Track Header, Track Properties, and clip badges (legacy `.acd` and `.trami` disk-based tracks continue to load seamlessly as `One-Shot`).
- **Auto-Detect Dragged Loops**: Dragging loop audio files from the Explorer onto the timeline now detects ACID loop metadata, filename hints (`loop`/`bpm`/`bar`/`beat`), and loop-length duration so dropped loops automatically set the track type to `Loop` with estimated bars and BPM.

### Fixed
- **Playhead-Synced Explorer Preview**: Previewing a loop in **Sync** mode now adapts to the current playhead phase (`pos % loopFrames`) instead of always starting from the beginning when the playhead is parked or playing mid-song.
- **Stop Preview on Drop / Import**: Active Explorer preview playback now stops immediately when dragging or adding an audio file to a track.
- **Small Zoomed-Out Clips Stay Visible & Clickable**: Enforced a `10 px` minimum visual/hit width with a shared `clipVisualBounds()` helper across painting, clicking, resizing, and marquee selection (fixing narrow clips shrinking to `0 px` and becoming unhittable), added a high-contrast border on narrow clips, and kept very narrow clips in select/move mode to prevent accidental edge trims.

## [1.3.0] - 2026-12-16

### Added
- **Per-Device MIDI Roles (`Notes` / `Control`)**: Each MIDI input device in **Settings → MIDI Settings...** now has independent **Notes** (play armed MIDI instruments) and **Control** (DAW remote/MMC) toggles, preventing controller/DAW ports from triggering synth sounds.
- **Per-Keyboard MIDI Controller Profiles**: Save, switch, and delete learned MIDI remote control mappings per connected MIDI keyboard/controller (plus `All Devices (Global)`), persisted automatically across sessions.
- **Async Cancelable ACID Project Import**: Opening `.acd` / `.acd-zip` projects now runs on a background thread with a live progress dialog and instant **Cancel**, gracefully skipping unreadable sectors on old/scratched CD-ROMs instead of freezing the UI.
- **Non-Blocking Explorer Preview, Preview Volume Slider, Click-to-Seek & Wave Editor Chopper**: Explorer audio previews now decode asynchronously on a background worker (never blocking on huge files or CD tracks), include a real-time **Vol** slider (persisted across sessions and applied to both Explorer and Wave Editor auditioning), support click-to-seek directly on the preview waveform strip, and include a **Chop** button to open any disk file directly in the Wave Editor (`Explorer File` scope) to zoom, loop-preview, create a new track from a selection, or drag the marked slice directly onto any track/position in the timeline.
- **Light Magnetic Clip-Edge Alignment Guides**: Dragging or resizing clips in the timeline now lightly snaps (`6 px` threshold, bypassed with `Shift`) to nearby clip start/end edges across tracks and displays a vertical dashed alignment guide line when aligned.
- **Create Bus & Route Output from Track / Mixer Context Menus**: Right-clicking one or more selected tracks in either the Track Header or Mixer now offers **Add Bus for Selected Tracks** (creates a new bus and routes all selected tracks to it) and a **Route Output to** submenu (`Master` or any existing bus), and the Mixer's add-bus button now clearly reads **+ Bus**.
- **Full Audio Export Dialog (Multi-Format, MP3, Loop Range & Stems)**: Replaced the raw save chooser with a full **Export Audio** dialog supporting **WAV** (16/24/32-bit float), **MP3** (built-in LAME 128/192/256/320 kbps), **FLAC** (16/24-bit), **AIFF** (16/24-bit), and **Ogg Vorbis** (192/256/320 kbps), selectable **Sample Rate** (44.1–96 kHz), **Entire Song** vs **Loop Region** export, and **Master Mix**, **Individual Tracks (Stems)**, or **Folders Merged + Ungrouped Tracks** with live background progress and cancel support.

### Changed
- **Consistent Readable Typography, Header Scaling, Cleaner Menus & Windows Menu Bar**: Raised minimum readable text sizes across Instrument/FX pickers and control labels, scaled top header toolbar buttons and widths with `Typography::scaledPx`, added recursive dynamic re-layout on **View → Base Font Size** changes, consolidated all display/appearance/workspace controls under **View** (`Waveform Scale`, `Light Theme`, `Base Font Size`, `Panels`, `Layouts`), renamed the toolbar dropdown to **Edit Modes** (also mirrored in **Edit**), renamed Explorer's **Chop** button to **Wave Edit** with a right-click file context menu, and added custom dark/light themed Windows menu bar rendering.

### Fixed
- **Clip FX Tails Ring Out Naturally**: Clips with Clip FX (delays, echoes, reverbs) now continue processing their wet FX tails after the clip ends during playback (up to 2.5 s of continuous silence / 20 s max) instead of cutting off abruptly at the clip boundary.
- **Audio Clip Joining Consolidates All Selected Clips**: Joining multiple audio clips on a track now renders/consolidates all selected clips into a single stereo waveform preserving timing, gaps, overlaps, gains, fades, pitch, and reversals.
- **Explorer Cloud Storage (Google Drive / iCloud) & Subfolders**: Made folder tree expansion and file scanning asynchronous off the UI thread, pinned hidden/CloudStorage roots cleanly instead of resetting to Home, and displayed subfolders in the right pane alongside audio files.
- **Overlapping Clip Volume Handles, Loop-Off End Stop & Erase Tool Performance**: Prioritized direct volume-handle clicks on overlapping clips, kept playhead parked at the end when loop mode is off, and removed redundant `republish()` / cursor churn when using the Erase tool.

## [1.2.0] - 2026-12-14

### Added
- **FLAC, MP3, OGG, AIFF & Audio CD (`.cda`) Sample Support**: Enabled built-in FLAC, Ogg Vorbis, and MP3 decoding alongside WAV/AIFF across the Explorer, preview, and drag-and-drop, plus direct Audio CD importing (Win32 `IOCTL_CDROM_RAW_READ` for `.cda` tracks on Windows and mounted `/Volumes` `.aiff` CD tracks on macOS).
- **Explorer Project Root Shortcut**: Added the active project root folder (`Project (<name>)`) at the top of the Explorer's folder dropdown and folder tree whenever a project is open or saved.
- **Wave Editor Loop Beats Selector**: Added a **Beats** dropdown (`1–64` beats) directly to the Wave Editor bottom bar and fixed Track Properties **Number of Beats** changes being overwritten by the stale Original Tempo field.
- **Disable Timeline Grid (`Grid: Off`)**: Added an **Off** option to the track view **Grid** dropdown that hides vertical grid lines in the track area, disables grid snapping for moving, resizing, splitting, painting, and automation editing, and persists across sessions.
- **Already-Running Instance Notice**: Launching TramiLoop while another instance is already running now brings the existing window to the foreground and displays a clear `"TramiLoop is already running"` notice (opening a `.trami` project file still loads it directly without a popup).

### Changed
- **Explorer Real Folder Tree**: Replaced the re-rooting folder list with a lazy-loaded hierarchical folder tree on the left (expanding and highlighting selected folders in place without touching closed folders on startup) and an audio-files-only list on the right.
- **Deferred On-Demand Plugin Scanning**: Removed automatic plugin scanning at startup so TramiLoop launches immediately. The first time you open an Instrument or FX picker (or FX Rack) without a saved cache, plugins are scanned once non-blockingly with live progress and cached to disk until you explicitly click **Rescan** / **Scan...**.

### Fixed
- **Multi-Channel Shared MIDI Instrument Stuck Notes**: Fixed six root causes of stuck notes on multi-channel shared instruments (e.g. Kontakt 8 across multiple MIDI channels): live NoteOff & Sustain Off now always release on the original channel even after switching tracks, `scheduleRange` never drops NoteOff/Sustain Off on mute/solo, mid-playback snapshot swaps immediately release orphaned sequenced notes, muting a host track sends Sustain Off + All-Notes-Off across all 16 channels instead of only Ch 1, end-of-pattern NoteOffs are clamped inside the pattern range, and `PluginHost` preserves NoteOffs lock-free if `tryLock` contends with UI sync.
- **Overlapping Clip Dragging**: Fixed `findClipAt()` cycling selection to an underlying clip on mouse-down and aligned `hitTestResize()` with the active target clip so the topmost / selected overlapping clip can always be dragged away cleanly.
- **Create Track from Wave Selection Places Clip at Playhead**: Extracting a selection to a new track in the Wave Editor now automatically places a clip of the extracted audio at the current main timeline playhead position (extending pattern length if needed).
- **Direct Selection Volume Handle in Wave Editor**: Added a visible horizontal gain line and draggable `0.0 dB` pill handle directly on active Wave Editor selections (drag up/down for `+24 dB` to `-inf`, hold `Shift` for fine precision).
- **Held Live MIDI Notes Across Loop Wrap**: Loop-boundary voice cleanup now releases only active sequenced clip notes instead of sending channel-wide Sustain Off / All Notes Off, so live notes held on a hardware or virtual keyboard continue ringing uninterrupted when the loop restarts.
- **Virtual Keyboard Header Button**: Restored a dedicated **Keys** button (with piano icon and active highlight) in the top header toolbar next to **Follow** to toggle the Virtual MIDI Keyboard in one click.
- **Smooth Wave Editor Selection & Edge Dragging**: Cached per-column waveform peaks, eliminated redundant toolbar rebuilds during drag, added sub-pixel drag tracking and zoomed viewport edge auto-scroll, added `Shift+click` and `Shift+drag` selection creation/extension from the playhead or active selection, added visible start/end grip handles with wider hit zones, and fixed zoomed-in selections disappearing due to a normalized minimum threshold.
- **Headless Persistent Plugin Scan Worker**: Plugin scanning now reuses a single background worker process (`--scan-worker`) initialized with `NSApplicationActivationPolicyProhibited` on macOS before AppKit starts, eliminating Dock/taskbar icons and avoiding spawning a separate process per plugin.
- **Silent Crash Handling During Plugin Scans**: Installed async-signal-safe fatal signal handlers (`SIGSEGV`, `SIGBUS`, `SIGILL`, `SIGABRT`, `SIGFPE`, `SIGTRAP`) and Windows unhandled-exception suppression inside the scan worker so crashing third-party plugins are cleanly blacklisted and the worker respawns without triggering macOS `"TramiLoop quit unexpectedly"` crash notifications.

## [1.1.0] - 2026-12-11

### Added
- **Out-of-Process Crash-Safe Plugin Scanning**: Each VST3/AU plugin is now scanned inside an isolated headless worker process (`--scan-plugin`) with a 15-second hang timeout and Windows crash-dialog suppression, so crashing or unresponsive third-party plugins are cleanly blacklisted without crashing TramiLoop on startup.
- **Piano Roll MIDI Panic Button**: Added a **Panic** button to the Piano Roll toolbar that sends Sustain Off (`CC 64`), All Notes Off (`CC 123`), and All Sound Off (`CC 120`) across all 16 channels on every MIDI track to immediately silence stuck notes.
- **Live Loop MIDI Overdub**: Recording MIDI inside an active loop region now commits completed notes right before the loop wraps so pass 1 immediately plays back on pass 2 while layering additional passes into the same clip (in a single undo step).
- **Punch-In / Punch-Out Recording**: Pressing Record (`R` or toolbar button) while playback is already running punches in immediately without pre-count interruption, and pressing Record again punches out while keeping playback running.
- **Playhead Cap Dragging**: Grab and drag the playhead directly by its top cap in both the main timeline ruler and the Piano Roll ruler.
- **Linked Volume & Pan for Shared MIDI Instruments**: Shared-instrument child tracks now live-link their Volume and Pan controls (in both the Track Header and Mixer) to the host instrument channel with teal linked readout indicators and tooltips.

### Changed
- **Split-Button MIDI Instrument Slot**: Added a dedicated **`▾`** dropdown chevron next to the loaded instrument name on both Track Headers and Mixer strips (click name to open GUI, click `▾` to change, share, or remove the instrument).
- **Piano Roll Paste at Playhead**: `Cmd+V` / `Ctrl+V` in the Piano Roll now pastes notes at the current playhead position (snapped when Snap is enabled), creating or extending the clip at the playhead automatically.
- **Clip Reverse Shortcut**: Moved clip reverse to `Shift+R` so bare `R` always toggles recording from the track view.
- **Multi-Instrument Performance**: Per-track plugin locks, lock-free atomic PDC latencies, parallel multi-core MIDI instrument rendering, muted MIDI track DSP skip, and skipping redundant thumbnail re-capture when opening instrument windows.
- **Windows 10 Build Hardening**: Explicitly pinned `_WIN32_WINNT=0x0A00` / `WINVER=0x0A00` in CMake and `MinVersion=10.0` in the Windows installer.
- **Single-Instance Enforcement**: Only one interactive TramiLoop instance can run at a time; launching it again focuses the existing window (or opens the passed `.trami` project in it), while headless `--scan-plugin` workers remain allowed.

### Fixed
- **Preserved Live Instruments on Track Delete/Reorder**: Deleting, duplicating, or reordering tracks now remaps live hosted instruments and FX chains by stable track runtime ID instead of track index, preventing instrument sounds from resetting or misrouting.
- **Smooth MIDI Release on Stop**: Stopped clearing PDC delay buffers on idle stopped audio blocks, eliminating scratchy/choppy release tails when stopping playback.
- **First Recorded MIDI Note Capture**: Added pre-roll held-note capture so early beat-1 downbeat hits during pre-count or record start are never dropped.
- **Piano Roll Playhead Visibility**: Always render the playhead line and ruler handle in the Piano Roll even when stopped, repainting immediately on seek.
- **Live WAV Edits During Playback**: Editing WAV audio in the Wave Editor now immediately updates both active Wave Editor preview and live timeline playback.
- **Main Window Layout Persistence**: Saved `lastSession` before window teardown on shutdown and added fullscreen state persistence so custom layouts and session restore always preserve main window position and size.

## [1.0.0] - 2026-12-10

### Added
- **MIDI Remote Control, MIDI Learn & MMC**: Out-of-the-box Universal MMC SysEx transport control plus wait-free **MIDI Learn** (**Settings → MIDI Settings...** or right-click any Transport button) to map hardware buttons, pads, knobs, and faders to Record, Play/Pause, Stop, Rewind, Loop, Metronome, Pre-Count, Undo/Redo, Track Navigation, Mute/Solo/Arm, Track Volume/Pan, and Master Volume.
- **Startup Splash Screen & Incremental Plugin Scan**: Frameless studio splash screen with automatic startup scan for newly installed or modified VST3/AU plugins (fast-skipping cached plugins).
- **Searchable MIDI Instrument & FX Picker**: Floating searchable popover (`All` / `VST3` / `AU` filters, vendor labels, cached plugin thumbnails, shared-track shortcuts, and keyboard navigation).
- **Console-Style Inline Mixer Inserts**: Inline FX slots (and MIDI Instrument slot) directly on Track, Bus, and Master Mixer strips with click-to-open UI, power-dot/`Alt+click` bypass, right-click reorder/remove, and `+ FX` popover.
- **Named Project Files & Rename Project**: Projects save as `<ProjectName>/<ProjectName>.trami` (backwards-compatible with legacy `project.trami`), with **File → Rename Project...** to rename folder, `.trami` file, song title, and Recent Projects entry together.
- **Open Button Recent Projects Dropdown**: Split chevron dropdown (and right-click) on the toolbar **Open** button for one-click access to Recent Projects.
- **Multi-Track Move & Delete**: Drag-and-drop (with `"N tracks"` badge), right-click **Move N Tracks Up/Down**, and **Delete N Tracks** operate on all selected tracks together in one undo step.
- **Configurable Base Font Size & Unified UI Styling**: **Settings → Base Font Size** (`10–16 pt`) with live rescaling across all windows and unified Typography & bevel button tokens.
- **Audio Settings DSP & Latency Panel**: Live Sample Rate / Buffer / Round-Trip Latency / PDC / DSP % readout plus **Multi-Core Instrument Processing** and **Automatic PDC** toggles.
- **Piano Roll Ruler Seek & Solo (`S`)**: Single-click ruler to seek main playhead (drag zooms), plus toolbar `S` button to solo the active MIDI track.

### Changed
- **Real-Time MIDI, Audio & Plugin Performance**: Lock-free multi-core MIDI synth worker pool with real-time `QOS_CLASS_USER_INTERACTIVE` / `TIME_CRITICAL` thread priority, zero-lock unchanged plugin chain fast-paths, wait-free atomic PDC latency caches, and intra-block sample-accurate live hardware MIDI timestamps.
- **Consistent `Space` Playback**: `Space` plays the main timeline everywhere including the Wave Editor (`Shift+Space` or local `▶` auditions the sample/slice in isolation).
- **Duplicate Track Placement**: Duplicating a track inserts directly below it and preserves its folder membership.
- **Mute & Solo Excluded from Undo/Redo**: Muting and soloing no longer push undo history states and are preserved across Undo/Redo.

### Fixed
- **Wave Editor Selection**: Clicking and dragging horizontally inside an existing selection now starts a new selection (vertical drag still adjusts selection gain), and expanding a selection to the left updates the Wave Editor playback start point immediately.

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
