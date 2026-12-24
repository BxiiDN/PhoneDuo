# Memasang iPhone Duo

Belum ada yang menjalankan aplikasi ini di iPhone fisik. Langkah di bawah disusun dari kode aplikasi dan panduan resmi
tiap alat.

## iPhone yang didukung

| iPhone | Chip | Memori awal iPhone virtual |
|---|---|---|
| 13, 13 mini, SE (generasi ke-3) | A15, RAM 4 GB | 1,5 GB |
| 13 Pro, 13 Pro Max, 14, 14 Plus | A15, RAM 6 GB | 2 GB |
| 14 Pro, 14 Pro Max, 15, 15 Plus | A16 | 2 GB |
| 15 Pro, 15 Pro Max | A17 Pro | 2 GB |
| Seri 16, termasuk 16e | A18, A18 Pro | 2 GB |
| Seri 17, 17e, dan Air | A19, A19 Pro | 2 GB |
| 18 Pro, 18 Pro Max, iPhone Duo | A20 Pro | 2 GB |
| Yang lebih baru | | 2 GB |

"Didukung" berarti chip dan versi iOS-nya memenuhi syarat engine, bukan bahwa model itu sudah diuji. iPhone 12 (A14) juga
memenuhi syarat. iPhone 11 ke bawah tidak punya instruksi yang dibutuhkan, dan aplikasi menolak menyalakan mesin di sana.

## Pilih cara memasang

| iOS Anda | Cara memasang | Cara JIT |
|---|---|---|
| 17.0 persis | TrollStore (`PhoneDuo.tipa`) | TrollStore |
| 17.0.1 – 17.3 | SideStore atau AltStore | Tidak ada, kecuali jailbreak |
| 17.4 – 18.x | SideStore atau AltStore | StikDebug |
| **26.x** | SideStore atau AltStore | **Helper bawaan** dengan file pairing dari komputer, atau StikDebug |
| 27 ke atas | SideStore atau AltStore | Helper bawaan, dipasangkan langsung di iPhone |

TrollStore tidak bisa dipakai di 17.0.1 ke atas, dan
[pembuatnya](https://github.com/opa334/TrollStore#readme) menyatakan itu tidak akan berubah.

## iOS 26, langkah demi langkah

Komputer hanya diperlukan di bagian 1.

### 1. Di komputer

1. Windows: pasang iTunes. Lalu pasang iloader dari [iloader.app](https://iloader.app).
2. Di iPhone, pasang **LocalDevVPN** dari App Store.
3. Sambungkan iPhone dengan kabel, ketuk **Percayai**, lalu di iloader masuk dengan Apple Account dan pilih iPhone Anda.
4. Pilih **Install SideStore (Stable)**.
5. Buka **Manage Pairing File**, tekan **Export (Not Recommended)**, dan simpan `pairingFile.plist`. iPhone Duo belum ada di
   daftar **Place**, jadi filenya diekspor lalu dipilih sendiri.
6. Pindahkan file itu ke aplikasi File di iPhone (AirDrop, iCloud Drive, atau kabel).

`pairingFile.plist` memberi akses ke iPhone Anda. Jangan dibagikan, dan hapus salinannya setelah dipakai.

### 2. Di iPhone: SideStore

1. **Pengaturan > Umum > VPN & Manajemen Perangkat**: percayai Apple Account Anda.
2. **Pengaturan > Privasi & Keamanan > Mode Pengembang**: nyalakan. iPhone menyala ulang.
3. Buka LocalDevVPN dan tekan **Connect**.
4. Buka SideStore, masuk dengan akun yang sama, lalu ketuk **7 DAYS** di My Apps.

### 3. Di iPhone: iPhone Duo

1. Unduh `PhoneDuo.ipa` dari [Releases](https://github.com/BxiiDN/PhoneDuo/releases).
2. Di SideStore, buka **My Apps**, tekan **+**, dan pilih file itu. Kalau ditanya soal *app extensions*, **pertahankan**:
   di situlah helper JIT-nya.

### 4. JIT

1. Buka iPhone Duo, lalu **System > JIT > Set up JIT > Use a pairing file**.
2. Tekan **Choose pairing file** dan pilih `pairingFile.plist`.
3. Pastikan LocalDevVPN tersambung, tekan **It's connected**, lalu **Check setup**. Yang pertama mengunduh Developer Disk
   Image dari Apple dan bisa makan waktu sekitar satu menit.
4. Tekan **Enable JIT**. Ulangi langkah ini tiap kali aplikasi dibuka lagi, atau nyalakan **Turn on when the app opens**.

### 5. Menjalankan

**Firmware** > pasang iOS 26.1, **iPhones** > buat iPhone virtual > **Start**. Lihat jalannya di **System > Logs > iOS kernel**.
Layarnya hitam: yang berjalan baru sistem restore.

## Kalau gagal

- **Helper tidak ditemukan**: pasang ulang dan pertahankan app extensions.
- **Tidak bisa tersambung**: nyalakan LocalDevVPN dan Wi-Fi.
- **Pairing ditolak**: file pairing kedaluwarsa kalau kode sandi iPhone diganti atau iPhone direset. Ekspor yang baru.
- **Aplikasi tidak mau dibuka setelah 7 hari**: Apple Account gratis harus diperbarui lewat SideStore tiap minggu, dan hanya boleh
  memasang tiga aplikasi, termasuk SideStore.

Laporkan masalah dengan model iPhone, versi iOS, dan isi **System > Logs**.
