# Status fitur

Lima status dipakai di seluruh proyek, dengan arti yang tetap:

| Status | Arti |
|---|---|
| **tested** | Terbukti jalan lewat test otomatis atau uji nyata. Kolom bukti menyebut yang mana dan di mana. |
| **implemented** | Kodenya ada, tetapi belum dijalankan di tempat seharusnya (iPhone fisik). |
| **experimental** | Jalan sebagian, atau hasilnya belum pasti. |
| **blocked** | Tidak bisa dikerjakan sekarang karena hal di luar kode proyek ini, atau jauh di luar jangkauannya. |
| **not implemented** | Belum dibuat. |

Daftar yang sama tampil di aplikasi (System > Feature status, `kit/Sources/PhoneDuoKit/Features.swift`). Test
`StoreTests` gagal kalau tabel di bawah dan daftar itu berbeda.

**Belum ada satu pun yang dijalankan di iPhone fisik.** Semua uji boot dilakukan di Linux (qemu-user, tanpa layar).

**Aplikasinya belum pernah dikompilasi dengan Xcode.** Workflow "Build iOS app" sudah siap, tetapi per 24 Desember 2026
GitHub belum memberinya runner macOS. Yang sudah diperiksa: kit terkompilasi dan teruji di Linux, engine terkompilasi dan
teruji di Linux, dan layar-layar baru lolos cek tipe terhadap SwiftUI tiruan. Itu mengurangi risiko salah ketik, bukan
pengganti build sungguhan. Hapus paragraf ini setelah build itu hijau.

## Engine

| Id | Fitur | Status | Bukti dan batasnya |
|---|---|---|---|
| `cpu` | Emulasi CPU ARM64, JIT, MMU | tested | Test otomatis di Linux arm64, native dan lewat qemu. Menjalankan sistem restore iOS 26.1 di sana. |
| `gxf` | Guarded execution (GXF, SPRR) | tested | Test otomatis, dan SPTM serta TXM Apple berjalan di atasnya. Sebagian perilaku disimpulkan dari SPTM, bukan dari dokumentasi. `GXF_ABORT` belum ada. |
| `smp` | Lebih dari satu CPU | experimental | Lihat [CPU kedua](#cpu-kedua). |
| `sep` | Secure Enclave | blocked | Hanya mailbox yang menjawab empat permintaan iBoot saat boot. sepOS terenkripsi untuk perangkat aslinya. |
| `network` | Jaringan | implemented | Kartu virtio dan NAT dari Henge. Belum terlihat dipakai iOS. |

## Firmware

| Id | Fitur | Status | Bukti dan batasnya |
|---|---|---|---|
| `restore-boot` | Menjalankan sistem restore iOS 26.1 | tested | Firmware Apple yang tidak diubah dan ditandatangani Apple mencapai kernel, launchd, dan layanan restore, di Linux. Lihat [Uji boot](#uji-boot). |
| `install` | Memasang iOS ke disk virtual | not implemented | Layanan restore muncul di USB, tetapi belum ada yang menjalankan pemasangan sampai selesai. |
| `home-screen` | iOS dengan Home Screen | not implemented | Butuh sistem terpasang, layar yang digambar iOS, dan sentuhan. |
| `duo-firmware` | Menjalankan firmware iPhone Duo asli | blocked | Dibuat untuk chip T8160: interrupt controller, GPU, layar, penyimpanan, dan Secure Enclave-nya tidak ada di sini. Lihat [FIRMWARE.md](FIRMWARE.md). |
| `inspect` | Memeriksa isi IPSW | tested | Test otomatis, dan dicoba pada image resmi untuk iPhone Duo, iPhone virtual, dan Mac. |

## Aplikasi

| Id | Fitur | Status | Bukti dan batasnya |
|---|---|---|---|
| `firmware-installer` | Firmware Installer | implemented | Kode di bawahnya diuji di Linux terhadap server Apple. Layarnya belum dijalankan di iPhone. |
| `firmware-versions` | Firmware Version Manager | implemented | Logika penyimpanan punya test otomatis. |
| `phones` | Virtual iPhone Manager | implemented | Logika penyimpanan punya test otomatis. |
| `power` | Boot dan shutdown | implemented | Urutan boot diuji di Linux. Pause dan stop belum dijalankan di iPhone. Shutdown berarti mesin dihentikan seketika: iOS tidak diminta mati lebih dulu. |
| `storage` | Virtual Storage Manager | implemented | Buat, hapus isi, perbesar, dan ukur punya test otomatis. |
| `performance` | Performance Settings | implemented | Pengaturan engine dari Henge. Pengaruhnya pada iOS sebagai guest belum diukur. |
| `gpu` | GPU Settings dan layar Metal | experimental | GPU paravirtual Henge menggambar macOS. iOS belum terlihat menggambar di atasnya: layarnya hitam. |
| `touch` | Sentuhan dan keyboard ke iOS | not implemented | Kernel menemukan keyboard dan trackpad USB Henge, tetapi iOS butuh layar sentuh, dan itu belum ada. |
| `jit` | JIT Management | implemented | Diambil dari Henge, tempat ia sudah bekerja di iPhone. Belum dijalankan di aplikasi ini. |
| `logs` | System Logs | implemented | Pembaca log kernel diuji, juga pada memori guest nyata. |

## Uji boot

Desember 2026, host Linux x86-64, engine arm64 di bawah qemu-user, tanpa layar. Firmware: cloudOS 26.1 (23B85), papan
`vresearch101ap`, diambil dari server Apple, tiket ditandatangani TSS Apple, tidak ada satu byte pun yang diubah.

Urutan yang tercapai, dibaca dari log dan memori guest:

1. iBSS lalu iBEC, dikirim lewat USB virtual dengan protokol recovery Apple.
2. SPTM (GL1) dan TXM (GL0).
3. Kernel `Darwin 25.1.0 RELEASE_ARM64_VRESEARCH1`, lalu IOKit.
4. `launchd` (pid 1), `xpcproxy`, `driverkitd`.
5. `restored_external` (pid 3), yang memasang perangkat USB "Apple Mobile Device" dan mendengarkan di port 62078.

Itu sistem **restore**: tanpa Home Screen, dan framebuffer-nya tetap hitam. Itu juga firmware **iPhone virtual** milik
Apple, bukan firmware iPhone Duo. Test otomatis tidak mengulang uji ini karena firmware Apple tidak boleh ikut di repo.
Alatnya ada: `tools/boot_probe.c` dan `kit/Sources/phoneduo`.

## CPU kedua

Dengan lebih dari satu CPU, kernel sempat selalu panic (`cpu 1 failed to boot for the first time`). Penyebabnya: SPTM
memakai register SIMD pada CPU yang baru menyala sementara akses FP-nya masih tertutup. Setelah diperbaiki:

| CPU | Memori | Lama | Hasil |
|---|---|---|---|
| 2 | 2 GB | 200 detik | Semua CPU menyala, `launchd` dan `driverkitd` berjalan, tidak ada panic |
| 4 | 3 GB | 260 detik | Sama |

Masing-masing baru sekali, dan layanan restore belum dipastikan muncul seperti pada satu CPU. Karena itu statusnya tetap
experimental, dan iPhone virtual baru dibuat dengan satu CPU.
