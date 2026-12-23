<p align="center"><img src="docs/img/hero.png" width="920" alt="Three screens of JamesDSP for Windows: the effects, the multimodal equalizer and the graphic equalizer"></p>

<p align="center"><b>English</b> · <a href="README.es.md">Español</a></p>

# JamesDSP for Windows

The [JamesDSP](https://github.com/james34602/JamesDSPManager) audio engine for everything that sounds on a Windows PC, with the
interface of the mobile app by Tim Schneeberger (ThePBone),
[RootlessJamesDSP](https://github.com/timschneeb/RootlessJamesDSP). Presets and backups move between the phone and the PC.

- **Effects:** limiter, compander, dynamic bass, FIR/IIR equalizer, parametric and graphic equalizer with AutoEQ search, ViPER-DDC,
  convolver, Liveprog scripts with editor, tube, stereo width, crossfeed and reverb.
- **One profile per output**, tray icon, light and dark themes, and the 42 languages of the
  mobile app (the texts that only exist on Windows are in English and Spanish).

## Two ways to process the sound

| | Integrated | Capture |
| --- | --- | --- |
| How | An effect inside the Windows audio engine | Records one output, processes it and plays it on another |
| Administrator | Once, to install the effect | Never |
| Delay | Adds no buffer of its own (not measured yet) | About 40 ms |
| Needs | Nothing else | Two outputs, for example a virtual cable and your headphones |

Integrated mode turns off **protected audio**, the part of Windows that only lets the audio engine load effects signed by Microsoft,
because this one is not signed. The program says so before doing it, and turns it on again when the effect leaves the last output.
Programs that take an output in exclusive mode are not processed.

## Install

Windows 11, 64 bits, Intel or AMD. It should also work on Windows 10 (2004 or later), not tested yet.

1. Download `JamesDSP-*-windows-x64-setup.exe` from the [latest release](https://github.com/the-cave-dweller/jamesdsp-windows/releases/latest).
2. Open it. It installs the program for your user and adds it to the Start menu, without administrator permission.
   Without installing: download `JamesDSP-*-windows-x64.zip`, unzip it and run `JamesDSP.exe` from the folder.
3. Choose a mode in the first screen.

The files are not signed, so SmartScreen may ask for confirmation. To remove it: **Settings › Apps › JamesDSP › Uninstall**, which also
takes the effect out of your outputs.

## Build

Visual Studio 2022 Build Tools with C++, CMake and Ninja, from an x64 developer prompt:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
```
```bash
cmake --build build
```

The program ends up in `build/dist/JamesDSP`. There is nothing to download.

| Folder | What it has |
| --- | --- |
| `engine/` | libjamesdsp for MSVC ([changes](engine/UPSTREAM.md)) and the wrapper that both modes share |
| `apo/` | The effect that Windows loads |
| `app/` | The program: capture, installer of the effect, window |
| `ui/` | The interface. Open it in a browser to work on it: it uses a stand-in for the program |

## Credits and license

Engine: James Fung. Interface, icons, texts and translations: Tim Schneeberger and the translators of RootlessJamesDSP. Headphone data:
[AutoEq](https://github.com/jaakkopasanen/AutoEq) by Jaakko Pasanen. This port is not an official release of any of them. GPL-3.0.
