# SDR-Tiouner by HB9IIU

SDR-Tiouner is a multi-channel QO-100 DATV receiver for SDR hardware (for example SDRplay, Airspy R2, HackRF, PlutoSDR and LimeSDR Mini): one wideband radio, several DVB-S/S2 channels decoded and shown at once in the browser. It is meant as a software alternative to the MiniTiouner. The channel pool is dynamic: up to `max_channels` decoders (default 10, set in `multi-receiver.ini`).


## Free of charge, not for sale

SDR-Tiouner is free software, made by an amateur for the amateur radio community. It is given away free of charge and it is **not for sale**.

- You never have to pay to receive it, use it, copy it or pass it on.
- If anyone asks you to pay for this program, please do not pay, and let HB9IIU know.
- You are welcome to share it with other radio amateurs, free of charge, together with `SOURCE-OFFER.txt` and the licence files.

The GNU General Public License (`LICENSE.txt`) lets anyone charge a fee for a copy, so this is the wish of the author and not an added condition. The terms of the licence are unchanged.
## Launch

Run `Start SDR-Tiouner.cmd` in the package folder (or `SDR-Tiouner.exe`).

The browser opens at `http://127.0.0.1:47321`. Close the other receiver before starting the same SDRplay in SDR-Tiouner. Choose your radio in the Radio window, check the **LNB frequency** (9750 MHz unless your LNB or converter differs; saved for each radio, and changing it discards that radio's measured frequency offset) and press **Start receiving** (when you open the page, receiving also starts by itself after a 10 second countdown that you can cancel; the gain is automatic until you change it with the **Gain** slider, and **Optimise gain** finds the best value on the beacon). CH 1 goes to the beacon, and every transmission the BATC spectrum shows gets its own channel by itself, up to `max_channels`; a channel goes again about 15 seconds after its transmission has stopped. With a radio narrower than the band, the channels outside its window wait until you move the window there. The BATC spectrum is at the top: drag the tab on top of a channel line, or click the spectrum, to move the nearest channel to a transmission, with an estimated symbol rate; the channel retunes by itself. For a station the app has not picked up, move the pointer over it and click the **+**. Drag the shaded area on the BATC spectrum to move the part of the band the radio receives (tuning a channel does not move it); The position is remembered for each radio. Every card has a **Magic Eye** that shows the signal quality (MER) at a glance. The received SDR spectrum and waterfall are below the BATC spectrum. Click the speaker icon on the video you want to hear. **Quit** (top right) exits the program and its helper processes. Closing the page does the same after 15 seconds, even if a recording is running; minimising the browser window does not.

To exercise two generated RF carriers without touching a radio:

```
SDR-Tiouner.exe --demo
```

The demo sends DVB-S2 at 10491.500 MHz and DVB-S at 10496.500 MHz, both QPSK at 1500 kS/s. They are generated in memory; no transmission occurs. Use `SDR-Tiouner.exe --demo-s2` to test two DVB-S2 carriers instead.

## UDP transport stream (original quality)

The browser tiles are re-encoded to at most 960x540 H.264 for WebRTC. Next to that, every running channel also sends its **original MPEG transport stream** (exactly as it came out of the demodulator: its own resolution, codec and audio, no re-encoding) over UDP, as MiniTiouner does:

- Channel *n* goes to `udp://127.0.0.1:19000 + n - 1` (7 TS packets per datagram). The address is shown on the channel card.
- Open it in VLC (Media > Open Network Stream > `udp://@127.0.0.1:19000`), `ffplay udp://127.0.0.1:19000`, OBS, or record it with `ffmpeg -i udp://127.0.0.1:19000 -c copy out.ts`.
- `multi-receiver.ini`: `udp_output=1` (0 turns it off), `udp_host=127.0.0.1` (another IPv4 address, such as a PC on the LAN or a multicast group, sends it there), `udp_port_base=19000`.
- The stream starts when the channel runs and restarts by itself after a retune.
## Recording

The **Record** button in the menu writes the original transport stream of every running channel to `.ts` files in the `recordings` folder next to the program. There is one file per channel and tuning. Files are grouped into uppercase callsign folders, for example `recordings/PF2A/2026-10-25_103045.ts`, and VLC plays them. The same folder is reused for future transmissions. If the callsign is unavailable, files are saved under `Unknown_<frequency>MHz`; a callsign received later moves the file into its callsign folder when that recording closes. Duplicate timestamps receive a numeric suffix so existing files are preserved.

- The beacon is not recorded, because it runs all day.
- Recording stops by itself when less than 1 GB of disk is free, and it never starts by itself.
- Recordings of other people's transmissions are for your own use.

## TS Diagnostics

Every card has a collapsed **TS Diagnostics** section. It shows the bitrate and, for the last 10 seconds and in total, the lost frames, the CRC errors, the continuity errors and the TEI packets, and the time of the last error. The dot is green when there was no error in the last 10 seconds, yellow for 1 to 9, red for 10 or more, and grey when there is no data.

If a picture shows blocks or a mosaic while all the counters stay at 0, the damage happens after the receiver, in the video conversion or in the browser. If the counters rise at the same moment, the signal was too weak. A clean transport stream does not prove that the picture is clean.

## Updates

A few seconds after the start, the program asks GitHub which release is the latest. If yours is older, the menu shows "Update x.y.z available", with a link to the release page. It downloads nothing and sends nothing about you. `check_updates=0` in `multi-receiver.ini` switches it off.

To update, extract the new zip into a new folder and copy your old `multi-receiver.ini` into it, so that you keep your radio, your measured frequency offsets and your settings. Copy `heard.csv` and `listening.csv` too if you want to keep the list of stations heard.

## Airspy R2 / Mini

The Airspy R2 and Mini are driven natively (`core/src/source_airspy.cpp`); the package carries `libairspy.dll` (libairspy 1.0.10 with the close-order patch, `tools/package/patches/`) next to its libusb. Install the WinUSB driver once with Zadig (choose the Airspy, driver WinUSB). Close SDR# or any other program that has the radio open first.

- The R2 samples 10 Msps (the full QO-100 section; about 9 MHz is usable) or 2.5 Msps; the Mini 6 or 3 Msps, which is too slow for SDR-Tiouner (it needs 9 Msps). The sample rate is chosen from what the radio reports.
- At 10 Msps the driver switches the radio to packed 12-bit USB transfers (30 MB/s instead of 40 MB/s). Without that, USB 2 loses about 4% of the samples and nothing decodes although the spectrum looks normal. If the log (stderr) says samples were lost on the USB link, use a USB 3 port without a hub.
- Tuning range 24-1800 MHz, so the 745 MHz IF of a 9750 MHz LNB is in range. The antenna-power switch is the Airspy's 4.5 V bias-tee; it cannot power an LNB (12-18 V), so use an external bias-tee/power inserter and leave it off.
- Gain is one overall step 0-21 (linearity table by default, sensitivity table in the radio settings); the shared Auto gain works on that range. The Airspy has no overload report, so Auto reacts to the spectrum level only.
- Frequency correction (`correction_hz`, or the ppm setting) is applied by tuning off-centre; the Airspy library has no correction of its own.

## Configuration and architecture

`multi-receiver.ini` beside the executable sets the pool cap (`max_channels`, 10 by default), shared sample rate, IF centre, LNB LO, frequency correction, gain, ports, and a list of channels. The `channel=` lines set how many decoders exist at launch; on the Receiver page their frequencies are then chosen from the BATC spectrum. The radio used last, the measured frequency offsets and the Stream out address are saved there too. Receiving starts after a 10 second countdown when the page opens (once per run; you can cancel it), or when you press **Start receiving**. Advanced antenna power is off. Select the antenna entry matching the cable connection.

- One `IqSource` opens the radio once and asks for 10 Msps. With a 9750 MHz LNB, that is a window of about 9.8 MHz of the band. The rate the radio can really keep up with is measured at the start: a slower link (a Pluto over USB 2 or Ethernet, an RTL-SDR) gets a narrower window, which you place by dragging the radio window on the BATC spectrum. A channel outside the window says so on its card and decodes nothing.
- `MultiReceiver` allocates channel objects from a configurable pool. IDs, status, publisher ports and cards are data driven. The two generated test carriers are test fixtures, not the production channel architecture.
- Immutable shared IQ blocks feed bounded per-channel queues. Each worker reuses the existing DVB-S DSP mixer/half-band filters for digital downconversion and decimation, then runs an independent `DvbsReceiver` and TS demux. The existing receiver requires at least 2 Msps at its input, so decimation stops above that limit.
- The backend's per-channel FFmpeg processes decode MPEG-TS and encode browser-compatible H.264/Opus (up to 960×540, two decoder/encoder threads). Each has an isolated MediaMTX WebRTC publisher. The browser renders and plays; it performs no DATV demodulation.
- A channel's stop/retune closes only its TS subscribers and restarts only its publisher. Capture tuning and other workers are untouched. Bounded IQ/TS queues prevent an overloaded channel or disconnected browser from accumulating unlimited memory. Software exceptions in a channel are contained; an OS/process crash or shared-radio failure can still affect the backend.
- The page shows the BATC spectrum of the whole band at the top, with the radio window marked on it, and below it the spectrum and waterfall of what the radio receives. Only the BATC spectrum supports click-to-tune.

Audio starts muted because of browser autoplay policy. Each card has a Sound/Mute toggle. Modulation/FEC are automatic; standard can be automatic, DVB-S, or DVB-S2.

## Limits and tests

This is an early version (0.x). The decoding is OnAir's. What SDR-Tiouner adds (the multi-channel receiver and the pages) was tested with synthetic carriers and on the author's own setup, and less with some of the radios (see the Tested radios page in the program).

It needs a reasonably powerful PC: every station is decoded in software, and the video conversion for the browser (FFmpeg) comes on top while pictures are shown. It was tested successfully on a Windows 11 PC with an Intel Core i5-11600K (6 cores) and 16 GB of memory. A laptop with a 2-core Core i7-5557U (2015) kept up with only 2 stations, and only with the page viewed on another computer.

Build with `bash tools/package/make_multi_windows.sh`. The unit tests run with `ctest --test-dir build-windows`.

Useful references: [SDRplay instantaneous bandwidth illustration](https://www.sdrplay.com/docs/Hamcation2024slides.pdf), [MediaMTX browser playback](https://mediamtx.org/docs/usage/read).

The gain is automatic by default. It monitors the whole received band and the radio's overload reports, reduces the gain quickly during overload, and raises it slowly with headroom. The **Gain** slider in the Local Spectrum header sets it by hand instead; **Optimise gain** measures on the beacon and sets the best value. A gain set by hand is remembered for that radio and used again at its next start. A red "overload" badge next to the slider means the radio input is overloaded: lower the gain. The receiver spectrum and waterfall are display-only; only the BATC spectrum supports click-to-tune.

Spectrum alignment: both plots always share one frequency scale, from the actual RX centre and sample rate, including the frequency offset correction. With a radio narrower than the band, the scale is the whole band and the local spectrum and waterfall fill only the radio window, directly under it on the BATC spectrum. With a wider radio, the scale is what the radio receives; BATC data occupies its true 10490.5–10499.5 MHz interval on it, and the blank margins contain no BATC data and cannot be clicked to tune.

## LAN viewing

Open `http://<receiver-PC-IP>:47321/` from another PC on the same LAN. Existing encoded feeds are reused, with playback on one page at a time across local and remote browsers. See [LAN_VIEWING.md](LAN_VIEWING.md) for addresses and the Windows firewall helper.
