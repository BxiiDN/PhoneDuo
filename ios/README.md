# The app

iPhone only, iOS 17 or later (the built-in JIT helper needs 26). SwiftUI over the engine in `core/`, `devices/` and
`host/`, and over [PhoneDuoKit](../kit).

| File | What |
|---|---|
| `PhoneDuoApp.swift` | The four tabs |
| `DashboardView.swift` | Dashboard, and the start, pause and turn off buttons |
| `FirmwareView.swift` | Firmware installer and version manager |
| `PhonesView.swift` | Virtual iPhone manager, and one iPhone's boot, shutdown and settings |
| `SystemView.swift` | Storage, performance, GPU, JIT, logs, feature status, about |
| `Library.swift`, `PhoneSession.swift` | What is on the device, and the iPhone that is on |
| `PhoneScreen.swift` | The guest's display: its GPU's layer, or iBoot's framebuffer before that |
| `Native/henge-vm.*` | The bridge from Swift to the engine |
| `JIT/`, `HengeJITHelper/` | JIT on iOS, from Husk through Henge |

## Building

On a Mac with Xcode 26 or later and `xcodegen`. StikJIT, on-device pairing, libslirp and glib come from a built
[Husk](https://github.com/Leviidev/Husk) checkout (`HUSK`, default `~/Documents/Coding/Husk`):

```bash
ios/scripts/fetch_deps.sh
```

```bash
ios/scripts/package_ipa.sh
```

That writes `~/Desktop/PhoneDuo.ipa`; `--trollstore` writes `PhoneDuo.tipa`, without the entitlements TrollStore bans. For a
free personal team, set `HENGE_ENTITLEMENTS=PhoneDuo/PhoneDuo.personal.entitlements`. The workflow
[build-ios.yml](../.github/workflows/build-ios.yml) does all of it on GitHub.

## Good to know

- **JIT**: on iOS 26 and later only an attached debugger can grant executable memory. StikDebug, TrollStore, a jailbreak
  or the built-in helper do it. The app claims one region per launch (`JITBootstrap.jitBytes`).
- **Memory**: `increased-memory-limit` helps. Without it guest RAM comes from a file on free storage.
- **Background**: iOS suspends the app, so a running iPhone is paused when you leave and goes on when you return.
- **Chips**: the guest uses Armv8.5 instructions as they are, so an A14 or newer is needed.
- Names with `henge` or `HENGE_` in the code are Henge's own, kept so that its fixes can be merged.
