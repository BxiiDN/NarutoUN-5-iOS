# Membangun dan memasang

Anda butuh dump disc PAL milik sendiri dalam format ISO. File CHD atau CSO harus diubah ke ISO dulu.

## 1. Coba launcher saja

Unduh `NarutoUN5-launcher.ipa` dari rilis terbaru di halaman [Releases](https://github.com/BxiiDN/NarutoUN-5-iOS/releases). IPA ini tidak berisi game, jadi tombol *Pilih ISO* tidak aktif.

## 2. Rakit IPA dengan game

### Lewat repo privat (tanpa Mac)

1. Pakai repo ini kalau sudah **privat**. Kalau tidak, buat repo GitHub privat baru dan salin isinya ke sana. Jangan memakai fork, karena fork dari repo publik juga publik.
2. Di komputer (Windows, Linux, atau macOS) yang punya Python 3 dan Git:

   ```bash
   python3 tools/recomp.py --iso /path/ke/disc.iso --title "Judul di launcher" --prepare-private
   git add -f private
   git commit -m "Data rakitan pribadi"
   git push
   ```

3. Workflow **Build** di repo privat merekompilasi game dan menerbitkan `NarutoUN5-pribadi.ipa` di halaman Releases repo itu. Menit macOS di repo privat memotong kuota GitHub Actions Anda.

### Di Mac

```bash
brew install cmake ninja xcodegen
python3 tools/recomp.py --iso /path/ke/disc.iso --title "Judul di launcher"
tools/build_ios.sh
```

### Di Linux atau WSL, tanpa Mac dan tanpa GitHub Actions

Engine ada di `PortEngine.framework` di dalam aplikasi. Engine berisi game bisa dikompilasi di komputer sendiri, lalu disisipkan ke IPA launcher dari halaman Releases. Data game tidak meninggalkan komputer Anda. Cara ini **belum diuji di perangkat**.

1. Pasang clang 18, lld 18, cmake, dan ninja. Unduh [Zig 0.13.0](https://ziglang.org/download/) untuk Linux x86-64 dan buka arsipnya. Zig tidak dijalankan; yang dipakai hanya berkas header Apple di dalamnya.
2. Jalankan:

   ```bash
   python3 tools/recomp.py --iso /path/ke/disc.iso --title "Judul di launcher"
   tools/build_game_linux.sh /path/ke/zig-linux-x86_64-0.13.0
   python3 tools/add_game.py NarutoUN5-launcher.ipa build/ios-linux/PortEngine.framework NarutoUN5-pribadi.ipa
   ```

Launcher dan engine harus berasal dari versi repo yang sama.

### Overlay

Sebagian kode game ini tidak ada di program boot, melainkan di file overlay (`BTL.BIN`, `ADV.BIN`, `ETC.BIN`) yang dimuat bergantian ke alamat yang sama. Dengan `--iso`, `recomp.py` mencari dan merekompilasinya sendiri; `--prepare-private` ikut menyalinnya ke `private/overlays/`. Kalau memakai `--elf`, tambahkan `--overlay FILE` untuk tiap overlay.

### Peta fungsi dari Ghidra

Tanpa peta, batas fungsi dihitung otomatis oleh `tools/codemap.py`. Untuk SLES-55605 itu cukup untuk menu, video, dan pertarungan. Kalau game lain butuh peta yang lebih akurat, jalankan `third_party/PS2Recomp/ps2xRecomp/tools/ghidra/ExportPS2Functions.java` di Ghidra, lalu tambahkan `--toml game.toml --csv game.csv` ke perintah di atas.

## 3. Pasang dengan SideStore

1. Simpan IPA ke aplikasi File di iPhone atau iPad.
2. Di SideStore buka **My Apps**, tekan **+**, lalu pilih IPA. SideStore yang menandatanganinya.
3. Buka NarutoUN5, tekan **Pilih ISO**, dan pilih ISO yang sama dengan yang dipakai saat merakit. Sediakan ruang sebesar ISO ditambah 500 MB. ISO asli boleh dihapus setelah impor selesai.

Dengan Apple ID gratis, tanda tangan berlaku 7 hari dan harus disegarkan di SideStore.

ISO yang diimpor dengan versi lama harus diimpor ulang satu kali: importer sekarang juga menyimpan letak file di disc (`.port-layout`), yang dibutuhkan game ini untuk membaca datanya.

## 4. Kalau game berhenti

`engine.log` dan `engine.previous.log` ada di folder NarutoUN5 di aplikasi File. Baris yang paling berguna:

| Log | Artinya |
| --- | --- |
| `No exact recompiled function` | Ada awal fungsi yang terlewat. Tambahkan ke `entry_points` di TOML, atau pakai peta Ghidra. |
| `Unimplemented PS2 stub called` | Fungsi SDK PS2 yang belum dibuat di runtime. |
| `[Syscall TODO]` | Panggilan sistem yang belum dibuat. |

### Menjalankan game di PC

`port_play` menjalankan game yang sudah direkompilasi tanpa jendela dan menyimpan satu gambar tiap detik game. Ini cara tercepat untuk mencari masalah tanpa iPhone. Contoh di Linux:

```bash
tools/fetch_upstream.sh
python3 tools/recomp.py --iso disc.iso
cmake -S Engine -B build/game -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DPORT_BUILD_TESTS=ON
cmake --build build/game --target port_play
build/game/port_play extract disc.iso build/disc
build/game/port_play run build/disc disc.iso build/out 60 4:cross 20:start 24:start
```

Angka di depan tombol adalah detik menurut waktu game. Gambar, video, dan salinan memori yang dihasilkan adalah data game, jadi jangan dibagikan.

| Variabel | Guna |
| --- | --- |
| `PORT_THREADS=5` | Mencatat keadaan semua thread game tiap 5 detik |
| `PORT_RAM=FILE` | Dipakai bersama `PORT_THREADS`: ikut menyimpan isi memori game ke file |
| `PS2X_GS_THREADS=1` | Menggambar dengan jalur sederhana satu utas, sebagai pembanding kalau gambar salah |
| `PS2X_VU1_ASYNC=0`, `PS2X_GS_ASYNC=0` | Mematikan utas VU1, atau semua utas grafis |
| `PS2X_GS_STATS=1` | Mencatat waktu dan beban rasterizer |

Perbaikan khusus game ditulis sebagai file `.cpp` di `Engine/overrides/` memakai `PS2_REGISTER_GAME_OVERRIDE`.

## Rilis otomatis

Setiap push ke `main` yang lulus semua pemeriksaan menjadi rilis baru bernama `v<versi>-build.<nomor>`. Push yang hanya mengubah file `.md` tidak membangun apa pun. Untuk membangun ulang tanpa push, buka **Actions**, pilih **Build**, lalu **Run workflow**.

- Kalau `private/boot.elf` ada di repo privat, IPA yang dirilis berisi game. Tanpa itu, isinya launcher saja.
- IPA berisi game hanya dirilis selama repo privat. Jangan pernah menjadikan repo itu publik, karena rilis dan riwayat Git ikut terbuka.
- Naikkan `MARKETING_VERSION` di `project.yml` kalau ingin nomor versi baru.

## Menjalankan test

```bash
python3 tests/run.py     # Linux; butuh clang, lld, cmake, ninja
```

Test memakai program kecil buatan sendiri di `tests/fixture/`, bukan game.
