# Path A: native virtual camera (CoreMediaIO Camera Extension)

Status: **blocked** for this fork without a paid Apple Developer Program
membership. Path B (`apps/camera-receiver-macos` plus OBS Virtual Camera) is
the supported route.

## Why it is blocked

- A camera extension is a system extension. The host app must carry
  `com.apple.developer.system-extension.install`, and activation checks that
  "the entitlements in the code signature match the entitlements granted to
  your development team"
  ([Installing system extensions and drivers](https://developer.apple.com/documentation/systemextensions/installing-system-extensions-and-drivers)).
- Apple's capability table for macOS lists **System Extension** as available
  to ADP and Developer ID, and **not** to the free "Apple Developer" tier,
  which is what Xcode's Personal Team uses
  ([Supported capabilities (macOS)](https://developer.apple.com/help/account/reference/supported-capabilities-macos);
  Apple DTS confirms the Personal Team mapping in
  [forum thread 825136](https://developer.apple.com/forums/thread/825136)).
- Ad hoc signing cannot claim the entitlement either: it is restricted and
  must be authorised by a provisioning profile.
- `systemextensionsctl developer on` does not help. It only skips the
  /Applications location and version checks, and the tool itself refuses to
  run while SIP is enabled
  ([Debugging and testing system extensions](https://developer.apple.com/documentation/driverkit/debugging-and-testing-system-extensions)).
- Legacy DAL plug-ins (no extension needed) stopped working in macOS 14.1
  ([Apple Support 108387](https://support.apple.com/108387)).

## What was checked on Max's Mac (2026-12-16)

- Signing identity: one "Apple Development" identity (free Personal Team
  6G8VBYGM5V).
- Provisioning profiles: three iOS team profiles, none for macOS, none with
  the system-extension entitlement, all expired 2026-12-15.
- SIP: enabled.

A full Xcode build with the System Extension capability was **not** run here,
because it needs an Xcode project and an interactive Apple ID session. To
confirm in two minutes: in Xcode, create a macOS App, set the team to the
Personal Team, Signing & Capabilities, `+ Capability`, System Extension.
Expected result: Xcode reports that the Personal Team does not support it.

## Options

1. **Keep Path B** (recommended). Already works without signing; the cost is
   running `monitoros-camera` and OBS.
2. **Pay for the Apple Developer Program** (USD 99 per year). Then a camera
   extension signed with Apple Development works on this Mac with SIP on.
   Effort: an Xcode project with an app plus extension target, roughly a day.
3. **Disable SIP** (and possibly AMFI) to load an unentitled extension.
   Apple calls this unsupported. It removes protections against modifying
   system files and loading unsigned code for the whole Mac, not just this
   camera. Not done and not documented step by step here; only an option if
   Max explicitly chooses it after weighing that cost.
