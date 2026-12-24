# Licensing

iPhone Duo is a fork of [Henge](https://github.com/Leviidev/Henge) and keeps its licence,
GPL-2.0-or-later ([LICENSE](../LICENSE)). The app is a combined GPL work, with code from
Henge and Husk compiled into it, so it cannot go on the App Store.

| Code | Licence | Where |
| --- | --- | --- |
| Henge, by Leviidev and contributors, with this fork's changes | GPL-2.0-or-later | `core/`, `devices/`, `host/`, `ios/`, `tests/`, `tools/` |
| Written for this fork | GPL-2.0-or-later | `kit/`, `port/`, `core/gxf.*`, `devices/vphone.*`, `host/klog.*`, `tools/boot_probe.c`, the app's screens |
| Code from Husk | GPL-2.0-or-later | `ios/PhoneDuo/JIT/`, `HengeLog.swift`, `Native/henge-ios-jit.*`, `henge-brk.S`, `HengeJITHelper/` |
| QEMU's vmapple AES device, as a reference | GPL-2.0-or-later | `devices/aes.c` |
| QEMU's `tcg-apple-jit.h` | LGPL-2.1-or-later | `ios/PhoneDuo/Native/` |
| usbmuxd | GPL-2.0 or GPL-3.0 | `third_party/usbmuxd` |
| idevicerestore | LGPL (see below) | `third_party/idevicerestore` |
| libimobiledevice, libplist | LGPL-2.1, with GPL-2.0 for their tools | `third_party/` |
| libimobiledevice-glue, libirecovery, libtatsu, libusbmuxd | LGPL-2.1 | `third_party/` |
| libzip | BSD | `third_party/libzip` |
| Mbed TLS | Apache-2.0 or GPL-2.0-or-later | `third_party/mbedtls` |
| StikJIT (as Husk vendors it; `ci/` has a patch and a script for a build of one's own) | MPL-2.0 | `ios/PhoneDuo/Resources/legal/` |
| Code ported from JacobSalih/iDream (GPL-2.0), itself an aggregation of the community forks of this repository; per-file provenance is in the commit message | GPL-2.0 | `devices/serial.*` |
| idevice | MIT | `ios/PhoneDuo/Resources/legal/` |
| Pairing library's Rust crates | Listed per crate | `ios/PhoneDuo/Resources/legal/LICENSES-rppairing-crates.txt` |
| libslirp, pcre2 | BSD | Prebuilt from Husk |
| glib, libintl | LGPL-2.1-or-later | Prebuilt from Husk |

idevicerestore's `COPYING` file is LGPL-3.0, while its source headers say LGPL-2.1
or later. If the `COPYING` file governs, the combined binary is GPL-3.0, which
GPL-2.0-or-later allows.

The restore stack in `third_party/` (usbmuxd, idevicerestore, libimobiledevice and the rest) is
kept in the repository for the work still to be done, and is not compiled into the app now.

## Not covered

**iOS and every part of Apple's firmware** are Apple's. None of the licences above apply to them, and
none of it is in this repository or in the app: the app fetches it from Apple's servers, on the device,
when you ask for it. `ios/scripts/package_ipa.sh` refuses to package an app that has any in it.

iPhone, iPhone Duo and iOS are trademarks of Apple Inc. This project is independent of Apple.
