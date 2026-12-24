# Status fitur

Lima status dipakai di seluruh proyek, dengan arti yang tetap:

| Status | Arti |
|---|---|
| **tested** | Terbukti jalan lewat test otomatis atau uji nyata. Kolom bukti menyebut yang mana dan di mana. |
| **implemented** | Kodenya ada dan terkompilasi, tetapi belum dijalankan di tempat seharusnya (iPhone fisik). |
| **experimental** | Jalan sebagian, atau hasilnya belum pasti. |
| **blocked** | Tidak bisa dikerjakan sekarang karena hal di luar kode proyek ini, atau jauh di luar jangkauannya. |
| **not implemented** | Belum dibuat. |

Daftar yang sama tampil di aplikasi (System > Feature status, `kit/Sources/PhoneDuoKit/Features.swift`). Test
`StoreTests` gagal kalau tabel di bawah dan daftar itu berbeda.

**Belum ada satu pun yang dijalankan di iPhone fisik.** Semua uji boot dilakukan di Linux (qemu-user, tanpa layar).

Aplikasi terkompilasi dengan Xcode 26.6 di GitHub Actions ("Build iOS app") dan terkemas menjadi IPA. Test engine
di Mac ("Engine on a Mac") belum pernah jalan: per 24 Desember 2026 GitHub kekurangan runner macOS arm64.

## Engine

| Id | Fitur | Status | Bukti dan batasnya |
|---|---|---|---|
| `cpu` | Emulasi CPU ARM64, JIT, MMU | tested | Test otomatis di Linux arm64, native dan lewat qemu. Menjalankan sistem restore iOS 26.1 di sana. |
| `gxf` | Guarded execution (GXF, SPRR) | tested | Test otomatis, dan SPTM serta TXM Apple berjalan di atasnya. Sebagian perilaku disimpulkan dari SPTM, bukan dari dokumentasi. `GXF_ABORT` belum ada. |
| `smp` | Lebih dari satu CPU | experimental | Lihat [CPU kedua](#cpu-kedua). |
| `sep` | Secure Enclave | not implemented | Hanya mailbox yang menjawab empat permintaan iBoot saat boot. sepOS papan virtual tidak terenkripsi dan kode awalnya berjalan di engine, tetapi bagian boot ROM dan perangkatnya belum ada. Lihat [Uji pemasangan](#uji-pemasangan). |
| `network` | Jaringan | implemented | Kartu virtio dan NAT dari Henge. Belum terlihat dipakai iOS. |

## Firmware

| Id | Fitur | Status | Bukti dan batasnya |
|---|---|---|---|
| `restore-boot` | Menjalankan sistem restore iOS 26.1 | tested | Firmware Apple yang tidak diubah dan ditandatangani Apple mencapai kernel, launchd, dan layanan restore, di Linux. Lihat [Uji boot](#uji-boot). |
| `install` | Memasang iOS ke disk virtual | not implemented | Baru dicoba di Linux: restore Apple mulai, menemukan disk, lalu berhenti saat memuat sistem Secure Enclave. Belum ada yang tertulis ke disk. Lihat [Uji pemasangan](#uji-pemasangan). |
| `home-screen` | iOS dengan Home Screen | blocked | Sistem yang ditandatangani Apple untuk papan virtual tidak berisi Home Screen, dan iOS dari iPhone asli tidak ditandatangani untuk papan itu. Lihat [Mengapa belum ada Home Screen](FIRMWARE.md#mengapa-belum-ada-home-screen). |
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
| `touch` | Sentuhan dan keyboard | experimental | Touchscreen multitouch virtual (digitizer langsung, protokol B) kini ada dan diuji di tingkat perangkat; belum ada UI guest yang memakainya. Mati kecuali `HV_TOUCH` diset. Kernel juga menemukan keyboard dan trackpad USB Henge. Lihat [ARCHITECTURE.md](ARCHITECTURE.md). |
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

## Uji pemasangan

24 Desember 2026, di Linux, satu CPU, 4 GB, disk kosong 16 GB, firmware cloudOS 26.1 yang tidak diubah. Alat restore di
`third_party/` dibangun dengan `port/linux/build_restore.sh` dan disambungkan ke `boot_probe --usb-socket`.

1. Apple menandatangani tiketnya, dan semua komponen terkirim. Dari kernel dimulai sampai `restored_external` muncul di
   USB butuh hampir lima menit di emulasi ini.
2. `restored_external` menerima perintah restore: pemeriksaan kecocokan, waktu, tiket, dan penyimpanan selesai dengan hasil 0.
3. Di langkah `load_sep_os`, `seputil` menyerahkan sepOS ke Secure Enclave. Tidak ada yang menjawab, dan kernel panic:
   `SEP Boot Failure: status check 1 failed`. Disk masih kosong.

Jadi langkah berikutnya Secure Enclave virtual. sepOS untuk `vresearch101` adalah kode arm64 yang tidak terenkripsi, tidak
seperti milik iPhone Duo. Dijalankan langsung di engine, ia sampai menyalakan MMU-nya sendiri, lalu berhenti karena
argumen dari boot ROM SEP belum ada. Yang belum dibuat: argumen itu, perangkat kriptonya, dan mailbox ke kernel.

## CPU kedua

Dengan lebih dari satu CPU, kernel sempat selalu panic (`cpu 1 failed to boot for the first time`). Penyebabnya: SPTM
memakai register SIMD pada CPU yang baru menyala sementara akses FP-nya masih tertutup. Setelah diperbaiki:

| CPU | Memori | Lama | Hasil |
|---|---|---|---|
| 2 | 2 GB | 200 detik | Semua CPU menyala, `launchd` dan `driverkitd` berjalan, tidak ada panic |
| 4 | 3 GB | 260 detik | Sama |

Masing-masing baru sekali, dan layanan restore belum dipastikan muncul seperti pada satu CPU. Karena itu statusnya tetap
experimental, dan iPhone virtual baru dibuat dengan satu CPU.
