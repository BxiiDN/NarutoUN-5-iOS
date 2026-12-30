# Audit teknis

Diperiksa 30 Desember 2026 pada PS2Recomp commit `d21b8ac`.

## Kesimpulan

Port ini mungkin secara teknis, tetapi belum bisa disebut playable. Fondasinya sudah teruji dengan program uji sintetis. Yang belum pernah dilakukan adalah merekompilasi dan menjalankan game aslinya, karena disc-nya tidak tersedia saat audit.

## Apakah ini "tanpa emulator"?

Sebagian besar ya, tidak seluruhnya.

| Bagian PS2 | Cara dijalankan | Emulasi? |
| --- | --- | --- |
| CPU utama (EE) dan VU0 mode makro | Diterjemahkan ke C++ lalu ARM64 saat build | Tidak |
| Kernel dan SDK | Ditulis ulang sebagai fungsi native | Tidak |
| VU1, geometri 3D | Interpreter mikrokode di runtime | Ya |
| IOP, modul suara dan I/O | Interpreter R3000A di runtime | Ya |
| GS, kartu grafis | Rasterizer software di CPU | Meniru perilaku hardware |

Tidak ada JIT dan tidak ada kode yang dibuat saat aplikasi berjalan. Menghapus interpreter VU1 dan IOP berarti menulis ulang bagian itu khusus untuk game ini. Itu pekerjaan dekompilasi yang jauh lebih besar.

## Temuan dan tindakan

| # | Temuan | Tindakan | Status |
| --- | --- | --- | --- |
| 1 | raylib tidak mendukung iOS | Diganti lapisan host sendiri di `Engine/host`; tampilan lewat Metal, suara lewat AVAudioEngine | Selesai, teruji di Linux |
| 2 | VBlank dikunci 60 Hz, sehingga game PAL berjalan 20% terlalu cepat | Patch: mode video yang diminta game menentukan 50 atau 59,94 Hz | Selesai, terukur 50,00 Hz |
| 3 | Runtime tidak bisa dijeda, padahal iOS menghentikan aplikasi di latar belakang | Patch: gerbang jeda di scheduler EE | Selesai, teruji |
| 4 | Thread sekunder iOS hanya punya stack 512 KB | Thread engine diberi 8 MB | Selesai, belum teruji di perangkat |
| 5 | Kode mesin baru tidak boleh dibuat di iOS | ISO di aplikasi hanya dipakai untuk data; hash program boot harus sama dengan yang dirakit | Selesai |
| 6 | SideStore dengan akun gratis tidak menjamin entitlement iCloud | Pengguna memilih sendiri folder di iCloud Drive | Selesai, belum teruji di perangkat |
| 7 | `bal` tidak dikenali sebagai pemanggilan fungsi oleh recompiler | Tidak ditambal. Game umumnya memakai `jal`; kalau muncul, tambahkan alamat kembalinya ke `entry_points` | Terbuka |
| 8 | Dekoder video FFmpeg dimatikan | Cutscene video tampil sebagai frame pengganti | Terbuka |
| 9 | GS dan VU1 berjalan di CPU; upstream sendiri menyebut performanya sangat buruk | Ukur di perangkat dulu, lalu pertimbangkan backend Metal | Terbuka, risiko terbesar |
| 10 | Overlay atau program kedua di disc belum didukung alur satu ELF | Periksa isi disc setelah impor pertama | Belum diketahui |
| 11 | `GameLibrary` dan `SaveManager` memakai `ObservableObject` tanpa `import Combine` | Import ditambahkan | Selesai |
| 12 | XcodeGen mengisi versi aplikasi dengan `1.0` tetap | Versi diambil dari `project.yml` | Selesai |

## Fitur di mockup

| Diminta | Kondisi sekarang |
| --- | --- |
| Skala 1x sampai 4x | Berfungsi untuk keluaran layar. Render internal tetap resolusi PS2. |
| 30 / 60 FPS | Mengatur laju tampilan. Logika game tetap mengikuti disc (PAL 50 Hz). |
| FXAA, deinterlace, kejelasan HUD, penguat warna | Ada sebagai shader |
| SMAA, anisotropic, akurasi blending | Tidak ada di rasterizer; ditulis apa adanya di launcher |
| Tekstur AI, cutscene AI | Tidak ada |
| Quick Resume | Melanjutkan sesi yang masih di memori. Bukan save state. |
| Tombol sentuh, pindah dan ubah ukuran, haptic, gyro, controller | Ada |
| Getaran dari game | Runtime tidak meneruskan perintah motor |
| Impor dan ekspor `.ps2`, cadangan otomatis, pulihkan save | Ada |
| Cadangan ke iCloud Drive | Lewat folder yang dipilih pengguna |

Ikon, gambar banner, dan logo dipotong dari gambar yang diberikan pemilik repo. Gambar banner bisa diganti dari Foto di perangkat masing-masing. Opsi mockup yang belum didukung mesin tetap tampil, tetapi redup dan tidak bisa dinyalakan.

## Bukti

`tests/run.py`, clang 18 di Linux x86-64: lima kelompok lulus.

- `session`: program uji MIPS direkompilasi, menghitung warna dengan integer dan FPU, menggambar lewat DMA/GIF/GS, lalu piksel hasilnya dicek. Timing PAL, jeda, lanjut, berhenti, dan sesi kedua ikut diuji.
- `disc`: ekstraksi dibandingkan byte demi byte, disc terpotong dan nama file berbahaya ditolak, header dirusak satu per satu.
- `card`: ekspor lalu impor `.ps2`, termasuk file yang melewati batas satu cluster FAT.
- `audio`, `sha`: mixer, pad, dan SHA-256.

ARM64 melalui qemu: empat kelompok lulus. Pada `session` gambarnya benar, tetapi pengujian laju gagal karena emulasi terlalu lambat (12,5 Hz), sehingga jeda dan restart belum teruji di ARM64.

Engine tanpa game juga dikompilasi dan di-link sebagai program macOS arm64 dengan Zig 0.14.1 (header Darwin dan libc++), tanpa error. Ini belum sama dengan SDK iOS.

Seluruh kode Swift lolos pemeriksaan tipe memakai Swift 6.0.3 dengan tiruan SwiftUI, UIKit, dan MetalKit. Tiruan itu ditulis tangan, jadi perbedaan dengan SDK Apple masih mungkin ada. CI menjalankan launcher di simulator iPhone dan iPad dan menyimpan screenshot-nya. Shader Metal dan pemakaian di perangkat fisik **belum** diverifikasi. Rilis di GitHub hanya dibuat kalau build Xcode di CI lulus.

## Urutan kerja berikutnya

1. Pastikan workflow **Build** hijau dan IPA launcher terbuka di perangkat.
2. Rakit IPA pribadi dari disc, dengan peta fungsi Ghidra.
3. Kejar boot, lalu menu, lalu pertarungan pertama, dengan `engine.log` sebagai panduan.
4. Ukur kecepatan VU1 dan GS di perangkat. Dari angka itu baru diputuskan perlu tidaknya backend Metal.
5. Aktifkan FFmpeg untuk video.
