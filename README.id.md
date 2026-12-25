<div align="center">

# Freedom (FreedomOsu2026)

**Mpd internal osu! untuk osu!stable (Legacy x86) & osu!lazer (x64)** — pengubah difficulty realtime, aimbot manusiawi ala pen tablet/mouse, relax manusiawi dengan kontrol akurasi, PP counter, dan lainnya.

> Dilanjutkan dari [Ciremun/freedom](https://github.com/Ciremun/freedom).

🌐 **Bahasa / Language:** [English](README.md) | **Bahasa Indonesia**

![Platform](https://img.shields.io/badge/Windows_8.1+-0078D6?style=for-the-badge&logo=windows&logoColor=white)
![Mode](https://img.shields.io/badge/Mode%20--%20osu!-E3619B?style=for-the-badge&logo=osu&logoColor=white)
![Clients](https://img.shields.io/badge/Clients-osu!stable%20%26%20osu!lazer-8A2BE2?style=for-the-badge)

> [!WARNING]  
> Status: Unknown (Tidak diketahui). Gunakan dengan risiko Anda sendiri — mod ini memodifikasi memori dan input game secara runtime.

</div>

---

## Cara Menggunakan

1. Jalankan **osu!** (`osu!.exe`).
2. Jalankan injector pilihan Anda atau gunakan injector bawaan (`injector-legacy.exe` untuk osu!stable atau `injector-lazer.exe` untuk osu!lazer).
3. Menu mod akan muncul di pojok kiri atas jendela osu!. Pengaturan tersimpan otomatis ke file konfigurasi.

### Kontrol

| Tombol / Input | Keterangan |
| :---: | :--- |
| **Klik Kanan** | Membuka / menutup pengaturan |
| **F11** | Menyembunyikan / menampilkan menu mod |

---

## Fitur

- **Difficulty Changer:**
  * Ubah Approach Rate (`AR`), Circle Size (`CS`), Overall Difficulty (`OD`), serta HP Drain (`DR` pada osu!lazer) lengkap dengan kunci nilai
- **Humanized Aimbot (osu!stable & osu!lazer):**
  * **Profil Perangkat & Gaya Main:** Pen Tablet (`Hover` / `Drag`) atau Mouse, kelengkungan poros sendi (`Wrist Aim` / `Arm Aim`), dan orientasi tangan (`Right-Handed` / `Left-Handed`)
  * **Kinematika Alami:** Kurva Kubik Hermite $C^1$ berbasis waktu, aliran *stream* Catmull-Rom kontinu, *Edge Hits*, *Overshoot & Bounce*, serta mikro-tremor tangan
  * **Spinner & Spin Radius:** Masuk ke lintasan `Spin Radius` (`14..65`) secara spiral tangensial tanpa teleportasi, mendukung `Spins Per Minute` serta arah `CW`/`CCW`
  * **Idle Wander:** Gerakan natural saat intro (sebelum circle muncul), jeda break, dan outro sesudah spinner (`Adaptive`, `Always Move`, `Mostly Rest`) lengkap dengan `Wander Speed` dan `Rest Chance`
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
  * Pengaturan ukuran font UI & teks status Discord RPC kustom

---

## Cara Build

### Persyaratan

* Visual Studio / MSVC Build Tools (`x64` untuk osu!lazer, `x86` untuk osu!stable)
* Windows SDK
* .NET Framework SDK (untuk modul CLR osu!stable)

### Perintah Kompilasi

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
