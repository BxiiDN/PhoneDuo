# Audit ulang dan pilihan arsitektur

Dokumen ini menjawab pertanyaan: dengan cara apa PhoneDuo bisa sampai ke layar yang interaktif
(Lock Screen, Home Screen, sentuhan, grafis), dan mana yang benar-benar mungkin tanpa membobol proteksi
Apple atau mendistribusikan komponen proprietary. Semua klaim di luar repo diberi sumber.

## Apa yang sudah ada di engine (hasil audit, Desember 2026)

- **CPU ARM64** dengan guarded execution (GXF/SPRR), **MMU**, dan **JIT** — semuanya punya tes dan lulus.
- **Perangkat**: GICv3, PL011/PL031/PL061, PCIe/ECAM, xHCI (termasuk **trackpad multitouch USB Apple**),
  virtio-blk, virtio-net, virtio-snd, virtio-balloon, **virtio-input** (keyboard, mouse, dan kini
  **touchscreen digitizer absolut**), AES, dan **GPU paravirtual** (`pvg_lite` + `pvg_metal`).
- **Penyimpanan virtual**: disk dan aux lewat virtio-blk / bdif — berfungsi dan teruji.
- **Jalur tampilan**: guest menggambar ke GPU paravirtual → sisi host digambar ulang dengan **Metal**
  (`hv_pvg_lite_frame`) → ditampilkan `PhoneScreen.swift`. Karena Metal, jalur ini **hanya jalan di host
  macOS/iOS**; di Linux tidak ada framebuffer, jadi tidak bisa diuji di CI.
- **Boot Apple**: firmware virtual-iPhone yang ditandatangani Apple berjalan sampai layanan restore, lalu
  berhenti di Secure Enclave (lihat [STATUS.md](STATUS.md)).

## Kenyataan teknis tentang Home Screen (bersumber)

Home Screen iOS adalah **SpringBoard**, dan seluruh lapisan GUI iOS (SpringBoard, UIKit, backboardd,
dyld shared cache) adalah **kode tertutup Apple** — tidak ada versi sumber terbukanya.

- **Kernel XNU memang sumber terbuka**, di
  [apple-oss-distributions/xnu](https://github.com/apple-oss-distributions/xnu), tetapi membangun kernel
  yang bisa boot butuh *kernelcache* yang menautkan kext tertutup Apple; tidak ada rilis resmi yang boot
  sendiri di Apple Silicon, dan rilis Darwin mandiri terakhir yang bisa boot adalah era PowerPC/Intel
  ([Wikipedia: Darwin](https://en.wikipedia.org/wiki/Darwin_(operating_system))). Proyek
  [xnulinux](https://raw.githubusercontent.com/AFK-surf/xnulinux/HEAD/README.md) menjalankan XNU sebagai
  modul di dalam Linux dan tetap memakai kext dari kernelcache macOS. Jadi XNU sumber terbuka memberi
  kernel, **bukan** GUI iOS.
- **Emulator iOS sumber terbuka tercanggih**, [qemu-t8030](https://github.com/TrungNguyen1909/qemu-t8030),
  menurut [wiki-nya](https://github.com/TrungNguyen1909/qemu-t8030/wiki/USB-and-Restore) dan liputan
  [Hackaday (April 2025)](https://hackaday.com/2025/04/06/emulating-iphone-on-qemu): build yang dirilis
  **tidak bisa boot**; SpringBoard hanya ada di pekerjaan yang **belum dirilis** setelah emulasi SEP penuh;
  **sentuhan** terganjal (backboardd menolak input non-digitizer); dan **GPU Apple** dianggap terlalu rumit
  (tidak ada framebuffer). Analisis [eshard](https://eshard.com/blog/emulating-ios-14-with-qemu) mencatat
  hal yang sama soal input dan GPU.

**Kesimpulan jujur:** menampilkan Home Screen/SpringBoard iOS asli tidak bisa dicapai secara sah — baik
lewat XNU sumber terbuka (tidak ada userland GUI terbuka), lewat firmware virtual yang ditandatangani (tidak
memuat SpringBoard), maupun lewat iOS iPhone asli (butuh membobol secure boot + komponen SEP Apple yang tidak
boleh didistribusikan). Para ahli terbaik di dunia pun belum merilisnya. PhoneDuo **tidak** akan membuat
Home Screen palsu yang hanya UI.

## Dua arsitektur yang dibandingkan

### A. iOS Apple asli (varian restore/riset) — melanjutkan jalur sekarang
Pertahankan engine Henge + firmware virtual-iPhone Apple apa adanya. Selesaikan Secure Enclave virtual →
tuntaskan pemasangan ke disk → boot dari disk → sambungkan tampilan (GPU paravirtual) + sentuhan.

- **Dipertahankan:** seluruh engine. **Diganti:** stub SEP → SEP virtual nyata.
- **Hasil:** kernel + userland iOS Apple yang benar-benar berjalan — paling "iOS", tanpa membobol apa pun.
- **Hambatan:** image yang ditandatangani adalah sistem server/riset, **tanpa SpringBoard** dan kemungkinan
  tanpa GUI (headless). SEP adalah penghalang riset yang berat. Baru diuji di Linux/USB, belum di iPhone.
- **Perangkat keras:** iPhone A14+ dengan JIT.

### B. Guest sumber terbuka di atas engine
Pertahankan engine (CPU/MMU/JIT/virtio/GIC), tambah **virtio-gpu** (2D), pakai virtio-input (kini dengan
touchscreen), lalu boot OS sumber terbuka (Linux arm64) yang menargetkan mesin virtual virtio Apple, dengan
GUI nyata.

- **Dipertahankan:** inti engine + sebagian besar virtio. **Ditambah:** virtio-gpu, pengambilan image guest.
- **Hasil:** lingkungan grafis **yang benar-benar interaktif** dengan sentuhan/keyboard/penyimpanan/aplikasi,
  seluruhnya sumber terbuka, bisa dibangun dan diuji di sini — **tetapi ini Linux, bukan iOS**: tidak ada
  aplikasi iOS, tidak ada SpringBoard. Perlu pelabelan jujur.
- **Hambatan:** menulis virtio-gpu + bring-up Linux; bukan iOS.
- **Perangkat keras:** iPhone A14+ dengan JIT.

## Rekomendasi

Tidak ada arsitektur yang memberi SpringBoard iOS. Keputusannya adalah tentang arti "berjalan":

- Jika yang dituntut **benar-benar iOS Apple**, kerjakan **A** (panjang, terganjal SEP, kemungkinan tanpa GUI).
- Jika yang dituntut **lingkungan grafis interaktif yang nyata berjalan di iPhone, secara sah**, kerjakan
  **B** (GUI nyata, tetapi Linux).

Komponen yang berguna di **kedua** jalur dikerjakan lebih dulu: input sentuh (selesai, lihat di bawah) dan
— untuk B — virtio-gpu.

## Yang sudah dikerjakan menuju ini

- **Touchscreen digitizer absolut** di `virtio-input` (`HV_VINPUT_TOUCH`): mengiklankan `INPUT_PROP_DIRECT`
  dan multitouch protokol B (`ABS_MT_SLOT/TRACKING_ID/POSITION_X/POSITION_Y`, `BTN_TOUCH`) dengan absinfo —
  persis bentuk yang dicari lapisan digitizer sebuah UI ponsel, dan yang dulu tidak dimiliki qemu-t8030.
  Diuji di `tests/test_devices.c` (24 pemeriksaan: konfigurasi + pengiriman event). Mati secara bawaan
  (`HV_TOUCH`) agar boot restore yang sudah terbukti tidak berubah.
