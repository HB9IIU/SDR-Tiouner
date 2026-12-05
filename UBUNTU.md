# SDR-Tiouner on Ubuntu

For 64-bit Intel/AMD PCs with **Ubuntu 26.04 LTS**.

## Install

1. Download `sdr-tiouner_<version>_amd64.deb` from the [releases page](https://github.com/HB9IIU/SDR-Tiouner/releases).
2. Open a terminal in the download folder and type:

   ```bash
   sudo apt update
   sudo apt install ./sdr-tiouner_*_amd64.deb
   ```

   Ubuntu fetches FFmpeg and the radio libraries by itself, so an internet connection is needed.
3. If your radio was already plugged in, unplug it and plug it in again.

## Start

Start **SDR-Tiouner** from the applications menu, or type `sdr-tiouner` in a terminal. A terminal window shows the messages and the
receiver page opens in your browser (http://127.0.0.1:47321/).

To try it without a radio:

```bash
sdr-tiouner --demo
```

To stop it, use the Quit button on the page or press Ctrl+C in the terminal window. Closing the page also stops it: SDR-Tiouner quits
15 seconds after the last page is closed, even if a recording is running. Minimising the browser window does not stop it.

## Your files

Everything is in the folder `SDR-Tiouner` in your home folder:

- `multi-receiver.ini`: your settings
- `recordings`: the recordings made with the Record button

## Radios

| Radio | What is needed |
|---|---|
| HackRF, RTL-SDR, PlutoSDR, Airspy, LimeSDR, bladeRF | The libraries are installed together with SDR-Tiouner |
| SDRplay | Install the SDRplay API from sdrplay.com first |

**RTL-SDR not usable although it is plugged in?** Ubuntu's TV driver may hold it. Block that driver, then restart the PC:

```bash
echo "blacklist dvb_usb_rtl28xxu" | sudo tee /etc/modprobe.d/blacklist-rtlsdr.conf
```

## Watching from another device

If you have switched on Ubuntu's firewall (it is off by default), allow these ports on your home network:

```bash
sudo ufw allow 47321/tcp
sudo ufw allow 18900:18907/tcp
sudo ufw allow 18290:18297/udp
```

## Remove

```bash
sudo apt remove sdr-tiouner
```

Your folder `SDR-Tiouner` with settings and recordings stays.

## What has been tested

On a fresh Ubuntu 26.04.1 LTS (inside Windows WSL): installing the package, and demo mode up to the video and audio streams and Quit.

Not yet tested: picture and sound in a browser on Ubuntu, and any radio.
