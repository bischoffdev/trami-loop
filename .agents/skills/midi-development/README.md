# MIDI Development Agent Skill

This repository is an agent skill for developing DAWs, plug-ins, firmware, desktop apps, libraries, and other audio projects. It is primarily focused on MIDI and MIDI 2.0, including Universal MIDI Packet (UMP), MIDI-CI, device discovery, transports, and cross-platform MIDI APIs.

The skill helps agents choose supported APIs and SDKs, review existing code, avoid outdated MIDI patterns, and identify release work that requires developer decisions or accounts.

## Scope

- Desktop MIDI apps and libraries for Windows, macOS, and Linux
- DAWs and host applications
- VST3, CLAP, AU, AAX, and LV2 plug-ins
- USB, Bluetooth LE, network, and 5-pin DIN MIDI devices
- MIDI 2.0, UMP, MIDI-CI, and class-compliant firmware
- Licensing, manufacturer and USB IDs, code signing, and release preparation
- General DAW and plug-in engineering advice where it overlaps with MIDI and audio development

This skill uses MIDI 2.0 and UMP by default, while preserving MIDI 1.0 compatibility when a platform or target still requires it.

## Main guidance

- Use the operating system's MIDI API and transports.
- Use stable endpoint IDs, not names or parent USB device state.
- Treat endpoint details and device notifications as live data.
- Assume multiple applications can share MIDI ports.
- Avoid custom drivers and unsupported virtual-port or transport stacks.
- Follow MIDI value scaling, timestamp, and buffer rules from current specifications and platform APIs.
- Check SDK, plug-in format, SysEx ID, USB ID, Bluetooth, trademark, and signing requirements before release.

Read [SKILL.md](SKILL.md) for the full rules and platform overview.

## References

- [Platform anti-patterns](references/anti-patterns.md)
- [Windows MIDI development](references/windows.md)
- [macOS MIDI development](references/macos.md)
- [Linux MIDI development](references/linux.md)
- [Device firmware](references/firmware.md)
- [Licensing and IDs](references/licensing-and-ids.md)
- [Code signing](references/code-signing.md)

MIDI and platform behavior changes. Check the current MIDI specifications and vendor documentation before relying on an API or protocol detail.
