# NarutoUN5

Launcher iPhone dan iPad untuk menjalankan game PS2 milik Anda sebagai kode ARM64 hasil rekompilasi statis. Target pertama adalah versi PAL *Naruto Shippuden: Ultimate Ninja 5* (serial yang tercatat: SLES-55605).

**Status: game berjalan di PC, belum diuji di iPhone atau iPad.** Hasil rekompilasi sudah melewati menu, adegan pembuka mode cerita, dan beberapa pertarungan penuh di Linux. Kode game harus dirakit dari disc Anda sendiri. Kecepatan dan kestabilan di perangkat belum diketahui. Rinciannya ada di [docs/AUDIT.md](docs/AUDIT.md).

## Cara kerjanya

1. Di komputer, `tools/recomp.py` mengubah program boot dari ISO Anda menjadi C++.
2. Kode itu dikompilasi bersama launcher menjadi IPA pribadi.
3. IPA dipasang lewat SideStore, lalu ISO yang sama dipilih di dalam aplikasi untuk data gambar, suara, dan level.

ISO tidak bisa langsung dijalankan dari IPA publik. iOS melarang aplikasi membuat kode mesin baru, jadi kode game harus sudah ada di dalam IPA saat ditandatangani.

Langkah lengkapnya ada di [docs/BUILD.md](docs/BUILD.md).

## Data game dan repo publik

ISO, ELF, modul IRX, save, dan C++ hasil rekompilasi adalah data game atau turunannya. Semuanya tidak boleh ada di repo publik: `.gitignore` menahannya dan CI menolaknya. Hanya folder `private/` yang boleh di-commit, dan hanya selama repo privat.

## Lisensi

GPL-3.0, mengikuti [PS2Recomp](https://github.com/ran-j/PS2Recomp). NarutoUN5 tidak berafiliasi dengan pemegang hak game mana pun, Sony, atau Apple. Ikon, gambar banner, dan logo di launcher dipotong dari gambar yang diberikan pemilik repo; nama, logo, dan karakter *Naruto* tetap milik pemegang haknya.
