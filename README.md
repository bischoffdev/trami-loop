# TramiLoop

A fast, focused multitrack audio & MIDI loop DAW for **macOS** and **Windows**.

Built around a single horizontal timeline with tempo-synced Rubber Band time-stretching, external VST3/AudioUnit instrument & effect hosting, and a flexible multi-zone dock (**Explorer**, **Properties**, **Wave**, **MIDI**, **Mixer**, **FX**).

![TramiLoop Song Timeline](assets/screenshot.png)

---

## Highlights

- **Multitrack Timeline & Folders**: `LOOP`, `1-SHOT`, `DISK`, and `MIDI` tracks with live Rubber Band time-stretching, collapsible track folders, 32 track colors, custom time signatures, swing, key conforming, markers, and live editing during playback.
- **MIDI & Piano Roll / GM Drum Editor**: Host external VST3/AU instruments (including shared multi-timbral instruments across channels 1–16), record & overdub live MIDI, use scale highlighting/fold/quantize, and play via the built-in **Virtual MIDI Keyboard** (`Cmd/Ctrl+K`).
- **Mixer, Buses & Automation**: Vertical channel strips, up to 16 Group/Submix buses, pinned Master strip with peak-hold & `CLIP` indicator, multi-point clip/track/master envelopes, and automatic **Plugin Delay Compensation (PDC)**.
- **External VST3 / AudioUnit FX Rack**: Horizontal signal-flow rack (`IN → [Plugin] → OUT`) for **Clip**, **Track**, **Bus**, and **Master FX** with cached plugin editor thumbnails and floating non-modal native UIs.
- **Docked Wave Editor**: Destructive sample & non-destructive clip editing (trim, normalize, silence, fades, gain, reverse, make unique, slice to new track) with independent audition transport and stretch markers.
- **Flexible Workspace**: Dock panels along Bottom, Left, or Right edges or detach into tabbed floating windows, save custom layouts, switch Dark/Light themes, and get notified of new GitHub Releases.
- **Projects & Export**: Hybrid `.trami` projects (external samples referenced in place, **Collect All Samples and Save**, recursive **Find Missing Samples**), legacy `.acd` / `.acd-zip` import, and offline WAV mixdown export.

---

## Screenshots

| MIDI Piano Roll & Drum Editor | Console Mixer & Submix Buses |
|---|---|
| ![MIDI Piano Roll](assets/screenshot-midi.png) | ![Mixer](assets/screenshot-mixer.png) |

| Wave Editor | VST3 / AudioUnit FX Rack |
|---|---|
| ![Wave Editor](assets/screenshot-wave.png) | ![FX Rack](assets/screenshot2.png) |

---

## Install (macOS & Windows)

Download the latest release from [GitHub Releases](https://github.com/bischoffdev/trami-loop/releases/latest):

- **macOS**: Open `TramiLoop-v<version>-macOS.dmg` and drag **TramiLoop.app** to **Applications**. If Gatekeeper blocks an unsigned build, run:
  ```bash
  xattr -cr /Applications/TramiLoop.app
  ```
- **Windows**: Run `TramiLoop-v<version>-Windows-Setup.exe` (per-user install, no admin prompt). If SmartScreen warns, choose **More info → Run anyway**.

---

## Key Shortcuts

| Shortcut | Action | Shortcut | Action |
|---|---|---|---|
| `Space` / `0` / `Return` | Play·Pause / Stop / Rewind | `V` / `P` / `E` / `S` | Select / Paint / Erase / Split |
| `J` / `R` / `M` | Join / Reverse / Add Marker | `F` / `B` / `Cmd+K` | Follow / Bottom Dock / Virtual MIDI Keys |
| `Cmd+Z` / `Cmd+Shift+Z` | Undo / Redo | `Cmd+N` / `O` / `S` / `E` | New / Open / Save / Export WAV |
| `Cmd+=` / `Cmd+-` / `Cmd+0` | Zoom In / Out / Reset | `Cmd+/` | Full Keyboard Shortcuts Reference |

*(Use `Ctrl` instead of `Cmd` on Windows; `Ctrl+Y` for Redo.)*

---

## Building from Source

Requires **CMake 3.24+** and a **C++20** compiler (JUCE 8, Rubber Band, and Catch2 are fetched automatically):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Launch with `open build/src/TramiLoop_artefacts/Release/TramiLoop.app` (macOS) or `.\build\src\TramiLoop_artefacts\Release\TramiLoop.exe` (Windows).

---

## License

GNU Affero General Public License v3 (AGPLv3) — see [LICENSE](LICENSE).
