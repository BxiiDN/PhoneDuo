# Firmware iPhone: apa yang ditemukan

Semua di sini dibaca dari berkas resmi Apple dengan alat di repo ini, kecuali yang ditandai sebagai keterangan
komunitas. Tidak ada firmware, tiket, atau boot ROM Apple di repo ini.

## Dua firmware, dua nasib

| | iPhone Duo | iPhone virtual Apple |
|---|---|---|
| Produk, papan | `iPhone19,4`, `V68AP` | `iPhone99,11` / `ComputeModule14,x`, `vresearch101ap` dan `vphone600ap` |
| Chip | T8160 | `0xFE01` (vresearch1) |
| Contoh build | iOS 27.3.1, 24C101 | cloudOS 26.1, 23B85 |
| Ukuran IPSW | 14,26 GB | 935 MB, 231 MB di antaranya cukup untuk sistem restore |
| Ditandatangani untuk kita | Tidak | `vresearch101ap` ya, `vphone600ap` tidak (status 94) |
| Bisa berjalan di sini | **Tidak** | **Ya, sistem restore-nya** |

## Isi IPSW iPhone

IPSW adalah ZIP64. `BuildManifest.plist` mendaftar identitas build (papan dan cara pasang) dengan digest tiap komponen.
Komponennya berkas IM4P, biasanya terkompresi LZFSE: iBSS, iBEC, LLB, iBoot, device tree, kernelcache, SPTM, TXM,
firmware SEP, dan firmware tiap koprosesor. Sistem operasinya image disk terenkripsi (AEA); untuk 24C101 besarnya 9,9 GB.

`phoneduo` (di `kit/`) membaca semua itu lewat HTTP range, jadi tidak perlu mengunduh seluruh IPSW:

```bash
swift run --package-path kit phoneduo inspect FILE-ATAU-URL.ipsw
```

## Rantai boot

```
boot ROM -> iBSS -> iBEC -> (TrustCache, RamDisk, DeviceTree, SEP, SPTM, TXM) -> kernel -> launchd -> restored_external
```

Proyek ini tidak punya boot ROM iPhone. iBSS ditaruh di memori dan CPU mulai di sana, seolah boot ROM baru selesai
memuatnya. Itu satu-satunya langkah yang dilewati. Sesudahnya firmware berjalan sendiri: iBSS memeriksa tanda tangan
iBEC, iBEC memeriksa sisanya, dengan tiket yang diterbitkan Apple untuk ECID dan nonce mesin virtual itu.

Tidak ada pemeriksaan tanda tangan yang dimatikan dan tidak ada firmware yang ditambal.

## Kernel

| Kernel | Instruksi `genter` | System register khusus Apple yang berbeda |
|---|---|---|
| Mac virtual, macOS 27.3.1 (`VMAPPLE`) | 0 | 18 |
| iPhone virtual, `vresearch101` (`VRESEARCH1`) | 9 | 18 |
| iPhone Duo, iOS 27.3 (`T8160`) | 175 | 460 |
| SPTM iPhone virtual | 1 (dan 6 `gexit`) | 41 |
| SPTM T8160 | – | 240 |

Mac virtual tidak memakai guarded execution sama sekali, sedangkan iPhone virtual mewajibkannya: di iOS, tabel halaman
dipegang SPTM di GL1 dan penandatanganan kode oleh TXM di GL0. Itulah tambahan terbesar pada engine (`core/gxf.c`).

## Device tree dan kernel extension

Device tree `vresearch101ap` hampir sama dengan Mac virtual yang ditiru Henge, ditambah satu perangkat: mailbox Secure
Enclave (`iop-sep,vpiop`) di `0x30250000`. iBoot juga membaca blok register status boot di `0x00600000` yang tidak
tercantum di device tree. Keduanya ditiru di `devices/vphone.c`, sebatas yang dibaca iBoot.

Device tree iPhone Duo punya 552 simpul. Kernel iPhone Duo membawa 304 entri kernel extension, sebagian besar untuk
perangkat keras yang hanya ada di chip itu:

| Perangkat | iPhone Duo | Mesin di sini |
|---|---|---|
| Interrupt controller | AIC v3 | GICv3 |
| IOMMU | DART gen 3, SART | tidak ada |
| Penyimpanan | ANS (NVMe Apple) | virtio |
| Layar | DCP dan dua panel OLED | GPU paravirtual |
| GPU | AGX G19P | paravirtual |
| Secure Enclave | SEP v8 | mailbox tanpa isi |
| Lainnya | ANE, AOP, baseband, ISP | tidak ada |

## Kompatibilitas ARM64

Guest dan host sama-sama arm64 dengan halaman 16 KB, jadi kebanyakan instruksi disalin apa adanya. Yang berbeda
ditangani engine: GENTER/GEXIT dan SPRR, system register khusus Apple, dan pointer authentication (kunci host bukan
kunci guest, jadi instruksinya menjadi penghapusan atau tanpa efek).

SPTM memakai register SIMD pada CPU yang baru dinyalakan tanpa mengaktifkannya lebih dulu. Engine karena itu
menyalakan CPU tambahan dengan akses FP terbuka pada papan iPhone (`core/exception.c`).

## Keamanan dan penandatanganan

- Setiap komponen diperiksa firmware Apple sendiri terhadap tiket TSS.
- ECID tiap iPhone virtual dibuat acak di perangkat. Permintaan tiket memuat ECID itu, nonce, dan digest firmware saja.
- Mailbox SEP hanya menjawab ping, status, dan pembuatan nonce, dengan nonce dari generator acak host. Permintaan lain
  dicatat dan dibiarkan tanpa jawaban, supaya firmware tidak menerima keterangan yang salah.

## Mengapa belum ada Home Screen

Dua fakta dari berkas resmi Apple, dan keduanya harus berubah supaya Home Screen muncul:

1. **Sistem yang ditandatangani untuk papan virtual tidak punya Home Screen.** Semua identitas `vresearch101ap` dan
   `vphone600ap` di cloudOS 26.1 memakai satu image, `043-54698-127.dmg.aea`. Daftar berkasnya
   (`Firmware/043-54698-127.dmg.aea.mtree`) tidak memuat SpringBoard, UIKit, maupun folder `/Applications`. Image itu
   sistem server Private Cloud Compute, bukan iOS untuk pengguna.
2. **iOS yang punya Home Screen tidak ditandatangani untuk papan virtual.** Tiket Apple mengunci hash volume sistem:

   | Komponen, build 23B85 | iPhone17,3 | Papan virtual |
   |---|---|---|
   | `SystemVolume` | `d104eb727a578c1a…` | `ce4ca01eed2a4e2c…` |
   | `StaticTrustCache` | `87e7d23ecd1c8cb0…` | `0d3361065b6a8482…` |
   | `Ap,TrustedExecutionMonitor` | `959f67273039a118…` | sama |

Jadi memasang iOS milik iPhone17,3 di papan virtual berarti menambal iBoot, TXM, dan kernel supaya pemeriksaan tanda
tangan itu dilewati. Itu yang dilakukan proyek komunitas di Mac. Proyek ini tidak melakukannya.

## Keterbatasan

- Yang berjalan hanya sistem restore: tidak ada SpringBoard, App Store, atau aplikasi.
- Tidak ada kode sandi, Face ID, Data Protection, Apple Pay, aktivasi, seluler, kamera, atau sensor.
- Engine butuh host dengan instruksi Armv8.5, yaitu A14 atau lebih baru, dan JIT yang aktif.
- iOS tidak memberi aplikasi akses hypervisor, jadi semua CPU guest diterjemahkan perangkat lunak.
- Log kernel yang terbaca hanya 16 KB terakhir, sebesar buffer kernel itu sendiri.

## Proyek lain

Menurut dokumentasinya sendiri, beberapa proyek komunitas menampilkan iOS 26 di Virtualization.framework pada Mac
dengan firmware yang ditambal, dan ada emulator berbasis QEMU untuk iPhone lama. Kami tidak memakai kodenya: sebagian
tanpa lisensi, sebagian GPL-3.0, dan pendekatan firmware tertambal bukan jalan yang diambil proyek ini.
