<div align="center">

# Freedom (FreedomOsu2026)

**Mod internal osu! untuk osu!stable (Legacy x86) & osu!lazer (x64)** — pengubah difficulty realtime, aimbot manusiawi ala pen tablet/mouse dengan perekam gerakan replay, relax manusiawi dengan kontrol akurasi, PP counter, dan lainnya.

> Dilanjutkan dari [Ciremun/freedom](https://github.com/Ciremun/freedom).

🌐 **Bahasa / Language:** [English](README.md) | **Bahasa Indonesia**

![Platform](https://img.shields.io/badge/Windows_8.1+-0078D6?style=for-the-badge&logo=windows&logoColor=white)
![Mode](https://img.shields.io/badge/Mode%20--%20osu!-E3619B?style=for-the-badge&logo=osu&logoColor=white)
![Clients](https://img.shields.io/badge/Clients-osu!stable%20%26%20osu!lazer-8A2BE2?style=for-the-badge)
![Lazer](https://img.shields.io/badge/osu!lazer-2026.1223.1.0_Dynamic_IL-success?style=for-the-badge)

> [!WARNING]  
> Status: FreedomOsu2026. Gunakan dengan risiko Anda sendiri — mod ini memodifikasi memori dan input game secara runtime.

</div>

---

## Pembaruan Terbaru

- **Dynamic IL Patching untuk osu!lazer (`2026.1223.1.0`):** Memperbaiki crash `0xc0000005` akibat salah baca `METADATA_HEADER` di `sharp.cpp` (pembacaan `stream_count` setelah `VersionLength` ter-align, masking pointer x64, dan validasi batas ukuran). Aimbot, Relax, Difficulty, Timewarp, dan Replay Recorder kini me-resolve seluruh token metadata, `local_sig`, IL asli, dan tabel EH secara **dinamis saat runtime** tanpa hardcode token lama.
- **Replay Motion Recorder & Style Mimic:** Merekam pergerakan kursor secara otomatis saat menonton replay (atau opsional autoplay) ke folder `freedom_replays/` dalam format `.frec` (dan opsional `.csv`) dengan penamaan `<Artist - Title [Difficulty]> +<Mods> - <Player> (<YYYYMMDD_HHMMSS>)`, lengkap dengan **Style Mimic** (`Blend %`) dan **Follow Recorded Path** otomatis per beatmap.
- **Paritas Aimbot DT / NoMod / HT:** Membaca kecepatan clock gameplay asli di osu!lazer (`MasterGameplayClockContainer` → `get_Rate`) sehingga Double Time (`1.50x`), NoMod (`1.00x`), dan Half Time (`0.75x`) memiliki kurva pergerakan kontinu yang sama halusnya, lengkap dengan overshoot berbasis kecepatan dan peluruhan momentum $C^1$.
- **Idle Bot Baru & Perbaikan Map Pelan:** Mengganti gerakan jeda template dengan engine gerakan intro/break/outro multi-pola (`idle_bot.h`), menghilangkan loncatan pada beatmap lambat, serta otomatis menghentikan aimbot dan melepas kursor saat game di-pause atau muncul *resume overlay*.
- **Auto-Hide Menu & Perbaikan Hotkey Lazer:** Menambahkan opsi **Auto-Hide Menu Saat Main** (muncul lagi otomatis saat Pause / keluar ke Menu). Di osu!lazer, tombol hide/show diganti ke **`F7` / `Insert`** agar tidak bentrok dengan Fullscreen (`F11`).
- **Script Build Sekali Klik (`build.bat`):** Menu interaktif dan mode CLI yang otomatis mendeteksi Visual Studio Build Tools, mengompilasi `nob.exe` bila belum ada, dan membangun target x64 (`lazer`) / x86 (`legacy`) secara terpisah dan aman.

---

## Cara Menggunakan

1. Jalankan **osu!** (`osu!.exe`).
2. Jalankan injector pilihan Anda atau gunakan injector bawaan (`injector-legacy.exe` untuk osu!stable atau `injector-lazer.exe` untuk osu!lazer).
3. Menu mod akan muncul di pojok kiri atas jendela osu!. Pengaturan tersimpan otomatis ke `config.ini` / `imgui.ini`.

### Kontrol

| Tombol / Input | Klien | Keterangan |
| :---: | :---: | :--- |
| **Klik Kanan** | Keduanya | Membuka / menutup pengaturan tab |
| **F7** / **Insert** | osu!lazer | Menyembunyikan / menampilkan menu mod (menghindari bentrok `F11` Fullscreen) |
| **F11** | osu!stable (Legacy) | Menyembunyikan / menampilkan menu mod |
| **Auto-Hide Saat Main** | Keduanya | Otomatis menyembunyikan bar & menu ketika gameplay berlangsung |

---

## Fitur

- **Difficulty Changer:**
  * Ubah Approach Rate (`AR`), Circle Size (`CS`), Overall Difficulty (`OD`), serta HP Drain (`DR` pada osu!lazer) lengkap dengan kunci nilai
- **Humanized Aimbot (osu!stable & osu!lazer):**
  * **Profil Perangkat & Gaya Main:** Pen Tablet (`Hover` / `Drag`) atau Mouse, kelengkungan poros sendi (`Wrist Aim` / `Arm Aim`), dan orientasi tangan (`Right-Handed` / `Left-Handed`)
  * **Kinematika Alami & Paritas Tempo:** Kurva Kubik Hermite $C^1$ berbasis waktu, aliran *stream* Catmull-Rom kontinu, konsistensi kehalusan antara DT/NoMod/HT, *Edge Hits*, *Overshoot & Bounce* berbasis kecepatan, serta mikro-tremor tangan
  * **Spinner & Spin Radius:** Masuk ke lintasan `Spin Radius` (`14..65`) secara spiral tangensial tanpa teleportasi, mendukung `Spins Per Minute` serta arah `CW`/`CCW`
  * **Idle Bot / Wander:** Gerakan natural multi-pola saat intro (sebelum circle muncul), jeda break, dan outro sesudah spinner (`Adaptive`, `Always Move`, `Mostly Rest`) lengkap dengan `Wander Speed` dan `Rest Chance`
  * **Aman Saat Pause & Resume Overlay:** Otomatis berhenti mengambil alih kursor dan melepas mouse saat game dijeda (osu!lazer)
- **Replay Motion Recorder & Mimic (osu!stable & osu!lazer):**
  * **Perekaman Replay Otomatis:** Mencatat lintasan kursor saat menonton replay (dan opsional Autoplay) ke folder `freedom_replays/` (`.frec` + opsional `.csv`, otomatis di-ignore Git)
  * **Penamaan File Informatif:** Menyertakan artis, judul lagu, tingkat kesulitan, mods, nama player, dan waktu rekaman
  * **Replay Style Mimic:** Meniru karakter gaya main rekaman (lengkungan, overshoot, kecepatan, tremor, dan perangkat/grip) dengan pengaturan `Blend %`
  * **Follow Recorded Path:** Memuat otomatis rekaman beatmap yang sama lengkap dengan pengaturan `Time Offset (ms)`
- **Humanized Relax (osu!stable & osu!lazer):**
  * Mode `SingleTap` & `Alternate` lengkap dengan `Humanize Alternate` (campuran SingleTap) dan `Auto-Alt Streams`
  * Timing Spread variabel (~UR), Timing Offset (`±20 ms`), durasi `Key Hold`, `Nerve Timing Drift`, `Check Cursor Position`, `Auto-Hold Sliders & Spinners`, dan `Simulate Key Overlay` (Lazer)
  * **Humanize Accuracy (`300 / 100 / 50 / Miss`):** Slider persentase terpisah untuk **100 (Ok)**, **50 (Meh)**, dan **Miss** berbasis jendela OD beatmap (mendukung `HR`/`EZ`), pilihan **Error Direction** (`Natural Mix`, `Early`, `Late`), estimasi akurasi langsung, dan cooldown anti-*Notelock*
- **PP Counter Overlay (osu!stable):**
  * HUD ringan yang dapat dipindah & diubah ukurannya dengan pilihan tema, transparansi, info map, acc/UR, hit counts, maupun mode angka PP saja
- **Timewarp & Mods:**
  * Pengatur kecepatan Timewarp
  * Score Multiplier, Unmod Flashlight, Unmod Hidden (osu!stable)
  * Replay Copy (`HR`, Replay Keys/Aim saja, dan unduh replay leaderboard di osu!stable)
- **Lain-lain (Misc):**
  * Auto-hide menu saat bermain, pengaturan ukuran font UI, dan teks status Discord RPC kustom

---

## Cara Build

### Persyaratan

* Visual Studio / MSVC Build Tools (`x64` untuk osu!lazer, `x86` untuk osu!stable)
* Windows SDK
* .NET Framework SDK (untuk modul CLR osu!stable)

### Opsi 1: Memakai `build.bat` (Direkomendasikan)

Klik dua kali **`build.bat`** untuk membuka menu interaktif, atau jalankan lewat Command Prompt:

```bat
build.bat lazer       :: Build freedom-lazer.dll (x64) + injector-lazer.exe
build.bat legacy      :: Build freedom-legacy.dll (x86) + injector-legacy.exe
build.bat all         :: Build keduanya berurutan (lazer lalu legacy)
build.bat lazer-run   :: Build osu!lazer lalu langsung jalankan injector
build.bat clean       :: Bersihkan file sementara *.obj
```

Flag opsional: `debug`, `rebuild`, `console` (contoh: `build.bat lazer debug console`).

### Opsi 2: Manual (`nob.exe`)

Pertama compile tool `nob.exe` dari Developer Command Prompt:

```bat
cl.exe nob.c
```

**Build osu!lazer (x64 — jalankan di `vcvars64.bat`):**

```bat
nob.exe -lazer
```

Menghasilkan `freedom-lazer.dll` dan `injector-lazer.exe`.

**Build osu!stable / Legacy (x86 — jalankan di `vcvars32.bat`):**

```bat
nob.exe -legacy
```

Menghasilkan `freedom-legacy.dll` dan `injector-legacy.exe`.

> [!NOTE]
> Jalankan build `-lazer` dan `-legacy` secara berurutan (jangan bersamaan), karena target `-legacy` menghapus file `*.obj` bersama sebelum mengompilasi target `x86`.

Untuk melihat opsi build lainnya:

```bat
nob.exe -help
```

---

## Kredit & Pustaka

* [Ciremun/freedom](https://github.com/Ciremun/freedom)
* [Dear ImGui](https://github.com/ocornut/imgui)
* [MinHook](https://github.com/TsudaKageyu/minhook)
* [stb](https://github.com/nothings/stb)
* [nob.h](https://github.com/tsoding/nob.h)
* [pattern.h](https://github.com/Ciremun/freedom/blob/6c0ebbc374dc34ff8925b1758d01ed5911e9fc47/vendor/pattern.h)
