# Licenses, IDs and permissions

Read this before you pick an SDK or plug-in format, before firmware sends its first SysEx message, and before anything ships. Most of these are things only the developer can do. Your job is to tell them what's needed, early, and not to write code that quietly assumes they've done it.

## You can't accept an agreement for the developer

Some SDKs require the developer to read and accept terms, or sign an agreement, before they build with them. That's true even when the source sits in a public repository. Don't download such an SDK and build against it as if the question were settled. Ask the developer to confirm, and record their answer in the project (a short note in the README or a `LICENSES` folder is enough).

When in doubt, read the license file in the SDK and the vendor's licensing page. Terms change. Steinberg changed both VST3 and ASIO in 2025, for example, so anything you remember from before then may be wrong.

## Plug-in and audio SDKs

Check the vendor's current page before relying on this table. It was accurate in late 2026.

| Technology | License | What the developer has to do | Names and logos |
| --- | --- | --- | --- |
| **VST 3** (SDK 3.8 and later) | MIT | Nothing to sign. Keep the copyright and license text | Using "VST" or the VST logo is optional. If used, follow Steinberg's VST usage guidelines, including the ® on first use |
| **VST 2** | Discontinued | Steinberg no longer licenses it to new developers. Don't start a VST 2 plug-in or host. Don't use unofficial, reverse-engineered VST 2 headers | Don't claim VST 2 support without a license |
| **ASIO** | GPLv3, or Steinberg's proprietary ASIO license | If the app isn't GPLv3-compatible, the developer must sign Steinberg's proprietary ASIO license. Building closed-source software against the GPLv3 SDK isn't allowed | Follow Steinberg's ASIO trademark rules |
| **CLAP** | MIT | Nothing to sign | Check the CLAP project for any logo rules |
| **Audio Units** (AUv2, using Apple's modern [AudioUnitSDK](https://github.com/apple/AudioUnitSDK)) | Apache 2.0 | Nothing to sign for the SDK itself. AUv3 comes with Xcode and Apple's SDK terms | Apple's trademark rules apply to Apple names and logos |
| **AAX** | Avid's AAX SDK agreement (some parts dual-licensed GPLv3) | Create an Avid developer account and accept the AAX SDK agreement, even if you got AAX through another framework. AAX plug-ins must be signed with PACE tools, issued to the publisher, before commercial Pro Tools will load them | Follow Avid's terms |
| **LV2** | ISC | Nothing to sign | None |
| **JUCE** | AGPLv3, or JUCE's commercial licenses (which include a free tier with limits) | A closed-source product needs a commercial JUCE license. Check the current tiers | Follow JUCE's terms for splash screens and attribution |

Things that catch people out:

- **A framework doesn't give you its back ends' licenses.** JUCE, iPlug2 and similar frameworks can build VST3, AU, AAX and CLAP, but the developer still needs whatever each format needs, such as the Avid agreement and PACE signing for AAX.
- **GPL spreads.** GPLv3 code (ASIO under GPL, AAX's GPL parts, JUCE under AGPLv3) means the whole product must be GPL-compatible. Point this out before the developer is deep into a closed-source build.
- **Trademarks are separate from code licenses.** An MIT license on the code says nothing about using a product name or logo. Each brand has its own rules.

## Windows MIDI Services

- Windows MIDI Services is open source under the MIT license at [github.com/microsoft/MIDI](https://github.com/microsoft/MIDI). Its docs are at [aka.ms/midi](https://aka.ms/midi).
- Apps should use the API that comes with Windows (`Windows.Devices.Midi2`). The older preview package `Microsoft.Windows.Devices.Midi2` was only for testing against previews and was never supported for redistribution. Don't ship it.
- Don't ship a copy of the service, transports or drivers with your product. They're part of Windows.

## SysEx (manufacturer) IDs

MIDI 1.0 never required a SysEx ID unless you sent your own SysEx. MIDI 2.0 does, because these all carry one:

- MIDI-CI Discovery (manufacturer, family and model)
- MIDI-CI manufacturer-defined Profiles
- The Property Exchange `DeviceInfo` resource
- The UMP Device Identity Notification
- UMP System Exclusive 8 and Mixed Data Set messages
- Any SysEx message with your own data format

So any device or app that takes part in MIDI-CI or UMP Endpoint Discovery, or has its own SysEx, needs an ID. The MIDI Association's rules, as of its October 2025 policy ([midi.org](https://midi.org/new-midi-association-sysex-id-policies-as-of-oct-15-2025)):

| ID | Cost | Can it be released to the public? | What it can be used for |
| --- | --- | --- | --- |
| **`0x7D`** (non-commercial) | Free | **No.** Research, school projects, one-off art pieces, prototypes that never ship | Anything, as long as it stays private |
| **`0x7C`** (limited non-commercial) | Free | **Yes, if the product makes no money**, directly or indirectly. A free open-source DIY synth or a free MIDI monitor qualifies | Only UMP Endpoint Discovery, MIDI-CI Discovery (and the standard Profiles, standard Property Exchange resources and Process Inquiry it enables), and the Property Exchange `DeviceInfo` resource. **Not** for manufacturer-defined Profiles, SysEx8, Mixed Data Set, or SysEx with your own data format |
| **Your own ID** | One-time fee as a SysEx ID holder, or included with MIDI Association corporate membership | Yes | Everything. IDs are now owned permanently, with no renewal fee |

What to do:

- **During development**, `0x7D` is fine. Put it in one constant so it's easy to change, and add a release check (a build flag or a test) that fails if `0x7D` is still there.
- **For a free, non-commercial release** that only uses discovery and standard MIDI-CI features, `0x7C` is fine.
- **For anything sold, anything that makes money in any way, or anything with its own SysEx, manufacturer Profiles, SysEx8 or Mixed Data Set**, the developer needs their own ID from the MIDI Association.
- **Never use another company's ID**, including one from a sample, a tutorial or a chip vendor's demo. It makes the device misidentify itself to every host and every MIDI-CI peer.

## USB vendor and product IDs

- A USB device needs a vendor ID (VID) and product ID (PID) that the developer has the right to use. Options: buy a VID from the USB-IF, get a PID from the chip vendor's program (several microcontroller makers offer these), or, for open-source hardware, get a PID from a community allocator such as [pid.codes](https://pid.codes).
- **Don't ship the VID/PID from a USB stack's examples**, and don't copy another product's. Hosts use VID/PID to tell products apart. A borrowed one can get the wrong driver, the wrong settings or the wrong name loaded for the customer.
- The USB logos need USB-IF compliance testing. Being class compliant doesn't grant them.

## Bluetooth

- Shipping a product that uses Bluetooth requires Bluetooth SIG qualification and a declaration, which cost money. Using a pre-qualified module helps but usually doesn't remove the need for the product listing. The developer should check with the SIG or their module vendor.
- Bluetooth LE MIDI 1.0 is a MIDI Association specification. Bluetooth LE MIDI 2.0 isn't final yet, so treat any support for it as provisional.

## MIDI specifications and logos

- MIDI specifications are free from [midi.org](https://midi.org/specs) with a free account. Read the spec rather than trusting memory, yours or the developer's.
- The MIDI and MIDI 2.0 logos are trademarks. Using the MIDI 2.0 logo marks on a product or its packaging needs permission from the MIDI Association. Don't add them to a UI, website or box without it.
- The MIDI Association runs tools and libraries at [midi2.dev](https://midi2.dev) and the [midi2-dev GitHub organization](https://github.com/midi2-dev). Each repository has its own license. Check it before you copy code.
