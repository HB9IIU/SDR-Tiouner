# SDR-Tiouner

**[Download the latest version for Windows](https://github.com/HB9IIU/SDR-Tiouner/releases/latest)**: extract the whole zip into a folder and run `Start SDR-Tiouner.cmd`.

A receiver for the QO-100 wideband transponder that decodes several DVB-S/S2 channels at the same time from one SDR radio and shows the pictures in a web browser. I wrote it as a software alternative to the MiniTiouner, mainly for my own use, and I'm sharing it in case it is useful to somebody else.

![The receiver page with four stations locked](docs/images/receiver.png)

SDR-Tiouner uses the DVB-S/S2 receiver code from [OnAir](https://github.com/adswill/OnAir). The demodulation, decoding, and signal processing are the work of Kristijonas Adomaitis (adswill) and the OnAir contributors. I built the multi-channel web interface and the Windows packaging around that receiver.

## What it does

One radio captures the whole transponder (10 Msps, 10490.5 to 10499.5 MHz). Each channel gets its own decoder, up to 10 by default. You open a page in your browser and see the spectrum and a card for every channel with its SNR, MER, level, mode, service name, and the video with audio. The BATC wideband spectrum is shown at the top and you can click on it to tune.

The page follows the band by itself: it puts one channel on the beacon and one on every transmission it sees on the BATC spectrum, and takes a channel away when its station has gone. The **+** button adds a station that was missed. Each station's strength is shown against the beacon, and a station you do not want can be ignored with a tick box. The spectrum can be made compact, so that more cards fit on the screen, and the page can go full screen.

The **Heard** window keeps a log of the stations that were on the air and when, as a list or as a timeline of the day (in `heard.csv` next to the program). The BATC chat is in the page too.

Every running channel is also sent as the untouched transport stream over UDP, so you can open it in VLC or OBS or record it, like with the MiniTiouner. The Record button in the menu does that for you: it writes the stream of every running channel (except the beacon) to a `recordings` folder.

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

## If it doesn't work

Please describe the problem and [open an issue](https://github.com/HB9IIU/SDR-Tiouner/issues).

## Credits

Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

Based on OnAir by Kristijonas Adomaitis - https://on-air.dev
OnAir contributors: https://github.com/adswill/OnAir/blob/main/CONTRIBUTORS.md
OnAir's additional attribution terms are in [ADDITIONAL-TERMS.md](ADDITIONAL-TERMS.md).

- LDPC decoder optimizations by Evariste Courjaud (F5OEO)
- Additional DVB-S/S2 contributions by Arclamp
- Magic eye inspired by the [Lynx DATV Receiver (G8YTZ)](https://github.com/G8YTZ/lynx-datv-receiver)
- QO-100 wideband spectrum courtesy of the [BATC](https://batc.org.uk)

Thanks also to the authors of the libraries used here (FFmpeg, MediaMTX, Bootstrap, miniaudio, libhackrf, libairspy, librtlsdr, libiio, LimeSuite, libbladeRF), and to SDRplay for their API. The licences of the components are listed in `THIRD-PARTY-NOTICES.txt` in the package.

I wrote this with a lot of help from Claude (Anthropic) as a coding assistant.

## Licence

GNU General Public License v3.0 or later, the same as OnAir, see [LICENSE](LICENSE). The complete source code is in this repository.

It is free of charge and not for sale. The GPL would allow someone to sell copies, so this is just my wish and not an extra condition: if anybody asks you to pay for it, please don't, and let me know.

## Contact

Daniel, HB9IIU. If something does not work, or you have a question or a result to share, please contact me and not the OnAir team: SDR-Tiouner is my modification of their program, and a problem you see here is most likely mine, not theirs. Please open an issue in this repository, or find me on QRZ.com: [qrz.com/db/HB9IIU](https://www.qrz.com/db/HB9IIU). It helps if you say which radio you use, which version, and what the page showed.

Only if you can reproduce the problem with the original OnAir program, please report it to OnAir.
