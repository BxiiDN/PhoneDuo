# How it works

A virtual iPhone without a hypervisor. arm64 guest code runs through an arm64-to-arm64 JIT, since iOS
gives apps no hypervisor. The engine is [Henge](https://github.com/Leviidev/Henge)'s, which runs a virtual
Mac; this fork gives it what Apple's virtual iPhone needs. What Apple's firmware asks for is in
[FIRMWARE.md](FIRMWARE.md) (Indonesian), and what works in [STATUS.md](STATUS.md).

## Layout

- `core/`: guest CPU state, the block translator, the software MMU, exceptions, and guarded execution (`gxf.c`).
- `devices/`: the machine's devices: interrupt controller, timers, UART, RTC, config region, AES, PCIe with virtio
  block, network, input and sound, xHCI, the USB device port, the virtual GPU, and what only the virtual iPhone has
  (`vphone.c`).
- `host/`: what runs around the engine: the VM's life (`vm.c`), the JIT region, disk files, networking, sound, the
  host's side of the USB port, and the reader of the guest kernel's log (`klog.c`).
- `kit/`: PhoneDuoKit, in Swift, with no screen: IPSW and Image4 reading, the verdict on what can start, the signing
  request, the boot chain, virtual iPhones and their disks, the list of features. Tested on Linux.
- `ios/`: the app. See [ios/README.md](../ios/README.md).
- `tests/`, `port/linux/`: the engine's tests, on a Mac or on Linux.
- `tools/boot_probe.c`: runs real firmware on the engine without a screen and reports where it got.
- `third_party/`, `host/install.c`: Henge's restore stack, not used by the app yet.

## From Start to the kernel

1. `PhoneSession` gives the bridge (`ios/PhoneDuo/Native/henge-vm.c`) the unpacked iBSS, the disk, and the phone's ECID.
2. `host/vm.c` builds the machine, copies iBSS to its address and starts CPU 0 there, as a boot ROM would.
3. `BootChain` waits for iBSS on the USB port, reads its nonces, asks Apple's signing server for a ticket, and sends
   iBEC and then the rest, in Apple's recovery protocol.
4. iBEC starts the SPTM, which starts the TXM and the kernel. From there the kernel's log is read out of guest memory
   through the guest's own page tables, and `Milestone` says how far it got from lines in it.

## Guarded execution

iOS's page tables belong to the SPTM, which runs in a guarded level (GL1) beside EL1; the TXM runs in GL0. `core/gxf.c`
has GENTER and GEXIT, the registers banked between the levels, and SPRR, which turns the permission bits of a page into
an index into a register that says what each level may do. The TLB is flushed at every switch between levels, since an
entry holds the permissions of the level that made it.

## How the translator works

The guest and host are both arm64, so most guest instructions are copied into a
translated block unchanged. Only these are rewritten:

- loads and stores, which go through the guest MMU (an inline TLB, with a slow
  path for misses and device accesses);
- PC-relative instructions and branches, which get the guest PC filled in;
  same-page branches chain directly to the target block, including conditional
  ones, and cross-page branches check that the page still maps the same code.
  Indirect branches go through a small cache and fall back to the dispatcher,
  and returns go through a per-CPU return table;
- system register access, exceptions, and barriers that touch guest state, which
  call helpers;
- pointer-authentication instructions, which become a strip or a no-op, since the
  host's keys cannot be the guest's;
- any instruction that uses a register the translator reserves for itself; those
  registers are kept in the guest context instead. Guest x6, x7, x15, x18 and
  x28 are kept in the CPU context, so the host's x6, x7 and x15 are free scratch.

Each block has a hot part and a cold part, so the paths rarely taken don't sit
between the ones that are.

Guest and host both use 16 KB pages, so guest RAM maps onto host pages directly.

## Device model

The machine follows the memory map and devices of QEMU's open-source `vmapple`
machine (hw/vmapple in QEMU, GPL-2.0-or-later). That code is the reference for
device behaviour, and `devices/aes.c` takes its command and register layout from
it. Nothing here comes from Virtualization.framework.

## Graphics

Henge replays the command stream of Apple's paravirtual GPU with Metal (`devices/pvg_lite.c`, `devices/pvg_metal.m`),
as it does for macOS. The virtual iPhone's device tree has that GPU too, but iOS has not been seen to draw on it.

## Turning off

PSCI `SYSTEM_OFF` and `SYSTEM_RESET`, a panic, a failure of the engine and the app's own Stop are told apart. See
[guest-shutdown.md](guest-shutdown.md).
