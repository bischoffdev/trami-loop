# Code signing

Sign every binary you ship, and sign the installer that delivers them. On Windows and macOS this decides whether customers can run your software at all without scary warnings or a trip through security settings. Both have tightened their rules in the last couple of years.

Signing is the developer's job: it needs an identity check, a certificate or account, and sometimes money. Tell them early. Then set up the build so signing is a step that runs every release, not something done by hand at the end. Do not release software which requires turning off OS security features to use.

## What to sign

- Every executable and library you build: `.exe`, `.dll`, `.dylib`, plug-in binaries (`.vst3`, `.clap`, `.component`, `.aaxplugin` contents), helper tools, command-line tools.
- The installer or package: `.msi`, `.msix`, setup `.exe`, `.pkg`, `.dmg`.
- Firmware update images, when the device's bootloader can check a signature. A signed image stops a corrupt or tampered update from bricking a customer's device.
- Sign inner binaries first, then the bundle or installer that contains them. Signing an outer package doesn't sign what's inside it.

## Windows

Unsigned or unknown software gets a Microsoft Defender SmartScreen warning, and on PCs with Smart App Control turned on it's blocked. Plug-in hosts and security software increasingly check signatures too.

- **Sign with SHA-256 and a timestamp**, so the signature stays valid after the certificate expires: `signtool sign /fd SHA256 /tr <timestamp-url> /td SHA256 ...`.
- **Sign plug-in DLLs and every other DLL you build**, not only the main `.exe`.
- **Reputation builds over time.** A new certificate can still show SmartScreen warnings for a while. Keep using the same signing identity so the reputation carries over.

Options, cheapest first:

| Option | Cost | Who it's for |
| --- | --- | --- |
| [SignPath Foundation](https://signpath.org) | Free | Open-source projects that meet its rules: an OSI-approved license with no commercial dual license, no closed-source parts, already released, actively maintained. The certificate is in SignPath Foundation's name, not yours |
| Certum Open Source code signing | Low yearly fee | Individuals working on public, non-commercial open-source projects. The certificate is in your name |
| [Azure Artifact Signing](https://azure.microsoft.com/pricing/details/artifact-signing/) (formerly Trusted Signing) | From US$9.99 a month | Organizations in many countries, and individual developers in the United States and Canada. No hardware token, and it works from CI |
| A standard code-signing certificate from a certificate authority | Usually US$100 to several hundred a year | Anyone. The private key must live on a hardware token or a cloud key service, which makes CI signing harder |

- Packages published through the Microsoft Store are signed by the Store.
- Kernel drivers need Microsoft's driver signing, which needs an extended validation certificate and a Partner Center account. That's one more reason not to write a MIDI driver. See the main skill.

## macOS

Since macOS 15 (Sequoia), a customer can't Control-click to open software that isn't signed and notarized. They have to go into System Settings and approve it, and most won't. Apple silicon Macs won't run unsigned native code at all.

- **Join the Apple Developer Program** (US$99 a year; Apple offers fee waivers to some nonprofits, schools and government organizations). This gives you Developer ID certificates.
- **Developer ID Application** signs apps, plug-in bundles (`.component`, `.vst3`, `.clap`, `.appex` inside an app) and command-line tools. **Developer ID Installer** signs `.pkg` installers (`productsign`).
- **Turn on the Hardened Runtime** (`codesign --options runtime`) and add only the entitlements you need. Common ones for MIDI and audio: `com.apple.security.device.audio-input` for microphone or audio input, `com.apple.security.device.bluetooth` for Bluetooth in a sandboxed app, `com.apple.security.network.client` and `.server` for network MIDI in a sandboxed app. A plug-in host also needs `com.apple.security.cs.disable-library-validation` so it can load plug-ins signed by other developers.
- **Notarize** the signed `.pkg`, `.dmg` or `.zip` with `xcrun notarytool submit --wait`, then **staple** the ticket with `xcrun stapler staple` so it works offline.
- Don't distribute with ad-hoc signatures (`codesign -s -`). They're for local testing only.
- Mac App Store apps are signed through the App Store and must be sandboxed. Core MIDI works in the sandbox.

## Linux

There's no single gatekeeper, but customers and distributions still expect signed releases.

- Publish through distribution packages, Flatpak or Snap where you can. Their build and store systems sign for you.
- If you run your own `apt` or `rpm` repository, sign the repository metadata and packages with a GPG key, and publish the public key.
- For plain downloads, publish SHA-256 checksums and a detached signature.
- On PCs with Secure Boot, kernel modules must be signed with a key the firmware trusts. Another reason not to write a MIDI driver.

## In CI

- Keep signing keys out of the repository. Use the CI system's secret store, a cloud signing service, or a hardware-backed key.
- Run signing only on release builds from trusted branches, never on builds of pull requests from forks.
- After signing, verify: `signtool verify /pa /v` on Windows, `codesign --verify --deep --strict --verbose=2` and `spctl --assess --verbose` on macOS. A build that signs but doesn't verify will eventually ship something broken.
