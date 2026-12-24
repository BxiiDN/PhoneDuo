# PhoneDuo — kondisi dan peta jalan

Ringkasan hidup dari kondisi proyek dan keputusan teknis, supaya kerja berlanjut utuh lintas sesi dan
pergantian model. Baca bersama `CLAUDE.md`. Perbarui saat ada perubahan nyata; jangan audit ulang dari nol.

## Yang sudah berjalan (ada tes / bukti)
- **Engine**: CPU ARM64 + guarded execution (GXF/SPRR), MMU, JIT (arm64→arm64, bukan TCG). Semua lulus
  `make -C port/linux test`.
- **Perangkat**: GICv3, PL011/PL031/PL061, PCIe/ECAM, xHCI (+ trackpad multitouch USB Apple), virtio-blk/
  net/snd/balloon, **virtio-input (keyboard, mouse, dan touchscreen digitizer absolut)**, AES, GPU paravirtual
  (`pvg_lite` + `pvg_metal`, Metal → hanya host macOS/iOS).
- **Software-rendering scanout**: `devices/fb.{c,h}` mengubah framebuffer linear di RAM tamu (BGRA8888/
  XRGB8888/RGB565) menjadi BGRA, tanpa Metal/GPU, dengan pemeriksaan batas per baris. Front-end MMIO
  `devices/fbdev.{c,h}` (register ID/geometri/format/alamat/enable/flush) agar tamu bisa mengonfigurasinya;
  host membaca frame via `hv_fbdev_frame`. Terpasang ke board di belakang `HV_FB` (mati secara bawaan).
  Diuji di `test_devices` (33 pemeriksaan: tiga format, alpha, di luar jangkauan, register MMIO, enable,
  flush). **Belum ada tamu yang menggerakkannya** — ini substrat scanout.
- **AIC v1** (`devices/aic.{c,h}`): interrupt controller Apple, teraudit vs referensi (auto-mask-on-ack, IPI).
- **Device tree sendiri** (`devices/adt.{c,h}`) + **board virtual generik** (`devices/vboard.{c,h}`): RAM+AIC+
  framebuffer pada alamat generik kita (bukan t8030), dengan DT yang digenerasi sendiri dan jalur frame host.
  Berunit-tes integrasi; belum ada tamu yang boot. Lihat peta jalan langkah 2.
- **Penyimpanan virtual**: virtio-blk + bdif, teruji.
- **Boot Apple**: firmware virtual-iPhone yang ditandatangani Apple berjalan di engine sampai layanan restore,
  lalu berhenti di `load_sep_os` (kernel panic karena tidak ada enclave). Belum ada yang tertulis ke disk.
- **Aplikasi iOS** + kit: identitas iPhone, status tiap fitur, baca IPSW, minta tiket, kelola versi & iPhone
  virtual. Belum pernah dijalankan di iPhone fisik.
- CI hijau: Tests (arm64 + x86-64/qemu) dan Build iOS app.

## Hasil riset Target C (Desember 2026, bersumber)
Pertanyaan: bisakah SpringBoard iOS asli dijalankan, tanpa emulasi SEP penuh, dan sebagai aplikasi iPhone?

- **alephsecurity/xnu-qemu-arm64** — XNU sumber terbuka yang ditambal + ramdisk minimal → **shell bash**
  (iOS 12.1), **bukan** SpringBoard; tampilan hanya konsol teks (`xnu-ramfb`).
  [Wiki](https://github.com/alephsecurity/xnu-qemu-arm64/wiki/Build-iOS-on-QEMU),
  [whitepaper BlackHat EU-19](https://i.blackhat.com/eu-19/Wednesday/eu-19-Afek-Booting-The-iOS-Kernel-To-An-Interactive-Bash-Shell-On-QEMU-wp.pdf).
- **eShard "Emulating an iPhone in QEMU" Part I/II** — iPhone 11, iOS 14, firmware asli. **SEP tidak
  diemulasi**; mereka menstub/melewati SEP (mis. menambal `lockdownd` agar bisa pairing tanpa SEP) dan
  melewati satu langkah migrasi data; **mencapai Home Screen, multitouch, jaringan, menjalankan aplikasi
  nyata**. Klaim forum (sekunder): patch untuk tampilan **< 10 instruksi**, semuanya mengaktifkan jalur
  **software rendering/framebuffer** alih-alih driver GPU.
  [Part I](https://www.eshard.com/blog/emulating-ios-14-with-qemu),
  [Part II](https://www.eshard.com/blog/emulating-ios-14-with-qemu-part2),
  [pengumuman](https://x.com/eshard/status/1930302226666315927).
- **TrungNguyen1909/qemu-t8030** dan fork **ChefKissInc/QEMUAppleSilicon** — jalur sebaliknya: firmware asli +
  **emulasi SEP penuh** → SpringBoard (menurut komentar HN; sebagian belum dirilis).
  [qemu-t8030](https://github.com/TrungNguyen1909/qemu-t8030),
  [QEMUAppleSilicon](https://github.com/cutecatsandvirtualmachines/QEMUAppleSilicon).
- **lgrachov/ios-qemu** — tidak bisa saya verifikasi isinya dari pencarian; perlu URL/README langsung.

**Kesimpulan riset:** jalur ke SpringBoard yang **tidak** butuh SEP penuh memang ada dan terbukti (eShard):
XNU sumber terbuka ditambal + userland iOS asli + **SEP distub** + **software rendering**. Ini membenarkan
arah Target C dan prioritas "software rendering dulu".

## Hambatan nyata untuk PhoneDuo (bukti + dampak)
1. **Model mesin.** eShard/aleph/t8030 mengemulasi **SoC asli t8030 (iPhone 11)**: AIC, GPU AGX,
   IOMobileFramebuffer, mailbox SEP asli, rantai boot Apple. PhoneDuo mengemulasi **papan virtual vmapple**
   (GICv3, virtio, PVG) — mesin Virtualization.framework Apple. Userland iPhone asli (yang memuat SpringBoard)
   dibuat untuk perangkat keras SoC asli, bukan papan virtual. **Dampak:** mencapai SpringBoard menuntut
   PhoneDuo menumbuhkan **model mesin kelas t8030** yang baru — potongan kerja terbesar, bukan sekadar
   melanjutkan vmapple.
2. **Host = aplikasi iPhone.** Semua proyek rujukan berjalan sebagai QEMU-TCG di desktop (Linux/macOS/Windows)
   dengan RAM/CPU besar. **Dampak:** keberhasilan di desktop tidak otomatis berarti bisa jadi aplikasi iPhone.
   Keunggulan PhoneDuo: JIT arm64→arm64 (jauh lebih cepat dari TCG). Risiko: batas memori aplikasi iOS,
   kebutuhan JIT (entitlement/StikDebug), dan performa stack grafis di perangkat — semuanya belum terbukti.
3. **Legal/proteksi.** Menjalankan userland asli menuntut code-signing/AMFI dinonaktifkan di XNU **sumber
   terbuka** yang kita bangun sendiri + IPSW milik pengguna. Komponen Apple tidak didistribusikan; mekanisme
   pembobolan proteksi tidak ditulis sebagai resep (lihat `CLAUDE.md`).

## Keputusan arah
Lanjutkan Target C lewat pendekatan **eShard-style** (XNU sumber terbuka + userland asli + SEP stub +
software rendering), dengan sasaran menumbuhkan model mesin kelas t8030 secara bertahap. **Software rendering
lebih dulu, GPU belakangan.** Jangan menganggap SEP virtual penuh sebagai satu-satunya jalan.

## Peta jalan bertahap
1. **Scanout framebuffer linear → BGRA (host-readable), tanpa Metal.** Fondasi software rendering, bisa diuji
   di Linux. ✅ **Selesai** — `devices/fb.*` + front-end MMIO `devices/fbdev.*`, 33 pemeriksaan di `test_devices`.
2. **Model mesin kelas t8030 (AIC, peta memori, rantai boot) — bertahap, besar. ← SEDANG dikerjakan, titik
   keputusan arsitektur.** Ini potongan terbesar: userland iPhone asli (SpringBoard) dibuat untuk SoC t8030,
   bukan papan vmapple, jadi tanpa model mesin ini SpringBoard tidak akan jalan.
   - ✅ **AIC v1** (`devices/aic.{c,h}`): interrupt controller Apple (pengganti GIC di SoC A7–A13). Subset
     register (INFO/CONFIG/EVENT/MASK/SW/HW_STATE/IPI) + dispatch IRQ terendah tak-ter-mask + menggerakkan
     `percpu[].irq_line`. Layout dari referensi publik (driver kernel `irq-apple-aic` + qemu-t8030, tingkat
     antarmuka), bukan firmware Apple. 20 pemeriksaan di `test_devices`. **Mandiri, belum terpasang ke board,
     belum digerakkan tamu** — benar hanya sejauh unit tesnya.
     - **Audit vs referensi (selesai):** offset dikonfirmasi cocok (EVENT 0x2004, SW_SET 0x4000, MASK_SET
       0x4100, HW_STATE/INT_RO 0x4200, TARGET_CPU 0x3000, AIC_MAX_IRQ 0x400). Diperbaiki: (a) **auto-mask saat
       baca AIC_EVENT** ("reading the interrupt reason automatically acknowledges and masks the IRQ"); (b)
       nomor event **IPI = OTHER(1)**, nama `IPI_SEND`/`IPI_ACK`. Dikonfirmasi benar: AIC v1 menggerakkan
       **IRQ saja** — FIQ (timer generik, fast-IPI) lewat sysreg CPU, bukan AIC.
     - **Belum diimplementasi (dicatat):** tampilan per-CPU di 0x5000+ (stride 0x80), `IPI_DEFER`, multi-die
       (field DIE [31:24], di sini selalu 0), penegakan `AIC_CONFIG`/`GLBCFG.IEN`, dan jalur fast-IPI sysreg.
       Tidak diperlukan untuk satu CPU tanpa tamu; ditambah saat board/tamu menuntutnya.
   - ✅ **Device tree yang dihasilkan sendiri** (`devices/adt.{c,h}`): encoder+reader format ADT datar yang
     dibaca XNU (format publik, isi = deskripsi perangkat virtual kita sendiri, bukan DT/firmware Apple).
     Round-trip teruji.
   - ✅ **Board virtual generik** (`devices/vboard.{c,h}`): merakit RAM + AIC + framebuffer pada **alamat
     pilihan kita sendiri** (tegas BUKAN t8030) di satu mesin, dan memancarkan device tree yang digenerasi
     sendiri (memory/aic/framebuffer dengan reg). Jalur display host membaca frame via `hv_vboard_frame`
     (BGRA, software render). Tes integrasi: AIC terjangkau di alamat board, framebuffer scan-out, DT berisi
     perangkat dengan alamat benar. **Belum ada tamu/XNU yang boot di atasnya.**
   - ⬜ Berikutnya: timer/WDT generik + hubungkan IRQ perangkat ke AIC board; lalu bawa XNU sumber-terbuka.
   - **Profil hardware iPhone 11 (t8030) dipisah**: alamat & device tree asli harus dari IPSW pengguna; tidak
     dikarang di sini. Board generik di atas tidak bergantung padanya.
3. Membawa userland iOS asli milik pengguna + XNU sumber terbuka yang ditambal; SEP distub secukupnya.
4. IOMobileFramebuffer (jalur software render) → sambungkan ke scanout langkah 1 → melihat piksel.
5. Touchscreen (sudah ada perangkatnya) + keyboard ke lapisan input iOS.
6. Lock Screen → SpringBoard; lalu akselerasi GPU.
Setiap langkah: kode + tes nyata + laporan hasil/kendala/yang belum jalan.

## Audit perangkat untuk rantai boot (#6)
Diaudit dari kode nyata di `devices/`:
- **Timer** (`timer.c`): timer generik ARM (CNTV/CNTP), menggerakkan **PPI GIC** (vtimer PPI 27, ptimer).
  **Kesenjangan untuk board bergaya-Apple:** di SoC Apple, timer generik mengangkat **FIQ** langsung lewat
  CNTV_CTL — AIC tidak menanganinya (dikonfirmasi audit AIC). Jadi bila board memakai AIC, timer harus
  diarahkan ke jalur **FIQ CPU**, bukan AIC. Untuk board generik berbasis GIC (lihat #7), wiring GIC yang ada
  sudah benar.
- **UART** (`pl011.c`): PL011 ARM — dipakai board vmapple (Mac virtual) dan cocok untuk board generik. UART
  Apple S5L/"uart-1" (register ULCON/UCON/UTRSTAT/UTXH) **belum** ada; hanya diperlukan bila mem-boot konsol
  firmware Apple.
- **`serial.c`** bukan UART: itu derivasi **nomor seri** (ECID→string) untuk identitas device tree. (Nama
  menyesatkan; dicatat.)
- **Penyimpanan** (`virtio_blk.c` + `bdif.c`): virtio-blk (varian vmapple pakai PCI ID Apple). Cocok untuk
  board generik asalkan XNU punya driver virtio-blk. SoC t8030 asli memakai **NVMe Apple (ANS2)**, belum ada
  — dependensi nyata bila meniru hardware asli.
- **WDT**: tidak ada. Tidak wajib untuk mencapai userland; dicatat.
- **RTC** (`pl031.c`): RTC ARM; SoC Apple pakai RTC lain (PMU/SPMI). Minor.

## Banding ios-qemu dan implikasi (#7)
Dari README lgrachov/ios-qemu (dibaca 2026-12; klaim self-report, belum saya jalankan). Ini **menguatkan
arah Target C** dengan bukti, bukan mengubahnya:
- **Target:** iPhone X (iPhone10,3 / D22AP), iOS 16.7.16, A11 (bukan t8030). Kernel **dibangun dari XNU
  sumber-terbuka (xnu-8796)** + seri patch. **Tanpa fork QEMU**: QEMU stock di board **"virt" generik**, plus
  boot stub dan "driver kecil bawaan untuk perangkat generik QEMU" yang ditambahkan ke kernel.
- **Mencapai Lock Screen → SpringBoard** dengan userland iPhone X asli (launchd, backboardd, SpringBoard,
  Settings, Safari) dari **IPSW milik pengguna**; device tree digenerasi oleh `tools/mkadt.py`.
- **Tanpa SEP** (stub AppleKeyStore, AMFI/sandbox permisif, tanpa data protection). **Tanpa GPU** — "everything
  drawn in software", CoreAnimation di CPU, tampilan via **ramfb**. Sentuh via virtio-tablet→HID, keyboard
  virtio-keyboard→HID, storage UFS/HFS+, jaringan virtio-net. Host: hvf di Mac Apple Silicon.
- **Implikasi untuk PhoneDuo (bukti kuat):** SpringBoard **tidak** butuh model SoC t8030. Jalur yang terbukti =
  **board generik** (virt + virtio + framebuffer software) + **XNU sumber-terbuka yang ditambahi driver untuk
  perangkat generik kita** + **ADT yang digenerasi sendiri** + userland IPSW pengguna + SEP distub + render
  perangkat lunak. PhoneDuo **sudah memiliki** sebagian besar resep ini: GICv3 lengkap, virtio-blk/net/input,
  framebuffer software (`fb`/`fbdev`), dan generator ADT (`adt`). Perbedaan: ios-qemu memakai **GIC** di board
  virt, sedangkan AIC kita untuk profil t8030. Untuk board generik, GIC yang sudah ada bisa dipakai apa adanya;
  AIC tetap sah dan teruji untuk profil t8030 nanti (tidak dibuang).
- **Catatan host-target:** ios-qemu memakai QEMU-TCG/hvf desktop. Target host PhoneDuo tetap **aplikasi
  iPhone**; keunggulan JIT arm64→arm64 PhoneDuo relevan, tetapi kelayakan di perangkat (memori, entitlement
  JIT, GPU) tetap belum terbukti — tidak diklaim.
- **Dependensi yang masih perlu Anda sediakan** (untuk tahap userland, bukan sekarang): IPSW iPhone legal milik
  Anda (userland + `DeviceTree.*.im4p` yang dibutuhkan MobileGestalt), dan toolchain build XNU sumber-terbuka.

## Status komponen (ringkas)
Lihat `docs/STATUS.md` dan `docs/ARCHITECTURE.md`. Rilis terakhir: `v0.1.0-beta.2`.
