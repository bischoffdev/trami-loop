# Device firmware

This covers firmware for MIDI hardware: controllers, synths, interfaces, and anything that talks MIDI over USB, Bluetooth LE, a network or 5-pin DIN. Read the specifications for the details: the UMP and MIDI 2.0 Protocol specification, MIDI-CI, and USB MIDI 2.0 are all free at [midi.org](https://midi.org/specs). Read the spec section before you implement a message. Don't trust memory, including your own.

## Before you start

The developer needs these before the device ships. Ask about them at the start, because some take weeks. Details are in [licensing-and-ids.md](licensing-and-ids.md).

- **A SysEx (manufacturer) ID.** MIDI 2.0 devices send it in the UMP Device Identity Notification and in MIDI-CI Discovery. Use `0x7D` while prototyping, `0x7C` only for a free, non-commercial release that uses discovery and standard MIDI-CI features, and your own ID for anything else.
- **A USB VID and PID they're allowed to use.** Never the one from the USB stack's examples.
- **Bluetooth SIG qualification**, if the product uses Bluetooth.

## Be class compliant. Don't need a driver.

Every current desktop OS has USB MIDI 1.0 and USB MIDI 2.0 class drivers. A class-compliant device works the moment it's plugged in, on every OS, with every app, shared by several apps at once. A device that needs a vendor driver loses all of that and adds a driver for the developer to maintain and sign forever.

## USB MIDI 2.0 descriptors

- **Put USB MIDI 1.0 on alternate setting 0 and USB MIDI 2.0 on alternate setting 1** of the MIDI Streaming interface, as the USB MIDI 2.0 specification describes. Hosts that only know MIDI 1.0 use setting 0; MIDI 2.0 hosts select setting 1.
- **Give every unit a unique `iSerialNumber`.** Without one, the OS treats the device as new each time it's moved to a different USB port, and the customer's names and settings for it are lost. A serial number that's the same on every unit is worse than none.
- **Put a clear product name in `iProduct`.** It becomes the endpoint name. Don't put the serial number in it.
- **Name your jacks (`iJack`) on the MIDI 1.0 setting**, short and distinct ("DIN 1", "Editor"). Hosts build port names from them, within a 31-character limit on Windows.
- **Name your group terminal blocks**, and make the group terminal blocks agree with the function blocks you report in-protocol. Hosts that see both will prefer the function blocks.
- The [USB MIDI 2.0 descriptor builder](https://github.com/midi2-dev/usbMIDI2DescriptorBuilder) helps get the descriptors right.

## UMP Endpoint Discovery

A MIDI 2.0 device must answer UMP Endpoint Discovery. Hosts send it when the device connects, and use the answers for its name, identity, topology and protocol.

- Answer **Endpoint Discovery** with the notifications it asks for: **Endpoint Info**, **Device Identity** (your SysEx ID, family, model and version), **Endpoint Name**, **Product Instance ID** and **Stream Configuration**. Each requested item gets its own reply.
- **Product Instance ID must be unique per unit**, like a serial number. Hosts use it to recognize the same device on any port or transport. Don't hard-code one value for every unit.
- Answer **Function Block Discovery** with **Function Block Info** and **Function Block Name** for each block. Name every block, and keep names short, because hosts add them to port names.
- If your blocks never change, say so (the static function blocks flag). If they do change, for example when the customer picks a different mode, send updated Function Block Info and Name notifications so hosts update right away.
- Answer **Stream Configuration Request** and switch protocol when asked. Support both the MIDI 2.0 protocol and MIDI 1.0 protocol in UMP.
- Use UMP Endpoint Discovery and Stream Configuration for protocol negotiation. The older MIDI-CI protocol negotiation messages are deprecated, and some hosts (Windows, for one) don't implement them.
- **Don't send JR (jitter reduction) timestamps unless the host turned them on** through Stream Configuration. Desktop hosts don't currently use them.
- **Don't wait for discovery before working.** Some hosts are slow to ask, and some MIDI 1.0 hosts never do. Send and receive normally from the start.

## MIDI-CI

- MIDI-CI runs over SysEx: SysEx7 UMPs on a UMP transport, plain SysEx on MIDI 1.0.
- Generate a random MUID as the spec describes, and handle a MUID collision by picking a new one.
- Implement only the Profiles and Property Exchange resources the device really supports. Don't answer an inquiry with capabilities you don't have.
- Manufacturer-defined Profiles need your own SysEx ID. `0x7C` doesn't allow them.

## Sending UMPs

- Send whole UMPs. Never split one packet across two USB transfers or two network datagrams.
- Use the MIDI Association's rules for scaling values between MIDI 1.0 and MIDI 2.0 resolution ("MIDI 2.0 Bit Scaling and Resolution"). Don't invent your own scaling.
- A SysEx7 UMP carries at most six data bytes. A bulk dump is a long series of them, so the receiving buffer and the timeout logic must be sized for that.

## Firmware updates

- Many devices reboot into a bootloader to update. When that happens, the device disappears from the host and comes back later as a new arrival, sometimes several seconds later. Make the updater app wait for the MIDI port to appear again (using the OS's port notifications; see the main skill), and show "waiting for the device" rather than failing.
- If the bootloader uses a different USB PID or descriptor set, make sure it's still class compliant, or the update needs a driver.
- Sign firmware images and verify the signature in the bootloader, so a corrupt or tampered update can't brick the device. See [code-signing.md](code-signing.md).

## Bluetooth LE and network

- Bluetooth LE MIDI 1.0 is a finished MIDI Association specification. Follow its packet and timestamp format exactly; desktop and mobile hosts are strict about it. Bluetooth LE MIDI 2.0 isn't final, so mark support for it as provisional.
- For network MIDI, prefer Network MIDI 2.0 (UDP), which carries UMP and is supported by Windows MIDI Services and macOS 26.4 and later. Add RTP-MIDI only if you need older hosts.
- A device that advertises itself on the network (mDNS) needs a unique, stable instance name per unit, for the same reason as the USB serial number.

## Libraries and tools

These are from the MIDI Association's [midi2-dev](https://github.com/midi2-dev) organization. Check each one's license before you copy code.

- [tusb_ump](https://github.com/midi2-dev/tusb_ump): a USB MIDI 2.0 device driver for TinyUSB, with USB MIDI 1.0 fallback.
- [AM_MIDI2.0Lib](https://github.com/midi2-dev/AM_MIDI2.0Lib): a C++ MIDI 2.0 library suitable for embedded use.
- [ni-midi2](https://github.com/midi2-dev/ni-midi2): a C++17 library for UMP 1.1 and MIDI-CI 1.2.
- [MIDI 2.0 Workbench](https://github.com/midi2-dev/MIDI2.0Workbench): a test tool that acts as the other end of UMP Endpoint Discovery and MIDI-CI.
- On Linux-based hardware, the kernel's `f_midi2` USB gadget function (kernel 6.6 and later) handles the USB MIDI 2.0 device side and can answer UMP stream messages for you.

## Testing

Test the device on all three desktop operating systems before calling it done, plus iOS or Android if customers will use those.

- **Windows**: the `midi` console (`midi enum endpoints`, `midi endpoint properties <id> --verbose`) shows the endpoint name, Product Instance ID, function blocks and group terminal blocks the host received. Also check the MIDI 1.0 port names WinMM apps will see.
- **macOS**: Audio MIDI Setup's MIDI Studio window, and on macOS 15 and later, an app using `MIDIUMPEndpointManager`.
- **Linux**: `aconnect -l` should show one port per active group, named from your function blocks.
- Test plugging into different USB ports and through a hub. The device should keep its identity.
- Test with the host asking for MIDI 1.0 protocol and for MIDI 2.0 protocol.
