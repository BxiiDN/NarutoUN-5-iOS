# NarutoUN5

Launcher iPhone dan iPad untuk menjalankan game PS2 milik Anda sebagai kode ARM64 hasil rekompilasi statis. Target pertama adalah versi PAL *Naruto Shippuden: Ultimate Ninja 5* (serial yang tercatat: SLES-55605).

**Status: game belum bisa dimainkan.** Launcher, importer disc, memory card, dan jalur rekompilasi sudah ada. Kode game harus dirakit dari disc Anda sendiri, dan setelah itu hampir pasti masih perlu perbaikan khusus untuk game ini. Rinciannya ada di [docs/AUDIT.md](docs/AUDIT.md).

## Cara kerjanya

1. Di komputer, `tools/recomp.py` mengubah program boot dari ISO Anda menjadi C++.
2. Kode itu dikompilasi bersama launcher menjadi IPA pribadi.
3. IPA dipasang lewat SideStore, lalu ISO yang sama dipilih di dalam aplikasi untuk data gambar, suara, dan level.

ISO tidak bisa langsung dijalankan dari IPA publik. iOS melarang aplikasi membuat kode mesin baru, jadi kode game harus sudah ada di dalam IPA saat ditandatangani.

Langkah lengkapnya ada di [docs/BUILD.md](docs/BUILD.md).

## Data game dan repo publik

ISO, ELF, modul IRX, save, dan C++ hasil rekompilasi adalah data game atau turunannya. Semuanya tidak boleh ada di repo publik: `.gitignore` menahannya dan CI menolaknya. Hanya folder `private/` yang boleh di-commit, dan hanya selama repo privat.

## Lisensi

GPL-3.0, mengikuti [PS2Recomp](https://github.com/ran-j/PS2Recomp). NarutoUN5 tidak berafiliasi dengan pemegang hak game mana pun, Sony, atau Apple. Ikon aplikasi memakai gambar yang diberikan pemilik repo; nama dan karakter *Naruto* tetap milik pemegang haknya. Ilustrasi latar launcher dibuat khusus untuk proyek ini.
