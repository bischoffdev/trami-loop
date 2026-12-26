# Linux

Use the **ALSA sequencer API** in alsa-lib, with your client set to UMP MIDI 2.0. The Linux kernel has supported UMP and USB MIDI 2.0 since 6.5, and alsa-lib since 1.2.10. The kernel's own guide is the authority: [MIDI 2.0 on Linux](https://docs.kernel.org/sound/designs/midi-2.0.html).

## Which interface

| Interface | Use it for |
| --- | --- |
| **ALSA sequencer** (`snd_seq_*`) | Almost every app. Multi-client, routable, and it converts between MIDI 1.0 and UMP clients for you. This is what desktop MIDI apps and PipeWire's MIDI bridge use |
| **ALSA UMP rawmidi** (`/dev/snd/umpC*D*`, `snd_ump_*`) | Single-purpose tools that need the raw device, such as a firmware updater. Opening it is effectively exclusive, so don't use it in a general-purpose app |
| **PipeWire** | Since PipeWire 1.4, UMP is its native MIDI format. Apps written against the ALSA sequencer keep working under PipeWire, so you usually don't need its own API for MIDI |
| **JACK MIDI** | MIDI 1.0 bytes only. Fine for existing JACK apps; don't pick it for new MIDI 2.0 work |

## Using UMP with the sequencer

- Declare your client's MIDI version right after opening: `snd_seq_set_client_midi_version(seq, SND_SEQ_CLIENT_UMP_MIDI_2_0)` (or `SND_SEQ_CLIENT_UMP_MIDI_1_0` for MIDI 1.0 protocol in UMP). Then read and write `snd_seq_ump_event_t` with `snd_seq_ump_event_input` and `snd_seq_ump_event_output`.
- A USB MIDI 2.0 device shows up as a sequencer client with port 0 for the whole endpoint and one port per active group (port 1 is group 1). Connect to the group port for MIDI 1.0-style use, or to port 0 for the whole stream.
- `snd_seq_get_ump_endpoint_info` and `snd_seq_get_ump_block_info` return the endpoint's name, Product Instance ID and function blocks for UMP clients.
- To publish your app as a MIDI 2.0 endpoint with function blocks, use `snd_seq_create_ump_endpoint` and `snd_seq_create_ump_block`.
- Don't write your own MIDI 1.0 to UMP conversion between sequencer clients. The sequencer does it.

## Finding clients and ports

- **Don't poll** `/proc/asound`, `/dev/snd` or the client list. Subscribe to the **System Announce** port (`SND_SEQ_CLIENT_SYSTEM`, port `SND_SEQ_PORT_SYSTEM_ANNOUNCE`, which is client 0, port 1) and handle `SND_SEQ_EVENT_CLIENT_START`, `CLIENT_EXIT`, `CLIENT_CHANGE`, `PORT_START`, `PORT_EXIT` and `PORT_CHANGE`.
- If you use rawmidi directly, watch udev for the `sound` subsystem rather than polling device nodes. Wait for the MIDI device node, not the USB device.
- Function block information on a UMP endpoint can change while it's running. Re-read it when you get a `CLIENT_CHANGE` or `PORT_CHANGE`.

## Identifying devices: never by client number or name

- **Client and port numbers are handed out when the device appears** and change between boots and plug-ins. Names can repeat (two of the same keyboard) and can change.
- For hardware, get the card number with `snd_seq_client_info_get_card`, then read the card's udev properties (`ID_VENDOR_ID`, `ID_MODEL_ID`, `ID_SERIAL_SHORT`, and `ID_PATH` for the physical port) from `/sys/class/sound/cardN`. VID, PID and serial identify one unit. For MIDI 2.0 devices, the UMP Product Instance ID does too.
- For software clients, the client name plus port name is usually all you have. Treat a match as a guess and let the customer confirm it.
- Save the identity plus the group. Resolve it to a client and port each time you connect.

## Built-in features

- **USB MIDI 1.0 and 2.0** class support is in `snd-usb-audio` (kernel option `CONFIG_SND_USB_AUDIO_MIDI_V2` for MIDI 2.0). Most distributions turn it on.
- **App-to-app MIDI**: create sequencer ports in your app. Customers connect them with `aconnect` or a patchbay app. `snd-virmidi` gives virtual rawmidi devices; `snd-seq-dummy` provides the "Midi Through" client.
- **Bluetooth LE MIDI 1.0**: BlueZ can expose BLE MIDI devices as sequencer ports when built with its MIDI support. Whether that's on depends on the distribution.
- **Network MIDI (RTP-MIDI or Network MIDI 2.0)** isn't in the kernel or alsa-lib. It needs a user-space package. Say so plainly rather than implying Linux has it built in, and don't write your own unless that's the product.
- **A Linux-based MIDI 2.0 device**: the USB gadget function `f_midi2` (kernel 6.6 and later) makes a Linux board appear to a host as a USB MIDI 2.0 device. See [firmware.md](firmware.md).

## Drivers

Don't write a kernel MIDI driver for hardware that can be class compliant. Out-of-tree modules break with kernel updates, and on PCs with Secure Boot they must be signed with a key the firmware trusts.

## Testing

- `aconnect -l` lists sequencer clients and ports. `aseqdump` shows events arriving on a port.
- `cat /proc/asound/cards` and `amidi -l` list cards and raw devices.
- The MIDI Association's [MIDI 2.0 Workbench](https://github.com/midi2-dev/MIDI2.0Workbench) can act as a MIDI 2.0 peer.
- Test on at least one distribution running PipeWire and, if you claim support, one running plain ALSA or JACK.
