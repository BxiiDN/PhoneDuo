# Audit Henge untuk iPhone Duo

Audit terhadap Henge pada commit `86c81d0` (Leviidev/Henge), sebelum kode apa pun diubah, ditambah hasil penelitian
firmware iPhone. Semua angka firmware diukur langsung dari berkas resmi Apple; caranya ada di [FIRMWARE.md](FIRMWARE.md).

## Ringkasan

- Engine Henge (CPU, JIT, MMU, perangkat virtio, USB, GPU paravirtual) bisa dipakai untuk guest iPhone. Yang kurang
  hanya beberapa bagian yang dituntut firmware iPhone, dan itu sudah ditambahkan.
- Firmware **iPhone Duo asli** (`iPhone19,4`, chip T8160) tidak bisa dijalankan. Kernelnya mengharapkan perangkat keras
  yang tidak ada di mesin virtual Henge dan tidak didokumentasikan Apple.
- Apple sendiri membuat iPhone virtual (`vresearch101ap`, di dalam image cloudOS). Mesinnya hampir sama dengan Mac
  virtual yang sudah ditiru Henge, dan server Apple menandatangani firmwarenya. Itulah guest proyek ini.
- Hasil sampai sekarang: sistem restore iOS 26.1 berjalan sampai layanan restore, tanpa mengubah firmware. Belum ada
  Home Screen. Belum diuji di iPhone fisik.

## 1. Arsitektur saat audit

| Bagian | Baris | Isi |
|---|---|---|
| `core/` | 8.042 | Status CPU, penerjemah blok arm64 ke arm64, dispatcher, MMU perangkat lunak, exception, system register |
| `devices/` | 11.638 | Mesin `vmapple`: GICv3, timer, UART, RTC, AES, PCIe, virtio (disk, jaringan, input, suara), xHCI, port USB perangkat, GPU paravirtual yang diputar ulang dengan Metal |
| `host/` | 8.600 | Siklus hidup VM, region JIT, disk, jaringan libslirp, pemasang macOS, berbagi berkas, snapshot |
| `tl/` | 18.630 | Lapisan yang menjalankan aplikasi macOS tanpa kernel macOS |
| `ios/Henge/` | 12.030 | Aplikasi SwiftUI, JIT (StikJIT, TrollStore, jailbreak), pemasang |
| `tests/` | 5.688 | Test tingkat instruksi dan perangkat, hanya bisa dijalankan di Mac |
| `third_party/` | – | idevicerestore, libimobiledevice, usbmuxd, dan pendukungnya |

Cara Henge memasang macOS: ia mengambil boot ROM Mac virtual (`AVPBooter.vmapple2.bin`) dari image macOS 14.6.1,
menyalakan mesin kosong ke mode DFU, lalu menjalankan `idevicerestore` di dalam aplikasi terhadap port USB virtual.
Tiket diminta ke TSS Apple. Setelah terpasang, boot ROM memuat LLB dari disk dan macOS menyala sendiri.

## 2. Komponen yang dipertahankan

| Komponen | Alasan |
|---|---|
| `core/` seluruhnya | Guest iPhone juga arm64 dengan halaman 16 KB. Hanya perlu tambahan GXF/SPRR. |
| `devices/`: GICv3, timer, UART, RTC, AES, PCIe, virtio, xHCI, port USB | Device tree iPhone virtual hampir sama dengan Mac virtual. |
| `devices/pvg_lite.c`, `pvg_metal.m` | iPhone virtual juga punya GPU paravirtual Apple. Belum terbukti dipakai iOS. |
| `host/`: VM, region JIT, libslirp, DNS, audio, host USB | Tidak bergantung pada macOS. |
| JIT aplikasi (`ios/PhoneDuo/JIT`, `HengeJITHelper`) | Syarat menjalankan apa pun di iOS. |
| `third_party/`, `host/install.c`, `tools/build_ios_restore.sh` | Belum dipakai aplikasi, tetapi dibutuhkan saat pemasangan iOS ke disk dikerjakan. |

## 3. Komponen macOS yang diganti

| Sebelum | Sesudah |
|---|---|
| Boot lewat AVPBooter Mac dari image macOS 14.6.1 | iBSS ditaruh di memori, sisanya dikirim lewat USB dengan protokol recovery (`kit/.../BootChain.swift`) |
| Katalog dan pemasang macOS | Katalog firmware iPhone, pembaca IPSW yang mengunduh hanya berkas yang dibutuhkan, permintaan tiket TSS sendiri |
| Identitas model Mac, `platform.c`, `dt_fixup.c`, `legacy_vmm*.c` | Papan `vresearch101ap` dengan ECID per iPhone virtual |
| `tl/` dan "Mac apps" | Dihapus: hanya berguna untuk aplikasi macOS |
| `henge-agent`, clipboard, folder bersama | Dihapus: butuh program di dalam macOS |
| Snapshot | Dihapus: formatnya menyimpan keadaan mesin Mac dan belum diuji dengan GXF |
| `hengevm`, `hengevm-ref`, `pvg_mac.m` | Diganti `tools/boot_probe.c`, yang juga jalan di Linux |

## 4. Komponen yang dihapus karena iPadOS

Tata letak iPad, trackpad dan keyboard perangkat keras lewat penguncian pointer iPadOS, layar eksternal (`DisplayRouter`,
`LegacyExternalDisplay`, dan test-nya), orientasi iPad di `Info.plist`, serta `TARGETED_DEVICE_FAMILY` 2. Target sekarang
hanya `1` (iPhone). Kit menolak firmware iPad dan Mac dengan alasan yang jelas, dan ada test untuk itu.

## 5. Kebutuhan teknis firmware iPhone

| Kebutuhan | Keadaan |
|---|---|
| Membaca IPSW ZIP64, IM4P, LZFSE | Ada, teruji |
| Memilih identitas build yang benar, menolak iPad dan Mac | Ada, teruji |
| Tiket APImg4 dari TSS Apple untuk ECID dan nonce mesin ini | Ada, teruji terhadap server Apple |
| Protokol recovery iBoot lewat USB | Ada, teruji |
| GXF, GENTER/GEXIT, SPRR untuk SPTM dan TXM | Ada, teruji dengan SPTM Apple |
| Register status boot dan mailbox SEP yang dibaca iBoot | Ada, sebatas yang dipakai iBoot |
| Lebih dari satu CPU | Eksperimental |
| Secure Enclave sungguhan | Tidak ada |
| Restore penuh ke disk, lalu boot dari disk | Belum dibuat |
| Layar yang digambar iOS dan sentuhan | Belum ada |

## 6. Hambatan utama

1. **Perangkat keras T8160.** Kernel iPhone Duo memakai 460 system register khusus Apple; kernel iPhone virtual 18.
   Device tree-nya berisi 552 simpul: AIC, DART, SART, ANS, DCP, GPU G19P, AOP, dan lainnya. Tiap satu adalah pekerjaan
   rekayasa balik tersendiri. Proyek ini tidak menjanjikannya.
2. **Secure Enclave.** sepOS iPhone asli terenkripsi dengan kunci di dalam chip (milik papan virtual tidak; lihat STATUS.md). Yang bergantung padanya (kode sandi, Data
   Protection, Face ID, aktivasi, Apple Account) tidak akan bekerja.
3. **Penandatanganan.** Apple menandatangani `vresearch101ap`, tetapi menolak `vphone600ap` (status 94) dan firmware
   iPhone Duo untuk perangkat yang bukan aslinya. Proyek ini tidak memakai firmware yang ditambal.
4. **Antarmuka iOS.** Image `vresearch101ap` ditujukan untuk riset server. Apakah pemasangannya menghasilkan SpringBoard
   belum kami ketahui. Proyek komunitas yang menampilkan iOS di mesin virtual umumnya mencampur dan menambal firmware.
5. **JIT di iOS.** Aplikasi hanya boleh menjalankan kode buatannya selama ada debugger yang mengizinkan.
6. **Memori.** Guest minimal 1,5 GB (iBSS berhenti dengan 1 GB), ditambah cache kode 512 MB atau lebih.

## 7. Rencana

| Tahap | Isi | Keadaan |
|---|---|---|
| 1 | Test engine di Linux, tanpa Mac | Selesai |
| 2 | Pustaka firmware dan putusan kecocokan | Selesai |
| 3 | GXF/SPRR, papan iPhone virtual, boot sampai layanan restore | Selesai di Linux |
| 4 | Aplikasi khusus iPhone dengan sepuluh layar yang diminta | Ditulis; lihat [STATUS.md](STATUS.md) |
| 5 | Uji di iPhone fisik: JIT, memori, kecepatan | Butuh perangkat |
| 6 | Pemasangan: jalankan `restored_external` sampai selesai ke disk virtual | Berikutnya |
| 7 | Boot dari disk | Setelah 6. Mungkin butuh boot ROM iPhone virtual, yang belum kami dapatkan |
| 8 | Layar dan sentuhan | Setelah 7 |
| – | Firmware T8160 | Di luar rencana |
