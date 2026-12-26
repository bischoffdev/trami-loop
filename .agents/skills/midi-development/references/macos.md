# macOS (and iOS / iPadOS)

Use **Core MIDI** with its UMP APIs. Core MIDI has supported MIDI 2.0 and UMP since macOS 11 and iOS 14, and added UMP endpoint, function block and MIDI-CI APIs in macOS 15 and iOS 18. It has always been multi-client. Apple's documentation is the authority: [developer.apple.com/documentation/coremidi](https://developer.apple.com/documentation/coremidi). Check the "Deprecated" markers there before using anything you remember.

## Use the UMP APIs, not `MIDIPacketList`

The byte-based API you'll find in most old code is deprecated:

| Don't use | Use |
| --- | --- |
| `MIDIPacketList`, `MIDIPacket`, `MIDISend`, `MIDIReceived` | `MIDIEventList`, `MIDIEventPacket`, `MIDISendEventList`, `MIDIReceivedEventList` |
| `MIDIInputPortCreate`, `MIDIInputPortCreateWithBlock` | `MIDIInputPortCreateWithProtocol`, passing `kMIDIProtocol_2_0` (or `kMIDIProtocol_1_0` if you really want MIDI 1.0 protocol in UMP) and a `MIDIReceiveBlock` |
| `MIDISourceCreate`, `MIDIDestinationCreate` | `MIDISourceCreateWithProtocol`, `MIDIDestinationCreateWithProtocol` |
| `MIDIClientCreate` with a C callback | `MIDIClientCreateWithBlock` |

- Core MIDI translates between MIDI 1.0 and MIDI 2.0 protocol for you, so a MIDI 2.0 input port receives MIDI 2.0 messages even from a MIDI 1.0 keyboard. Don't write your own up-conversion unless you need something Core MIDI doesn't do.
- Build and walk event lists with `MIDIEventListInit`, `MIDIEventListAdd` and `MIDIEventPacketNext`. Don't compute packet offsets by hand.
- The receive block runs on a high-priority Core MIDI thread. Copy the data out and return quickly. No locks that the UI thread holds for long, no allocation-heavy work, no UI calls.

## UMP endpoints, function blocks and MIDI-CI (macOS 15 and later)

- `MIDIUMPEndpointManager` lists UMP endpoints (`MIDIUMPEndpoint`) and their function blocks (`MIDIUMPFunctionBlock`), and notifies you when they change.
- `MIDIUMPMutableEndpoint` and `MIDIUMPMutableFunctionBlock` let an app publish its own UMP endpoint, with function blocks, that other apps see as a MIDI 2.0 device. Use this for app-to-app MIDI 2.0 instead of plain virtual sources and destinations.
- `MIDICIDeviceManager` and related classes discover MIDI-CI devices, and let an app take part in MIDI-CI. MIDI-CI needs a SysEx ID; see [licensing-and-ids.md](licensing-and-ids.md).
- Keep a fallback to plain sources and destinations for macOS 11 to 14 if you support them.

## Finding sources and destinations

- **Don't poll** `MIDIGetNumberOfSources` and `MIDIGetNumberOfDestinations`. Pass a notification block to `MIDIClientCreateWithBlock` and react to `kMIDIMsgObjectAdded`, `kMIDIMsgObjectRemoved` and `kMIDIMsgPropertyChanged`. Re-read the endpoint's properties on every property change, because names and other details can change while it's connected.
- **Don't wait on the USB device.** Watch for the Core MIDI endpoint. Network, Bluetooth and virtual endpoints have no USB device at all.
- An endpoint can be offline (`kMIDIPropertyOffline`) and still listed. Show that rather than hiding the endpoint, so the customer's saved setup still makes sense.

## Identifying endpoints: never by name

- Save `kMIDIPropertyUniqueID` (plus the group, for UMP) and look the endpoint up with `MIDIObjectFindByUniqueID` next time. Show `kMIDIPropertyDisplayName` to the customer, but don't store it as an identifier. Customers rename devices and ports in Audio MIDI Setup.
- **When you create virtual sources or destinations, give them a fixed `kMIDIPropertyUniqueID`** that you save and reuse every launch. Otherwise every other app that saved a connection to yours loses it each time your app restarts. If setting the ID fails because it's taken, pick another and save that.
- For hardware, the UMP Product Instance ID and the USB serial number identify one unit; manufacturer and model identify a product.

## Built-in features to use instead of your own

- **IAC Driver** for loopback between apps (the customer turns it on in Audio MIDI Setup).
- **Virtual sources and destinations** your app creates, or a UMP endpoint (`MIDIUMPMutableEndpoint`) on macOS 15 and later.
- **Network MIDI**: RTP-MIDI through `MIDINetworkSession`, and Network MIDI 2.0 over UDP in Audio MIDI Setup on macOS 26.4 and later.
- **Bluetooth LE MIDI 1.0**: the customer pairs in Audio MIDI Setup. On iOS and iPadOS, show `CABTMIDICentralViewController` (CoreAudioKit) so they can pair inside your app.
- **USB MIDI 1.0 and 2.0 class drivers.** Class-compliant devices need nothing installed.

**Don't write a Core MIDI driver plug-in** for hardware that can be class compliant. If you're making the hardware, make it class compliant.

## Audio Unit plug-ins

- **On macOS, build AUv2 plug-ins (`.component`) with Apple's modern [AudioUnitSDK](https://github.com/apple/AudioUnitSDK).** It's what most plug-in makers ship, and it supports the current features, including MIDI 2.0 event lists. Don't start from the old Core Audio Utility Classes (`AUPublic`, `PublicUtility`) that most existing AU code and tutorials are built on.
- **AUv3** (an app extension inside an app) is needed for iOS and iPadOS. On macOS few companies use it, because it doesn't give you a dependable threading model: calls can come from any thread at any time. If you do use it on macOS, design for that from the start.
- **Receive MIDI as event lists, not `MIDIPacketList`.** In AUv2, override `MIDIEventList` in `AUBase` or `AUMIDIBase`. In AUv3, use `scheduleMIDIEventListBlock` and `MIDIOutputEventListBlock`. A lot of shipping plug-ins still use the old `MIDIPacketList` path; don't copy them.
- **Negotiate the MIDI protocol.** Declare the protocol your plug-in wants with [`AudioUnitMIDIProtocol`](https://developer.apple.com/documentation/audiotoolbox/auaudiounit/audiounitmidiprotocol) (`kAudioUnitProperty_AudioUnitMIDIProtocol` in AUv2). The host tells you its protocol in `hostMIDIProtocol` (`kAudioUnitProperty_HostMIDIProtocol`). Ask for MIDI 2.0 and handle whatever the host actually sends.
- Never block the render thread on MIDI, locks, file or network I/O.

## Sandboxing, entitlements and signing

- Mac App Store apps must be sandboxed. Core MIDI works in the sandbox. Bluetooth needs `com.apple.security.device.bluetooth`; network MIDI needs `com.apple.security.network.client` and `com.apple.security.network.server`.
- Apps outside the App Store must be signed with a Developer ID, use the Hardened Runtime and be notarized. Since macOS 15, customers can't Control-click past an unsigned or unnotarized app. See [code-signing.md](code-signing.md).
- A plug-in host that loads third-party plug-ins needs `com.apple.security.cs.disable-library-validation`.

## Settings

Change MIDI setup only through Core MIDI calls or Audio MIDI Setup. Don't edit Core MIDI's saved setup files or preference files directly.

## Testing

- Audio MIDI Setup's MIDI Studio window shows what Core MIDI sees, including offline devices.
- The MIDI Association's [MIDI 2.0 Workbench](https://github.com/midi2-dev/MIDI2.0Workbench) can act as a MIDI 2.0 peer for UMP Endpoint Discovery and MIDI-CI testing.
- Test on Apple silicon and, if you still ship it, Intel.
