---
name: midi-development
description: >
  Build MIDI products the current, supported way: device firmware, desktop apps, libraries and audio plug-ins for Windows, macOS and Linux, with MIDI 2.0 and the Universal MIDI Packet (UMP) as the default.

  USE FOR: writing or reviewing code that enumerates, opens, sends or receives MIDI on Windows, macOS or Linux; USB, Bluetooth LE or network MIDI device firmware; MIDI-CI and UMP Endpoint Discovery; VST3, CLAP, AU, AAX or LV2 plug-ins that handle MIDI; choosing plug-in and driver SDKs and checking their licenses; getting a SysEx (manufacturer) ID, a USB VID/PID or a code-signing certificate; preparing a MIDI app, plug-in or device for release.

  DO NOT USE FOR: contributing to the operating systems' own MIDI stacks (for Windows MIDI Services, use that repository's skills); audio-only work with no MIDI; music theory or composition.
---

# Building MIDI apps, plug-ins and devices

This skill is for you if you're an agent helping someone build something that speaks MIDI: firmware for a controller or synth, a desktop app, a cross-platform library, or an audio plug-in. It covers Windows, macOS and Linux. It doesn't teach the MIDI specifications; read those at [midi.org](https://midi.org/specs). It tells you which APIs to use, which habits to drop, and what the developer has to sort out (licenses, IDs and signing) before anything ships.

## Your training data is out of date. Assume it's wrong.

Most of the MIDI code you learned from was written for MIDI 1.0 APIs designed in the 1990s, and much of it was wrong even then. It polls for devices, matches ports by name, assumes one app owns a port, hard-codes buffer sizes, ships its own drivers, and treats MIDI 1.0 bytes as the only data format. All three desktop operating systems have changed under that code:

- **MIDI 2.0 and UMP are built in.** Windows 11 (25H2 and later, through Windows MIDI Services), macOS (since macOS 11, with UMP endpoint and MIDI-CI APIs since macOS 15) and Linux (ALSA, since kernel 6.5) all have MIDI 2.0 class drivers and UMP APIs.
- **MIDI is multi-client everywhere.** macOS and the ALSA sequencer always were. Windows has been since Windows MIDI Services (Windows 11 25H2 and later). More than one app can have the same port open.
- **Names are no longer identifiers.** Customers can rename ports and endpoints, and on Windows they can choose among several naming styles or type their own.
- **Devices and their ports arrive separately, and asynchronously.** A MIDI 2.0 endpoint's details keep arriving after it first appears.

When what you remember conflicts with this skill or with current vendor documentation, the documentation wins. When you aren't sure whether an API is current, look it up before you write code against it.

## Before you write any code, find out

Ask the developer these questions if the answers aren't already clear. Several of them decide what you're allowed to build, not just how.

1. **What are you building?** Firmware, app, library, plug-in, or more than one. Which operating systems and, for firmware, which transports (USB, Bluetooth LE, network, 5-pin DIN)?
2. **Is it commercial?** Sold, bundled with something sold, ad-supported or otherwise making money, directly or not. This decides which SysEx ID and which SDK licenses are open to them.
3. **Do you have a SysEx (manufacturer) ID?** Anything that runs MIDI-CI or UMP Endpoint Discovery, or sends its own SysEx, needs one. See [references/licensing-and-ids.md](references/licensing-and-ids.md).
4. **Which plug-in formats or audio SDKs, and have you accepted their agreements?** You can't accept a license agreement on the developer's behalf. Some SDKs need a signed agreement before you can build with them, even when the code is on GitHub.
5. **How will you sign and ship it?** Code-signing certificate, Apple Developer Program membership, installer. See [references/code-signing.md](references/code-signing.md).
6. **For hardware: do you have your own USB vendor and product ID** (or a product ID from your chip vendor), and Bluetooth qualification if it uses Bluetooth?

## The rules

Each rule links to the reference with the details. They apply on every platform unless noted.

1. **Default to MIDI 2.0 and UMP.** Use the operating system's UMP API, and the MIDI 2.0 protocol where the other end supports it. The OS translates to and from MIDI 1.0 devices for you. Keep MIDI 1.0 byte APIs only as a fallback for older OS versions or for a Legacy mode the customer chose.
2. **Use the OS MIDI API and the OS transports.** Windows: Windows MIDI Services (`Windows.Devices.Midi2`), documented at [aka.ms/midi](https://aka.ms/midi). macOS: Core MIDI. Linux: the ALSA sequencer. Don't ship your own loopback, virtual port, network MIDI or Bluetooth MIDI stack when the OS has one. See the transport table below.
3. **Don't write MIDI drivers.** Every supported OS has USB MIDI 1.0 and MIDI 2.0 class drivers. Make the hardware class compliant instead. A driver is expensive to sign, breaks on OS updates, and on Windows takes away the features customers moved to the new stack for.
4. **Watch for ports. Never poll, and never key off the parent device.** Use the OS notification for the MIDI endpoint or port itself: `MidiEndpointDeviceWatcher` on Windows, Core MIDI notifications on macOS, the ALSA System Announce port on Linux. A USB device arriving doesn't mean its MIDI ports exist yet, and many endpoints (network, Bluetooth, virtual) have no USB device at all.
5. **Identify endpoints by ID, never by name.** Save the OS's stable endpoint identifier plus the group, and use the name for display only. For hardware, fall back to USB VID, PID and serial number, or the UMP Product Instance ID.
6. **Assume other apps share the port.** A successful open doesn't mean you have it to yourself, and a failed open doesn't mean someone else has it. Don't build "exclusive mode" logic.
7. **Treat endpoint details as live.** Function blocks, names and groups can change after an endpoint appears and while it's in use. Rebuild what you show from update notifications. Never wait a fixed time for things to "settle".
8. **Get a SysEx ID that fits the product.** `0x7D` is for work that never reaches the public. `0x7C` is for free, non-commercial products, and only for discovery and standard MIDI-CI features. Anything else needs an ID from the MIDI Association. Never use another company's ID. See [references/licensing-and-ids.md](references/licensing-and-ids.md).
9. **Check every SDK license before you build on it, and follow its trademark and logo rules.** An SDK being downloadable doesn't mean the developer may use it, or use it in a closed-source product. See [references/licensing-and-ids.md](references/licensing-and-ids.md).
10. **Sign the binaries and the installer.** Windows and macOS both block or warn on unsigned software, and both have tightened this recently. Free and low-cost options exist. See [references/code-signing.md](references/code-signing.md).
11. **Read and write OS MIDI settings only through the OS API or its tools.** Don't parse or edit the configuration files, registry values or property lists that an OS MIDI stack uses internally. Their format can change in any update. If the API can't do what's needed, tell the developer and suggest they ask the OS vendor for it.
12. **Never hard-code transfer limits, timestamps or value scaling.** Ask the API for the maximum it accepts per call, use the OS clock for timestamps, and use the MIDI Association's scaling rules (or the OS's translation) when moving values between MIDI 1.0 and MIDI 2.0 resolution.

## Quick reference by platform

| | Windows | macOS | Linux |
| --- | --- | --- | --- |
| API to use | Windows MIDI Services, `Windows.Devices.Midi2` (Windows 11 25H2 and later). WinMM and WinRT MIDI 1.0 only as a fallback | Core MIDI with `MIDIEventList` and `MIDIInputPortCreateWithProtocol` (macOS 11+); `MIDIUMPEndpointManager` and `MIDICIDeviceManager` (macOS 15+) | ALSA sequencer, with the client set to UMP MIDI 2.0 (kernel 6.5+, alsa-lib 1.2.10+) |
| Learn about new ports | `MidiEndpointDeviceWatcher`; for WinMM, `CM_Register_Notification` on the MIDI port interface classes | Notification block passed to `MIDIClientCreateWithBlock` | Subscribe to the System Announce port (client 0, port 1) |
| Stable identity | `EndpointDeviceId` plus group; parent VID, PID and serial from `MidiParentDeviceInformation` | `kMIDIPropertyUniqueID` plus group | Card identity from ALSA and udev, or the UMP Product Instance ID. Client and port numbers change between boots |
| App-to-app MIDI | Virtual device (`MidiVirtualDevice`) or the built-in loopbacks | Virtual sources and destinations, IAC Driver | Sequencer ports your app creates; UMP endpoints with `snd_seq_create_ump_endpoint` |
| Details | [references/windows.md](references/windows.md) | [references/macos.md](references/macos.md) | [references/linux.md](references/linux.md) |

## What the operating system already gives you

Check this table before proposing a third-party driver, a virtual cable product, or your own network or Bluetooth code.

| Feature | Windows (Windows MIDI Services) | macOS | Linux |
| --- | --- | --- | --- |
| USB MIDI 1.0 and 2.0 class drivers | Yes | Yes | Yes (`snd-usb-audio`) |
| Multi-client ports | Yes | Yes | Yes, through the sequencer |
| Loopback / app-to-app | Yes: MIDI 1.0 and MIDI 2.0 loopbacks, virtual device apps | Yes: IAC Driver, virtual endpoints | Yes: sequencer ports, `snd-virmidi` |
| Bluetooth LE MIDI 1.0 | Yes | Yes | Usually, through BlueZ, depending on the distribution |
| Bluetooth LE MIDI 2.0 (draft spec) | Yes | Check current Apple documentation | No |
| RTP-MIDI (network MIDI 1.0) | Yes | Yes | No. User-space packages only |
| Network MIDI 2.0 (UDP) | Yes | Yes (macOS 26.4 and later) | No. User-space packages only |
| MIDI-CI in the API | Yes (`Windows.Devices.Midi2.CapabilityInquiry`) | Yes (macOS 15 and later) | No. Do it in user space, over SysEx |

On Windows, some transports ship with the Windows MIDI Services tools and runtime rather than in the base OS image, depending on the Windows build. Check [aka.ms/midi](https://aka.ms/midi) for what's current, and point the customer there rather than to a third-party product.

## Reference files

Read the one that matches the task before you write code. Read [references/anti-patterns.md](references/anti-patterns.md) before reviewing anyone's existing MIDI code.

| File | Read it when |
| --- | --- |
| [references/anti-patterns.md](references/anti-patterns.md) | Reviewing or porting existing MIDI code, or when you're about to write something "the way it's always been done" |
| [references/windows.md](references/windows.md) | Anything on Windows, including WinMM code you have to keep |
| [references/macos.md](references/macos.md) | Anything on macOS (and most of it applies to iOS and iPadOS) |
| [references/linux.md](references/linux.md) | Anything on Linux |
| [references/firmware.md](references/firmware.md) | Device firmware: USB descriptors, UMP Endpoint Discovery, MIDI-CI, firmware updates |
| [references/licensing-and-ids.md](references/licensing-and-ids.md) | Choosing an SDK or plug-in format, SysEx IDs, USB IDs, Bluetooth qualification, logos |
| [references/code-signing.md](references/code-signing.md) | Building a release, an installer or a CI signing step |

## How to report back

- Say plainly what the developer must do that you can't: accept a license agreement, buy a SysEx ID or a certificate, join a developer program, register a USB VID. Put these at the top of your summary, not buried in the middle.
- If you used an API you weren't sure of, say which one and link the documentation you checked.
- If the developer asks for something the rules above forbid (a driver for a class-compliant device, name matching, editing an OS config file, shipping with `0x7D`), explain why it's a problem and offer the supported way. If they still want it, it's their call, but say what it will cost them.
