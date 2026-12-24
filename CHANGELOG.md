# Changelog

Changes in this fork. Henge's own history up to `86c81d0` is in
[its changelog](https://github.com/Leviidev/Henge/blob/main/CHANGELOG.md).

## 0.1.0 (unreleased)

The first version of iPhone Duo, forked from Henge.

- The guest is Apple's virtual iPhone instead of a virtual Mac. Its iOS 26.1 restore system reaches the restore service
  on Linux; it has not been run on a physical iPhone.
- Engine: guarded execution and SPRR, the virtual iPhone's boot registers and Secure Enclave mailbox, starting in a first
  boot stage, floating point for processors started under the SPTM, and a reader of the guest kernel's log.
- PhoneDuoKit: reads IPSWs without downloading them whole, says what can start and why, asks Apple for a ticket, drives
  the boot chain, and keeps firmware versions and virtual iPhones.
- A new app for iPhone only, with the status of every feature in it.
- The engine's tests run on Linux, and so does Apple's restore against the engine (`port/linux/build_restore.sh`). It stops at
  the Secure Enclave.
- The vendored restore tools check TLS certificates, which upstream turns off.
- Engine: a virtual multitouch touchscreen (virtio-input, a direct protocol-B digitizer), tested at the device level;
  off unless HV_TOUCH is set. See docs/ARCHITECTURE.md for the re-audit and the two architectures weighed for an
  interactive iOS-like environment.
- Knows the iPhone it runs on: made for iPhone 13 to 18 and later, refuses those before iPhone 12, and offers 1.5 GB of
  memory, the default on iPhones with 4 GB.
- Removed: macOS as a guest, running Mac apps, sharing, snapshots, external displays, and everything for iPad.
