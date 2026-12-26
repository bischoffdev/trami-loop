# Windows

Use **Windows MIDI Services** and its API, `Windows.Devices.Midi2`. It's in Windows 11 25H2 and later, it's open source, and it's documented at [aka.ms/midi](https://aka.ms/midi). Agree to and follow any terms published there.

Windows MIDI Services replaced the old MIDI stack. WinMM (`midiIn*`/`midiOut*`) and WinRT MIDI 1.0 (`Windows.Devices.Midi`) still work, and they now go through the same MIDI service, so they get multi-client access and see MIDI 2.0 devices as MIDI 1.0 ports. But they can't do MIDI 2.0, UMP, scheduled sending, virtual devices or MIDI-CI. Keep them only as a fallback.

The documentation is the authority, and it's much more detailed than this file. Read these before writing Windows MIDI code:

- [Moving from WinMM to Windows MIDI Services](https://microsoft.github.io/MIDI/kb/moving-from-winmm-to-wms/): the concepts, and a table mapping each WinMM call to its replacement.
- [Porting a MIDI library or framework](https://aka.ms/MidiLibraryPorting): for cross-platform libraries and anything with a port-based public API. Includes the WinMM habits that are now defects.
- [Best practices](https://microsoft.github.io/MIDI/kb/best-practices/) and [Endpoint arrival and update ordering](https://microsoft.github.io/MIDI/kb/endpoint-arrival-and-update-ordering/).
- Samples in C++, C# and other languages: [aka.ms/midisamples](https://aka.ms/midisamples).

## Support Arm64 and Intel/AMD x64

Windows 11 runs on 64-bit Arm (Qualcomm, NVIDIA, and other) processors as well as 64-bit Intel/AMD x86-64 processors. Supporting only x86-64 processors is not sufficient for broad Windows support. Most major DAWs now support Arm64 through either Arm64 Classic or Arm64EC. Both are "native" Arm64. Arm64EC processes and x64 processors on Arm under emulation cannot load a plugin or other component compiled to Arm64 classic. They can only load x86-64 or Arm64EC components. Classic Arm64 processes cannot load anything except Arm64 Classic components.

If you are developing a plugin or module for Windows, you should support:
- x86-64 as today
- Arm64X. Arm64X combines Arm64EC with Arm64, so you can have a single native Arm binary which will be loaded by apps under emulation, apps built using Arm64EC, and apps built using Arm64 classic.

Windows.Devices.Midi2.dll is shipped as both x86-64 and Arm64X binaries.

## Decide at startup which API to use

You ship one binary, so check at run time, in this order:

1. **Is this Windows 11 25H2 (build 26200) or later?** Read the build with `RtlGetVersion`. `GetVersionEx` lies to processes without a Windows 10 manifest, and a plug-in can't control its host's manifest. Windows 11 24H2 never gets the API.
2. **Does `Windows.Devices.Midi2.MidiApi` resolve?** Wrap the first call in `try`/`catch`.
3. **Is it usable?** Call `MidiApi.EnsureServiceAvailable()`. It returns false if the customer chose Legacy API mode or the service is off.

If any answer is no, fall back to WinMM or WinRT MIDI 1.0 without an error. **Legacy API mode is a supported customer choice, not a failure.** The [detect-midi-services](https://github.com/microsoft/MIDI/tree/main/samples/cpp-winrt/detect-midi-services) sample shows all three steps.

## The model: endpoints, groups and channels

- A device's MIDI stream is one bidirectional **endpoint**. What WinMM called a port is one **group** (0 to 15) in one direction on an endpoint. The address of a message is endpoint + group + channel, and the group is a field inside each UMP, not a separate destination.
- **Open one `MidiEndpointConnection` per endpoint and share it.** Each connection costs a cross-process buffer. Don't open one per group or per port.
- **Create one `MidiSession` per app** (or per open project in a DAW), named after the app. Customers see session names when they check which apps are using a device.
- **Set up your callbacks, listeners and buffers before `Open()`.** Messages start arriving immediately, and the new stack delivers them faster than the old one did.
- To receive only one group, use `MidiGroupEndpointListener` on the WinRT path, or filter on the group nibble yourself if you use the COM extensions. The two receive paths are exclusive per connection. Read the porting article before choosing.
- **Function blocks take precedence over group terminal blocks. Never merge the two lists.** Use the same helper for listing ports and for opening them.
- Show groups and channels as 1 to 16. Store them as 0 to 15. The `MidiGroup` and `MidiChannel` types do the conversion.

## Finding endpoints and ports

- Use **`MidiEndpointDeviceWatcher`**. Hook up `Added`, `Removed`, `Updated` and `EnumerationCompleted`, then call `Start()`. Keep reacting to `Updated` for as long as the app runs, because function blocks and names arrive after the endpoint does and can change any time.
- If your app still thinks in MIDI 1.0 ports, `MidiLegacyPortDeviceWatcher` watches the WinMM port list.
- Use the default filter (`AllStandardEndpoints`). It hides the diagnostic loopbacks, which customers shouldn't see in a normal app.
- **Don't react to the USB or other parent device arriving.** Endpoints are created after the device, and MIDI 1.0 ports after the endpoint. A device rebooting into a bootloader for a firmware update disappears and comes back on that same schedule, which can take several seconds. Show "waiting for the device" rather than an error.

### If you must keep WinMM: get notified, don't poll

Don't loop on `midiInGetNumDevs` / `midiOutGetNumDevs`. Each call now reaches the MIDI service, so a 100 ms polling loop turns into hundreds of cross-process calls a second, forever. Instead, register for the MIDI port device interfaces (declared in `mmdeviceapi.h`):

```cpp
#include <windows.h>
#include <cfgmgr32.h>              // link cfgmgr32.lib
#include <initguid.h>
#include <mmdeviceapi.h>           // DEVINTERFACE_MIDI_INPUT, DEVINTERFACE_MIDI_OUTPUT

DWORD CALLBACK OnMidiPortInterfaceChange(
    HCMNOTIFICATION, PVOID context, CM_NOTIFY_ACTION action,
    PCM_NOTIFY_EVENT_DATA, DWORD)
{
    if (action == CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL ||
        action == CM_NOTIFY_ACTION_DEVICEINTERFACEREMOVAL)
    {
        // Runs on a system thread. Do no WinMM work here, and never unregister from here.
        // Signal your own MIDI thread to rebuild its port list.
        SetEvent(static_cast<HANDLE>(context));
    }
    return ERROR_SUCCESS;
}

HCMNOTIFICATION RegisterForPorts(const GUID& interfaceClass, HANDLE portsChangedEvent)
{
    CM_NOTIFY_FILTER filter{};
    filter.cbSize = sizeof(filter);
    filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
    filter.u.DeviceInterface.ClassGuid = interfaceClass;

    HCMNOTIFICATION registration{};
    if (CM_Register_Notification(&filter, portsChangedEvent, OnMidiPortInterfaceChange, &registration) != CR_SUCCESS)
    {
        return nullptr;
    }
    return registration;   // CM_Unregister_Notification when you're done
}

// Register twice: once with DEVINTERFACE_MIDI_INPUT, once with DEVINTERFACE_MIDI_OUTPUT.
```

When your thread wakes, read the port list once. WinMM caches port numbers in a separate, short asynchronous step, so a just-announced port may not be listed yet: retry a few times with a short wait and a firm limit, rather than looping until it shows up.

## Identifying devices: never by name

Customers can rename endpoints and ports, and choose between legacy WinMM-style names, newer names built from the device's USB jack names, and names they type themselves. Names are for display only.

- **Windows MIDI Services:** store `EndpointDeviceId` plus the group index. For hardware, `MidiParentDeviceInformation` gives the USB VID, PID and serial number, and `MidiEndpointDeviceInformation` gives the UMP Product Instance ID and other in-protocol identity. See [Identifiers](https://microsoft.github.io/MIDI/kb/identifiers/).
- **WinMM:** ask for the port's device interface path, and parse `VID_xxxx` and `PID_xxxx` (case-insensitive) from it for USB devices. Store that, not the name or the port number:

```cpp
ULONG size = 0;
midiInMessage(reinterpret_cast<HMIDIIN>(static_cast<UINT_PTR>(portIndex)), DRV_QUERYDEVICEINTERFACESIZE, reinterpret_cast<DWORD_PTR>(&size), 0);
std::wstring path(size / sizeof(wchar_t), L'\0');
midiInMessage(reinterpret_cast<HMIDIIN>(static_cast<UINT_PTR>(portIndex)), DRV_QUERYDEVICEINTERFACE, reinterpret_cast<DWORD_PTR>(path.data()), size);
// Same calls with midiOutMessage / HMIDIOUT for outputs.
```

- Port numbers aren't stable either. Resolve a saved identity to a port number each time you open.

## Sending

- **Ask each connection for `GetSupportedMaxMidiWordsPerTransmission()`** and split larger sends on message boundaries. Never hard-code it. A rejected send sends nothing, so retrying smaller is safe. Stop at the first failure.
- For SysEx files, use `MidiSystemExclusiveSender` and `MidiSystemExclusiveReceiver`. A SysEx7 UMP carries six data bytes, so a big dump is thousands of packets.
- **Timestamps are absolute** (`MidiClock.Now`, from system boot), not delays. Pass a future timestamp to schedule a message. To convert MIDI 1.0 bytes you already have, use `MidiMessageConverter` with a converter state object so SysEx split across calls stays intact.
- Don't send JR (jitter reduction) timestamps. Windows doesn't use them.

## Threads

- Do MIDI work on a thread you own, initialized as a multithreaded apartment. Don't do it on the UI thread: starting the service can take several seconds.
- A library can't assume its host initialized COM, or that it didn't. Handle a failed apartment init as normal, not as fatal.
- Release every COM and WinRT reference before uninitializing.

## App-to-app MIDI and other built-in features

- **Virtual devices**: an app can appear to other apps as a full MIDI 2.0 device, with its own function blocks and MIDI-CI. Use `MidiVirtualDevice`; see [Virtual device apps](https://microsoft.github.io/MIDI/kb/virtual-device-app/). Don't tell customers to install a third-party virtual MIDI cable driver.
- **Loopbacks**: MIDI 1.0 and MIDI 2.0 loopback endpoints that customers create in MIDI Settings.
- **Network MIDI 2.0, RTP-MIDI, Bluetooth LE MIDI 1.0 and the draft 2.0, a General MIDI synth.** Some of these ship with the Windows MIDI Services tools and runtime rather than in the base OS image, depending on the build. Check [aka.ms/midi](https://aka.ms/midi).
- **Diagnostic loopbacks** are always present when the service runs. They're useful for tests in CI with no hardware: send on A, receive on B.

## Drivers

- Class-compliant USB MIDI 1.0 and MIDI 2.0 devices need no vendor driver. Customers often install one only for multi-client support, which Windows now has, and a vendor driver can take away features of the new stack.
- **Don't write a MIDI driver.** If a device can't be class compliant, talk to the Windows MIDI Services team on GitHub first.

## Settings

- Read and change MIDI settings (endpoint names, loopbacks, network hosts and so on) only through `Windows.Devices.Midi2.ServiceConfig` and the per-transport config types, or the in-box MIDI Settings app, `midi` console and PowerShell module. **Never read or edit the Windows MIDI Services configuration file directly.** Its name, location and format can change in any release. If the API can't do something, file an issue at [github.com/microsoft/MIDI](https://github.com/microsoft/MIDI/issues).

## Testing

- `midi enum endpoints`, `midi endpoint properties <id> --verbose` and `midi enum sessions` in the `midi` console show what your app should see.
- Test with Windows MIDI Services in Full mode and in Legacy API mode (`midi api-mode get` reports which), because customers use both.
- Test Arm64 as well as x64 if you ship both.
