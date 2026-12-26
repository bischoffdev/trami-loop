# MIDI anti-patterns

These patterns are all over existing MIDI code, tutorials, forum answers and older libraries, which means they're all over what you learned from. Some were always bugs. Others worked on the old stacks and break on the current ones. When you review or port MIDI code, look for each of these. When you write new code, don't reproduce them, however familiar they look.

## Design

| Don't | Why it's wrong | Do |
| --- | --- | --- |
| Make MIDI 1.0 bytes your internal format and treat MIDI 2.0 as an add-on | Every OS now uses UMP internally. Byte streams lose groups, high resolution and per-note data, and need conversion at every edge | Use UMP internally. Convert to bytes only where something truly needs bytes, such as a Standard MIDI File |
| Default to the MIDI 1.0 protocol | All three desktop OSes translate for MIDI 1.0 devices, so asking for MIDI 2.0 costs nothing and gains resolution | Ask for MIDI 2.0 protocol. Let the OS translate |
| Write a MIDI driver, a virtual cable driver or a loopback driver | Every supported OS has class drivers, loopbacks and app-to-app MIDI. A driver needs kernel signing, breaks on OS updates, and on Windows takes away the features of the new stack | Make hardware class compliant. Use the OS's virtual endpoints and loopbacks |
| Write your own RTP-MIDI, Network MIDI 2.0 or Bluetooth LE MIDI stack for a desktop app | Windows and macOS have them built in. Two stacks on one PC fight over the same devices | Use the OS transport. On Linux, say it needs a user-space package |
| Recommend a third-party virtual MIDI cable or a vendor driver to get multi-client access | The OS already does this | Point the customer to the OS feature |
| Parse or edit the OS's MIDI configuration files, registry values or property lists | Not a supported interface. The format changes without notice, and writing while the OS also writes corrupts the customer's setup | Use the OS API or its own settings tools. If they can't do it, ask the OS vendor |

## Finding devices

| Don't | Why it's wrong | Do |
| --- | --- | --- |
| Poll the device count (`midiInGetNumDevs`, `MIDIGetNumberOfSources`, re-reading `/proc/asound`) | Wastes CPU forever. On Windows each call now reaches the MIDI service, so polling every 100 ms becomes hundreds of cross-process calls a second | Use the OS notifications. See the platform files |
| Start enumeration when a USB or Bluetooth device arrives | The device appears before its MIDI ports do, and network, Bluetooth and virtual endpoints have no USB device at all | Watch for the MIDI endpoint or port itself |
| Take one snapshot of an endpoint and treat it as final | MIDI 2.0 endpoints report function blocks and names after they appear, and can change them at any time | Update from change notifications for as long as you're running |
| Wait a fixed time for a device to "settle" | There's no time after which details are final | React to updates |
| Require a restart of the app, or a reboot, to see new devices | Nothing in a current OS needs it | Handle arrival and removal live |
| Show function blocks and USB group terminal blocks as two separate lists | They describe the same groups. The customer sees every port twice | Use function blocks when there are any, otherwise group terminal blocks. Never both |
| Show the OS's diagnostic or test endpoints to customers | They're for testing and confuse musicians | Use the default filters, which hide them |

## Identity

| Don't | Why it's wrong | Do |
| --- | --- | --- |
| Save a port by name, or match ports by name | Customers rename endpoints and ports; Windows offers several naming styles and custom names; two identical devices share a name | Save the OS's endpoint ID plus the group. For hardware, also VID, PID and serial, or the UMP Product Instance ID |
| Save a port index or an ALSA client number | Indexes and numbers change between runs and when devices come and go | Resolve the saved ID to an index or number each time you open |
| Save a function block number as a port address | A block is a description of groups, not an address, and block numbers don't map to group numbers | Save the group |
| Show groups and channels as 0 to 15 | People count from 1 | Show 1 to 16. Store 0 to 15 |
| Create virtual endpoints with a new random ID every launch (macOS) | Every app that saved a connection to yours loses it | Use a fixed unique ID you save |

## Opening and sharing

| Don't | Why it's wrong | Do |
| --- | --- | --- |
| Assume an open port is yours alone, or that a failed open means another app has it | Ports are multi-client on every desktop OS | Don't build exclusive-mode logic |
| Open one connection per group or per MIDI 1.0 port on a Windows MIDI Services endpoint | Each connection costs a cross-process buffer | One shared, reference-counted connection per endpoint. Filter groups in software |
| Open the port, then set up receive buffers and callbacks | Messages can arrive straight away and are lost | Set up everything first, then open |
| Close a shared connection when one of its ports closes | Other ports using it stop receiving | Close it when the last user closes |

## Sending and receiving

| Don't | Why it's wrong | Do |
| --- | --- | --- |
| Hard-code a maximum message or buffer size | Limits differ by endpoint, OS and release | Ask the API, split on message boundaries, stop at the first failure |
| Treat a timestamp as a delay, or as relative to when the port opened | On Windows MIDI Services timestamps are absolute, from system boot. On Core MIDI they're host time. Using a delay as a timestamp sends everything at once, or never | Use the OS clock and its helper functions |
| Send any part of a SysEx message through a short-message call because it happens to be three bytes or less | Short-message paths don't track SysEx state, so the end of the message is lost. It only fails when the total length happens to land on that size | Send every part of SysEx through the SysEx path |
| Do heavy work, take long locks or touch UI in a MIDI receive callback | It runs on a high-priority OS thread and delays every message behind it | Copy the data out, hand it to your own thread, return |
| Write your own MIDI 1.0 to MIDI 2.0 value scaling | Most hand-written versions get the center value or the top of the range wrong | Use the MIDI Association's scaling rules, or let the OS translate |
| Send JR timestamps from an app | Desktop hosts don't use them, and Windows MIDI Services asks apps not to send them | Leave them out |

## WinMM code you still have to keep

| Don't | Do |
| --- | --- |
| Free a `MIDIHDR` buffer without unpreparing it, or ignore `MIDIERR_STILLPLAYING` from `midiOutUnprepareHeader` | Unprepare first. If it says the driver still owns the buffer, don't free it |
| Re-queue SysEx input buffers from another thread, or find them by scanning for `MHDR_DONE` | Re-queue the header you were handed, from the callback, on both `MIM_LONGDATA` and `MIM_LONGERROR` |
| Call `midiInAddBuffer` from the callback while another thread is stopping the same input | Set a "stopping" flag under a lock first, and don't hold that lock across `midiInStop` |
| Call `midiInReset` before `midiInStop`, or close before unpreparing | Stop, reset, unprepare each header, then close. Don't free anything the callback uses until `midiInClose` returns |
| Retry `MIDIERR_NOTREADY` in a tight loop | Wait between retries and give up after a set time |
| Close a handle you never opened | Initialize handles to null and check before closing |

The [library porting guide](https://aka.ms/MidiLibraryPorting) explains each of these with code.

## Old APIs to stop using

| Platform | Stop using | Use |
| --- | --- | --- |
| Windows | WinMM and WinRT MIDI 1.0 as the main path; DirectMusic for MIDI; the `Microsoft.Windows.Devices.Midi2` preview package | `Windows.Devices.Midi2`, with WinMM as a fallback only |
| macOS / iOS | `MIDIPacketList`, `MIDISend`, `MIDIReceived`, `MIDIInputPortCreate`, `MIDISourceCreate`, `MIDIDestinationCreate` | `MIDIEventList`, `MIDISendEventList`, `MIDIInputPortCreateWithProtocol`, the `...WithProtocol` endpoint functions |
| Linux | Legacy-only sequencer clients for new MIDI 2.0 work; raw MIDI devices in general-purpose apps | A sequencer client set to UMP MIDI 2.0 |
| Plug-ins | VST 2 | VST 3, CLAP, AU or AAX, depending on the hosts you need |
| Audio Units | The old Core Audio Utility Classes (`AUPublic`, `PublicUtility`); `MIDIPacketList` MIDI input | Apple's modern [AudioUnitSDK](https://github.com/apple/AudioUnitSDK) for AUv2; `MIDIEventList` input and `AudioUnitMIDIProtocol` negotiation |

## Releasing

| Don't | Do |
| --- | --- |
| Ship with SysEx ID `0x7D`, or with another company's ID | Use `0x7C` only for a free, non-commercial product that sticks to discovery and standard MIDI-CI. Otherwise get your own ID |
| Ship with the VID/PID from a USB stack's examples | Use a VID/PID you're entitled to |
| Give every unit the same serial number or Product Instance ID | Make both unique per unit |
| Build on an SDK before checking its license, or use a format's logo without following its rules | Check the license and trademark terms first. See [licensing-and-ids.md](licensing-and-ids.md) |
| Ship unsigned binaries or an unsigned installer, or tell customers to bypass security warnings | Sign and, on macOS, notarize. See [code-signing.md](code-signing.md) |
