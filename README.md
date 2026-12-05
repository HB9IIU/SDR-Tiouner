# SDR-Tiouner

A receiver for the QO-100 wideband transponder that decodes several DVB-S/S2 channels at the same time from one SDR radio and shows the pictures in a web browser. I wrote it as a software alternative to the MiniTiouner, mainly for my own use, and I'm sharing it in case it is useful to somebody else.

![The receiver page with four stations locked](docs/images/receiver.png)

It is built on top of [OnAir](https://github.com/adswill/OnAir). The receiver itself (demodulation, decoding, the radio drivers) is the work of the OnAir authors, not mine. What I added is the multi-channel web interface and the Windows packaging. See [Credits](#credits).

## What it does

One radio captures the whole transponder (10 Msps, 10490.5 to 10499.5 MHz). Each channel gets its own decoder, up to 10 by default. You open a page in your browser and see the spectrum and a card for every channel with its SNR, MER, level, mode, service name, and the video with audio. The BATC wideband spectrum is shown at the top and you can click on it to tune.

The page follows the band by itself: it puts one channel on the beacon and one on every transmission it sees on the BATC spectrum, and takes a channel away when its station has gone. The **+** button adds a station that was missed. Each station's strength is shown against the beacon, and a station you do not want can be ignored with a tick box. The spectrum can be made compact, so that more cards fit on the screen, and the page can go full screen.

The **Heard** window keeps a log of the stations that were on the air and when, as a list or as a timeline of the day (in `heard.csv` next to the program). The BATC chat is in the page too.

Every running channel is also sent as the untouched transport stream over UDP, so you can open it in VLC or OBS or record it, like with the MiniTiouner. The Record button in the menu does that for you: it writes the stream of every running channel (except the beacon) to a `recordings` folder.

The pages can also be opened from another PC on the same network, see [LAN_VIEWING.md](LAN_VIEWING.md).

## Radios

| | Radio | Notes |
|---|---|---|
| <img src="docs/tested-devices/hackrf.jpg" alt="" width="110"> | HackRF One | Native driver. This is the one I use every day. |
| <img src="docs/tested-devices/sdrplay-rsp2.jpg" alt="" width="110"> | SDRplay RSP | Through the SDRplay API, which you install from SDRplay. I have an RSP2. |
| <img src="docs/tested-devices/airspy-r2.png" alt="" width="110"> | Airspy R2 / Mini | Native driver, 10 Msps. |
| <img src="docs/tested-devices/pluto.jpg" alt="" width="110"> | PlutoSDR | USB or network. The speed of the link decides how much of the band you get. |
| <img src="docs/tested-devices/plutosky.png" alt="" width="110"> | FISHBall-PlutoSky (Z7020-AD9361) | Appears in the list as a PlutoSDR (native driver). Over Ethernet it runs at the full 10 Msps without dropping samples, so you get the whole band. Over its USB connection it ran at only about 5 Msps. |
| <img src="docs/tested-devices/limesdr-mini.jpg" alt="" width="110"> | LimeSDR Mini | Needs USB 3 for the whole band, and the Microsoft Visual C++ Redistributable (x64), which most PCs already have. |
| <img src="docs/tested-devices/rtlsdr-v4.jpg" alt="" width="110"> | RTL-SDR | Only about 2.4 Msps: two channels start by themselves and more can be added, for stations inside the same narrow window. |

If a radio can't deliver 10 Msps you get a narrower window of the band. The page shows which part, and which channels fit in it.

## Requirements

- **Computer:** 64-bit PC, Intel or AMD, with Windows 10 or 11 (processor with AVX2)
- **Processor:** 6 cores or more recommended. Tested successfully with an Intel Core i5-11600K. A 2-core laptop processor managed only 2 stations.
- **Radio:** one of the radios listed under [Radios](#radios). SDRplay also needs the SDRplay API.
- **Reception:** a QO-100 dish with LNB
- **Browser:** any current web browser
- **Internet:** needed for the BATC spectrum, which is used to find the stations

**SDR-Tiouner will not work well with a weak processor**, because every station is decoded in software.

## Getting started

1. Download the latest zip from the [Releases](https://github.com/HB9IIU/SDR-Tiouner/releases) page of this repository. **Extract the whole zip** into a folder of your own (right-click, Extract All). Do not run the program from inside the zip.
2. Run `Start SDR-Tiouner.cmd`. Your browser opens at `http://127.0.0.1:47321`.
3. Choose your radio on the page if it asks, and press **Start receiving** (it also starts by itself after a short countdown).
4. To use the pages from another PC, run `Enable LAN access.cmd` once as administrator.

Without a radio you can try `SDR-Tiouner.exe --demo`, which generates two test carriers.

More details are in [MULTI_RECEIVER.md](MULTI_RECEIVER.md).

## Things you should know

- This is an early version (0.x) of a hobby project. I developed and tested it on Windows, mostly with the HackRF. The other radios got less testing. Please tell me what works and what doesn't.
- Stations are found on the spectrum of BATC's receiver, so a weak station may be listed but not lock on your side.
- This release is for Windows only.
- Closing the last page of the program quits it after 15 seconds, also while it is recording.
- **Updates.** A few seconds after the start, the program asks GitHub which release is the latest. If yours is older, the menu shows "Update x.y.z available", with a link to the release page. It downloads nothing and sends nothing about you. To switch it off, put `check_updates=0` in `multi-receiver.ini`. To update, extract the new zip into a new folder and copy your old `multi-receiver.ini` into it, so that you keep your radio, your measured frequency offsets and your settings. Copy `heard.csv` and `listening.csv` too if you want to keep the list of stations heard.

## If it doesn't work

These are the things I ran into myself:

- **Windows says a DLL is missing** (`libhackrf.dll`, `libwinpthread-1.dll`, `libgcc_s_seh-1.dll`, `libSoapySDR.dll` ...). The program was started without the files that belong to it, usually from inside the zip. Extract the whole zip first and start `Start SDR-Tiouner.cmd` from the extracted folder.
- **The radio is not listed.** Unplug it, wait a few seconds and plug it in again, preferably into a port directly on the PC and not through an unpowered hub. Close every other program that may hold the radio: SDRplay and Airspy can only be used by one program at a time. For an SDRplay the SDRplay API must be installed, and then restart SDR-Tiouner.
- **The radio is listed, but nothing locks and the page says the radio is not delivering samples.** A USB radio sometimes gets stuck, especially after a program was killed instead of closed. Close SDR-Tiouner with the **Close** button on the Receiver page, replug the radio and start again.
- **"No beacon received".** Nothing at all is locking, so look at the dish, the LNB and the cable. The LNB needs its power (about 18 V on many LNBs) from somewhere: SDR-Tiouner does not switch on a bias-T of the radio.
- **The beacon locks, then loses lock, then locks again.** Then the signal is just very close to what the decoder needs (SNR around 5 dB). Try the Gain slider: a weak signal sometimes needs more gain than Auto picks (watch for the red overload badge). The dish and the LNB matter most.
- **The pages do not open from another PC.** Run `Enable LAN access.cmd` as administrator, once, on the receiver PC, and make sure the network is set to Private in Windows.

If that does not solve it, please open an issue here (not with the OnAir team) and tell me the version, the radio, what the page says, and the text in the console window.

## Building from source

On Windows with [MSYS2](https://www.msys2.org/), in the UCRT64 shell:

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-toolchain mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja \
  mingw-w64-ucrt-x86_64-pkgconf mingw-w64-ucrt-x86_64-hackrf mingw-w64-ucrt-x86_64-libusb \
  mingw-w64-ucrt-x86_64-ffmpeg mingw-w64-ucrt-x86_64-openssl
git clone https://github.com/HB9IIU/SDR-Tiouner.git
cd SDR-Tiouner
cmake -S . -B build-windows -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-windows --target onair_multi -j8
```

That gives you `build-windows/onair_multi.exe`. To run it, `ffmpeg.exe`, `mediamtx.exe` and the radio libraries have to be next to it or on the `PATH`; [runtime/README.md](runtime/README.md) explains where they come from. The zip I publish is made with `bash tools/package/make_multi_windows.sh`, which needs the same files in `runtime/windows-base`.

To run the tests, build everything with `cmake --build build-windows -j8` and then `ctest --test-dir build-windows`. They decode in real time, so they take a few minutes.

## Credits

Nothing here would exist without **OnAir**. The receiver, the DVB-S/S2 decoding, the signal processing and the radio drivers come from [adswill](https://github.com/adswill) and the [OnAir contributors](https://github.com/adswill/OnAir/graphs/contributors), and all the credit for that part goes to them. I only built a multi-channel web interface and some packaging on top.

Based on OnAir by Kristijonas Adomaitis - https://on-air.dev  
OnAir contributors: https://github.com/adswill/OnAir/blob/main/CONTRIBUTORS.md

Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

OnAir's additional attribution terms are in [ADDITIONAL-TERMS.md](ADDITIONAL-TERMS.md).

One of those contributors is the well-known **Évariste Courjaud (F5OEO)** of the DATV community. His work in OnAir that this program relies on includes the 8-bit LDPC decoder for DVB-S2, the AVX2 resampler and the PlutoSDR discovery. Thank you, Évariste.

The Magic Eye signal indicator was inspired by [Lynx DATV Receiver by G8YTZ](https://github.com/G8YTZ/lynx-datv-receiver); thank you to its author.

Thanks also to BATC for the wideband spectrum feed, to the authors of the libraries used here (FFmpeg, MediaMTX, Bootstrap, miniaudio, libhackrf, libairspy, librtlsdr, libiio, LimeSuite, libbladeRF), and to SDRplay for their API. The licences of the components are listed in `THIRD-PARTY-NOTICES.txt` in the package.

I wrote this with a lot of help from Claude (Anthropic) as a coding assistant.

## Licence

GNU General Public License v3.0 or later, the same as OnAir, see [LICENSE](LICENSE). The complete source code is in this repository.

It is free of charge and not for sale. The GPL would allow someone to sell copies, so this is just my wish and not an extra condition: if anybody asks you to pay for it, please don't, and let me know.

## Contact

Daniel, HB9IIU. If something does not work, or you have a question or a result to share, please contact me and not the OnAir team: SDR-Tiouner is my modification of their program, and a problem you see here is most likely mine, not theirs. Please open an issue in this repository, or find me on QRZ.com: [qrz.com/db/HB9IIU](https://www.qrz.com/db/HB9IIU). It helps if you say which radio you use, which version, and what the page showed.

Only if you can reproduce the problem with the original OnAir program, please report it to OnAir.
