<p align="center">
  <img src="https://raw.githubusercontent.com/BxiiDN/PhoneDuo/claude/confident-cerf-c9akrf/docs/icon.png" width="120" height="120" alt="iPhone Duo">
</p>

<h1 align="center">iPhone Duo</h1>

<p align="center">Emulator iPhone untuk iPhone, dibuat di atas <a href="https://github.com/Leviidev/Henge">Henge</a>.</p>

> **Proyek ini tidak resmi** dan tidak terkait dengan Apple. iPhone, iPhone Duo, dan iOS adalah merek dagang Apple Inc.
> Proyek ini bukan produk iPhone Duo buatan Apple dan **tidak bisa** menjalankan firmware perangkat itu.

*In English: an unofficial fork of Henge that runs Apple's virtual-iPhone firmware instead of macOS. Today it gets Apple's
unmodified iOS 26.1 restore system to its restore service, on Linux without a screen. There is no Home Screen, and it has
not been run on a physical iPhone.*

> Kode iPhone Duo ada di branch [`claude/confident-cerf-c9akrf`](https://github.com/BxiiDN/PhoneDuo/tree/claude/confident-cerf-c9akrf). Branch `main` ini masih berisi kode
> asli Henge, kecuali halaman ini.

## Yang sudah dan belum bisa

- **Sudah**: firmware iPhone virtual Apple (cloudOS 26.1, `vresearch101ap`), tanpa diubah dan dengan tiket yang
  ditandatangani Apple, berjalan dari iBSS sampai kernel, `launchd`, dan layanan restore. Diuji di Linux.
- **Sudah**: memeriksa IPSW mana pun dan menjelaskan bisa atau tidaknya dijalankan.
- **Belum**: Home Screen, pemasangan iOS ke disk, layar yang digambar iOS, sentuhan.
- **Belum diuji**: aplikasinya di iPhone fisik. Baru terbukti terkompilasi dan terkemas.
- **Tidak bisa**: firmware iPhone Duo asli (chip T8160) dan Secure Enclave.

Status tiap fitur, lengkap dengan buktinya, ada di **[docs/STATUS.md](https://github.com/BxiiDN/PhoneDuo/blob/claude/confident-cerf-c9akrf/docs/STATUS.md)** dan di dalam aplikasi.

## Unduh

File `PhoneDuo.ipa` dan `PhoneDuo.tipa` diterbitkan di **[Releases](https://github.com/BxiiDN/PhoneDuo/releases)**. Semuanya
masih versi uji coba. Kalau halaman itu masih kosong, versi pertamanya belum terbit.

| File | Untuk |
|---|---|
| `PhoneDuo.ipa` | SideStore atau AltStore, yang menandatanganinya dengan sertifikat Anda |
| `PhoneDuo.tipa` | TrollStore, yang untuk aplikasi ini hanya berlaku di iOS 17.0 persis |

Dibuat untuk **iPhone 13 sampai iPhone 18, dan yang lebih baru** (iPhone 12 juga memenuhi syarat), dengan iOS 17 ke atas
dan JIT. Belum ada model yang diuji langsung. Caranya berbeda tiap versi iOS; langkah
lengkapnya, termasuk untuk iOS 26, ada di **[panduan memasang](https://github.com/BxiiDN/PhoneDuo/blob/claude/confident-cerf-c9akrf/docs/INSTALL.md)**.

## Memakai

1. **System > JIT**: nyalakan JIT. Tanpa itu tidak ada yang bisa dijalankan.
2. **Firmware**: pasang iOS 26.1 untuk iPhone virtual. Yang diunduh sekitar 231 MB, langsung dari Apple.
3. **iPhones**: buat iPhone virtual, lalu tekan **Start**.
4. Buka **System > Logs > iOS kernel** untuk melihat jalannya. Layarnya hitam, dan itu memang keadaannya sekarang.

## Isi aplikasi

| Tab | Isi |
|---|---|
| Dashboard | iPhone yang menyala atau yang berikutnya, tombol daya, keadaan perangkat |
| Firmware | Firmware Installer dan Firmware Version Manager |
| iPhones | Virtual iPhone Manager, Boot dan Shutdown, pengaturan tiap iPhone |
| System | Virtual Storage Manager, Performance, GPU, JIT Management, System Logs, Feature Status |

Khusus iPhone: tidak ada iPad, iPadOS, atau macOS.

## Dokumen

- [Laporan audit Henge](https://github.com/BxiiDN/PhoneDuo/blob/claude/confident-cerf-c9akrf/docs/AUDIT.md): arsitektur, yang dipertahankan, diganti, dan dihapus, hambatan, rencana
- [Firmware iPhone](https://github.com/BxiiDN/PhoneDuo/blob/claude/confident-cerf-c9akrf/docs/FIRMWARE.md): isi IPSW, rantai boot, kernel, device tree, keamanan, keterbatasan
- [Status fitur](https://github.com/BxiiDN/PhoneDuo/blob/claude/confident-cerf-c9akrf/docs/STATUS.md)
- [Cara kerja](https://github.com/BxiiDN/PhoneDuo/blob/claude/confident-cerf-c9akrf/docs/architecture.md) · [Aplikasi](https://github.com/BxiiDN/PhoneDuo/blob/claude/confident-cerf-c9akrf/ios/README.md) · [Lisensi](https://github.com/BxiiDN/PhoneDuo/blob/claude/confident-cerf-c9akrf/docs/licensing.md) (bahasa Inggris)

## Build dan test

Engine dan kit bisa diuji tanpa Mac:

```bash
make -j4 -C port/linux test
```

```bash
swift test --package-path kit
```

Aplikasinya dibangun di Mac, atau oleh GitHub Actions ("Build iOS app"). Caranya di [ios/README.md](https://github.com/BxiiDN/PhoneDuo/blob/claude/confident-cerf-c9akrf/ios/README.md).

## Lisensi dan atribusi

GPL-2.0-or-later. Engine, perangkat virtual, dan JIT berasal dari [Henge](https://github.com/Leviidev/Henge) oleh Leviidev
dan para kontributornya, dengan kode JIT dari [Husk](https://github.com/Leviidev/Husk). Lisensi tiap dependensi ada di
[docs/licensing.md](https://github.com/BxiiDN/PhoneDuo/blob/claude/confident-cerf-c9akrf/docs/licensing.md).

Firmware iOS milik Apple. Tidak ada di repo ini maupun di aplikasi; aplikasi mengunduhnya langsung dari Apple.
