# Audit teknis

Diperiksa 30 dan 31 Desember 2026 pada PS2Recomp commit `d21b8ac`.

## Kesimpulan

Game PAL SLES-55605 sudah direkompilasi dan berjalan di PC (Linux x86-64) lewat `port_play`: logo, video pembuka, layar judul, menu, pilih karakter, pilih arena, dan pertarungan melawan komputer tampil benar dan menerima input. Menu dan video berjalan pada kecepatan penuh. Pertarungan juga, kecuali beberapa detik berefek berat yang memakan sekitar 1,5 detik waktu nyata per detik game (prosesor 16 utas).

Yang belum diuji: perangkat iOS, permainan yang panjang, dan sebagian besar mode cerita. Sebutan playable untuk iPhone dan iPad belum bisa dipakai sebelum itu dilakukan.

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
| 8 | Dekoder video FFmpeg dimatikan | Dekoder MPEG-2 sendiri (`port_mpeg2.h`) memutar video game tanpa FFmpeg | Selesai, terlihat benar di PC |
| 9 | GS dan VU1 berjalan di CPU; upstream sendiri menyebut performanya sangat buruk | Interpreter VU1 cepat, rasterizer vektor, dan utas terpisah untuk VIF1/VU1, paket GIF, dan gambar. Satu detik pertarungan turun dari 13–17 detik menjadi sekitar 1 detik di PC | Selesai di PC, belum diukur di perangkat |
| 10 | Kode pertarungan, cerita, dan menu lain ada di tiga overlay (`BTL.BIN`, `ADV.BIN`, `ETC.BIN`) yang dimuat ke alamat yang sama | Overlay ikut direkompilasi; runtime memilih kode sesuai isi memori | Selesai |
| 11 | `GameLibrary` dan `SaveManager` memakai `ObservableObject` tanpa `import Combine` | Import ditambahkan | Selesai |
| 12 | XcodeGen mengisi versi aplikasi dengan `1.0` tetap | Versi diambil dari `project.yml` | Selesai |

## Masalah yang muncul saat game dijalankan

Semua perbaikan runtime ada di `Engine/patches/`.

| Bagian | Masalah | Perbaikan |
| --- | --- | --- |
| Rekompilasi | Program boot tidak punya tabel section, sehingga kode dan data tercampur | `tools/codemap.py` mencari rentang kode, tabel pointer fungsi, dan pemanggilan antar-overlay |
| Rekompilasi | `jalr` diperlakukan sebagai lompatan biasa | Dianggap pemanggilan fungsi |
| Disc | Game membaca lewat nomor sektor, sedangkan importer hanya menyimpan file | Letak file disimpan di `.port-layout`; sisi EE dan IOP memakai nomor sektor yang asli |
| IOP | Pembacaan satu sektor penuh ditolak kalau ujungnya melewati alokasi; `ioman` tidak bisa membuka file di disc | Dibaca seperti di hardware; `open`, `read`, `lseek`, dan `close` dibuat |
| Kernel | `VF0` kosong di thread selain thread utama, sehingga gambar 3D dari thread itu gepeng | Diisi (0, 0, 0, 1) di setiap konteks baru |
| Kernel | Stack callback habis atau tertimpa stack utama; thread yang saling menunggu memperlambat game | Stack dipakai ulang dan diberi jarak; waktu game maju saat thread menganggur |
| Memori | Runtime gagal mengalokasikan paketnya sendiri setelah game mengambil seluruh heap | Cadangan di area kernel |
| SDK | `sceGsSetDefDBuff` membaca argumen dari tempat yang salah; pad bertekanan melaporkan ID yang salah | Mengikuti ABI EE; ID 0x79 |
| Video | Jenis stream, callback yang ditolak, dan akhir film di `sceMpeg` salah | Diperbaiki, dengan dekoder MPEG-2 sendiri |
| VIF1, DMA | `DIRECT` yang terpotong antar-transfer hilang; `MADR` dan `QWC` tidak diperbarui di akhir rantai | Dilanjutkan di transfer berikutnya; register diperbarui |
| VU0 | `VLQI`, `VSQI`, `VLQD`, `VSQD`, `VILWR`, dan `VISWR` memakai RAM utama | Memakai memori VU0 |
| VU1 | `MAX` dan `MINI` mengubah nilai yang bukan bilangan pecahan biasa | Membandingkan bit mentah |
| GS | Uji kedalaman saat `ZTE=0` | Mengikuti perilaku hardware |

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

`tests/run.py`, clang 18 di Linux x86-64: dua belas kelompok lulus, ditambah pemeriksaan `codemap`.

- `session`: program uji MIPS direkompilasi, menghitung warna dengan integer dan FPU, menggambar lewat DMA/GIF/GS, lalu piksel hasilnya dicek. Timing PAL, jeda, lanjut, berhenti, dan sesi kedua ikut diuji.
- `disc`: ekstraksi dibandingkan byte demi byte, disc terpotong dan nama file berbahaya ditolak, header dirusak satu per satu.
- `card`: ekspor lalu impor `.ps2`, termasuk file yang melewati batas satu cluster FAT.
- `audio`, `sha`: mixer, pad, dan SHA-256.
- `overlay`, `gif`, `film`: pemilihan kode overlay, paket VIF1 yang terpotong di semua posisi, dan dekoder MPEG-2.
- `vu1`: 6.000 program acak memberi hasil yang sama di interpreter VU1 cepat dan interpreter per siklus, termasuk jumlah siklusnya.
- `unpack`: 20.000 perintah `UNPACK` acak lewat jalur cepat dan jalur umum.
- `raster`, `raster-threads`: gambar acak yang sama, sekali dengan satu utas dan sekali dengan semua utas. Isi memori video harus identik.

Tes bawaan PS2Recomp juga dijalankan terhadap runtime yang sudah dipatch. Dengan satu utas gambar, 540 dari 543 lulus. Tiga sisanya memang bertentangan dengan patch di repo ini:

- satu tes mengandaikan `jalr` bukan pemanggilan fungsi;
- dua tes mengandaikan data gambar boleh menyusul `DIRECT` tanpa kode VIF baru. Game ini mengirim satu gambar lewat banyak `DIRECT`, dan itu yang diikuti.

Dengan enam utas, 516 lulus. Tambahan 24 kegagalan itu tes GS yang membaca memori video langsung sebelum antrean gambar selesai; semuanya lulus kalau penggabungan gambar saat depth mati dinonaktifkan. Runtime sendiri membaca lewat antrean, jadi game tidak terpengaruh. Suite ini belum termasuk `tests/run.py` karena butuh unduhan tambahan.

Dua pemeriksaan berikut dilakukan sebelum patch 0002–0007 dan belum diulang. Setelah patch, kode ARM64 baru diperiksa sintaksnya saja.

ARM64 melalui qemu: empat kelompok lulus. Pada `session` gambarnya benar, tetapi pengujian laju gagal karena emulasi terlalu lambat (12,5 Hz), sehingga jeda dan restart belum teruji di ARM64.

Engine tanpa game juga dikompilasi dan di-link sebagai program macOS arm64 dengan Zig 0.14.1 (header Darwin dan libc++), tanpa error. Ini belum sama dengan SDK iOS.

Seluruh kode Swift lolos pemeriksaan tipe memakai Swift 6.0.3 dengan tiruan SwiftUI, UIKit, dan MetalKit. Tiruan itu ditulis tangan, jadi perbedaan dengan SDK Apple masih mungkin ada. CI menjalankan launcher di simulator iPhone dan iPad dan menyimpan screenshot-nya. Shader Metal dan pemakaian di perangkat fisik **belum** diverifikasi. Rilis di GitHub hanya dibuat kalau build Xcode di CI lulus.

## Urutan kerja berikutnya

1. Pastikan workflow **Build** hijau dan IPA launcher terbuka di perangkat.
2. Rakit IPA pribadi dari disc dan jalankan di perangkat, dengan `engine.log` sebagai panduan.
3. Ukur kecepatan VU1 dan GS di perangkat. Dari angka itu baru diputuskan perlu tidaknya backend Metal.
4. Mainkan mode cerita dan semua karakter untuk mencari fungsi yang terlewat.
