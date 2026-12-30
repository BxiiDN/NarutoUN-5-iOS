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

### Peta fungsi dari Ghidra

Tanpa peta, batas fungsi ditebak otomatis. Itu cukup untuk percobaan pertama, tetapi game ritel biasanya butuh peta yang lebih akurat. Jalankan `third_party/PS2Recomp/ps2xRecomp/tools/ghidra/ExportPS2Functions.java` di Ghidra, lalu tambahkan `--toml game.toml --csv game.csv` ke perintah di atas.

## 3. Pasang dengan SideStore

1. Simpan IPA ke aplikasi File di iPhone atau iPad.
2. Di SideStore buka **My Apps**, tekan **+**, lalu pilih IPA. SideStore yang menandatanganinya.
3. Buka NarutoUN5, tekan **Pilih ISO**, dan pilih ISO yang sama dengan yang dipakai saat merakit. Sediakan ruang sebesar ISO ditambah 500 MB. ISO asli boleh dihapus setelah impor selesai.

Dengan Apple ID gratis, tanda tangan berlaku 7 hari dan harus disegarkan di SideStore.

## 4. Kalau game berhenti

`engine.log` dan `engine.previous.log` ada di folder NarutoUN5 di aplikasi File. Baris yang paling berguna:

| Log | Artinya |
| --- | --- |
| `No exact recompiled function` | Ada awal fungsi yang terlewat. Tambahkan ke `entry_points` di TOML, atau pakai peta Ghidra. |
| `Unimplemented PS2 stub called` | Fungsi SDK PS2 yang belum dibuat di runtime. |
| `[Syscall TODO]` | Panggilan sistem yang belum dibuat. |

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
