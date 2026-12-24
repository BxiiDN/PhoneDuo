# PhoneDuo — aturan proyek untuk Claude

Baca berkas ini dan `PROJECT_STATE.md` sebelum mulai bekerja. Keputusan di sini tidak berubah karena
pergantian model. Jika menemukan masalah dengan sebuah keputusan, jelaskan bukti dan dampaknya lebih dulu,
jangan diam-diam mengubah arah.

## Identitas
- PhoneDuo adalah emulator iPhone, fork dari [Henge](https://github.com/Leviidev/Henge) (GPL-2.0-or-later),
  milik `BxiiDN/PhoneDuo`. Tamu = iPhone/iOS saja (bukan macOS, bukan iPad). Host = aplikasi iPhone.
- Tidak resmi, tidak berafiliasi dengan Apple.

## Tujuan (Target C — Hybrid iOS Emulation)
Menjalankan lingkungan **iOS asli** yang interaktif sampai **Lock Screen lalu Home Screen (SpringBoard)**.
Bukan berhenti di kernel. **Bukan** menggantinya dengan Linux. Pendekatan utama: XNU sumber terbuka yang
dibangun/ditambal + userland iOS asli milik pengguna, dengan SEP **distub** (bukan emulasi penuh) dan
**software rendering** lebih dulu, GPU belakangan.

## Batasan yang tidak bisa ditawar
1. **Lisensi & atribusi** GPL-2.0-or-later dan seluruh dependensi dipertahankan.
2. **Jangan mendistribusikan komponen proprietary Apple**: firmware, kunci, boot ROM, dyld shared cache,
   SpringBoard, framework, atau IPSW. Pengguna menyediakannya sendiri dari perangkat/IPSW miliknya.
3. **Jangan menulis panduan langkah-demi-langkah untuk membobol** secure boot, code-signing/AMFI, atau
   anti-tamper Apple. Modifikasi pada XNU **sumber terbuka** yang kita bangun sendiri boleh dijelaskan pada
   tingkat arsitektur; mekanisme membobol proteksi tidak ditulis sebagai resep.
4. **Jangan membuat fitur palsu**: tidak ada Home Screen tiruan yang hanya UI. Klaim "berjalan" hanya setelah
   ada pengujian nyata dengan buktinya.
5. **Jangan menghapus komponen yang masih bekerja** tanpa alasan teknis.
6. Setiap perubahan **harus bisa dikompilasi**; buat **tes otomatis** untuk tiap komponen yang memungkinkan;
   dokumentasikan keterbatasan.
7. Privasi pengguna: jangan mengirim nama/proyek/email ke layanan luar. Jangan matikan verifikasi TLS.

## Alur kerja
- Cabang kerja: `claude/confident-cerf-c9akrf`; push `git push -u origin claude/confident-cerf-c9akrf`.
  README di `main` hanya atas permintaan eksplisit. Tidak ada pull request kecuali diminta.
- Sesi ini **tidak boleh** push tag atau membuat/mengubah rilis; pengguna menerbitkan sendiri (lihat
  `docs/RELEASE.md`). Lingkup GitHub hanya `bxiidn/phoneduo`. Gunakan `gh api` (REST).
- Tes: engine `make -C port/linux test` (arm64 native atau qemu-user di x86-64); kit `swift test --package-path kit`.
  Jalankan keduanya sebelum commit saat menyentuh engine atau kit.
- Commit diakhiri baris atribusi yang diberikan harness; jangan menaruh identifier model mana pun di repo.

## Jangan diulang tanpa alasan teknis
Audit engine dan jalur Home Screen sudah selesai: lihat `docs/ARCHITECTURE.md`, `docs/FIRMWARE.md`,
`docs/STATUS.md`, dan `PROJECT_STATE.md`. Jangan mengaudit ulang dari nol; perbarui saja saat ada temuan baru.
