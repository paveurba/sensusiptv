# UpaTV: IPTV for the Volvo Sensus

Plays your own IPTV playlist (M3U) on a Volvo Sensus head unit with IHU 3.2. An app for the Homebrew store (spappstore). Not made or endorsed by Volvo.

**It has no channels of its own.** Use playlists you have the right to watch.

> [!CAUTION]
> Unofficial software can permanently damage the head unit; you use this at your own risk. Version 0.1.1 played standard channels in a Volvo XC90 with IHU 3.2. Try a new version while parked.

| Groups | Channel | Search |
|---|---|---|
| ![groups](docs/home.png) | ![channel](docs/player.png) | ![search](docs/search.png) |

- **Playlist** from a USB stick or from an address. One from an address is fetched anew at each start; the last one is kept for when there is no connection.
- **Groups, search and favourites.** Search finds `š` when you type `s`.
- **Several languages**: Latvian first, then whatever you chose last.
- **Full screen**: after some seconds only the picture stays; touch the screen for the buttons. **Whole**, **Larger** and **Fill** choose its size: the larger, the more is cut off at the sides.
- **In the car**: next and previous channel with the steering wheel's buttons, the channel's name on the driver display. While driving there is only sound until a passenger taps **I'm not the driver**: asked once per drive, and again after the car has stood for 10 minutes. The settings can also show the picture always. The driver must not watch while driving.

## What it can play

HLS (`.m3u8`) over `http` or `https`, with H.264 pictures and AAC sound in MPEG-TS pieces. Not H.265, AC-3, fMP4 or encrypted channels: the app says which it is.

Standard channels (576 lines) are decoded by the app and are the safe choice. HD goes to the car's own decoder and is shown at half its size, which is still more than the screen has. It froze at times up to 0.2.1; whether 0.2.2 has cured that has not been tried in a car yet.

## Installing

In Homebrew on the head unit: **Repositories**, **Add repository**, type `paveurba/sensusiptv`, then install **UpaTV** on the Apps tab.

Then give it your playlist: put a `.m3u` or `.m3u8` file on a FAT32 USB stick, outside of any folder, open UpaTV and press **From USB**. Or press **Address** and type it.

The playlist is kept unencrypted on the head unit. Its addresses usually hold the key of your subscription, so do not share it.

## If something does not work

**Settings**, **Save a report to USB** writes `UpaTV-report.txt` to a stick. [Open an issue](https://github.com/paveurba/sensusiptv/issues) with it, your car's model and year, and the IHU version. Never post your playlist or its address: they hold the key of your subscription.

Known: HD channels may freeze at times; standard ones play well.

## Building

You need Python 3.9 or newer and `pip install ziglang`. The tests also need ffmpeg and `PySide6-Essentials`; test_decoder.py also `unicorn` and `capstone`.

    python build.py package                 build/pkg, the folder for a unit
    python build.py host                    the core for this computer (Mac or Windows)
    python tools/preview.py my.m3u8         the app in a window, with picture and sound
    python tests/test_core.py               tests; also test_screens.py, test_halve.py, test_flow.py and test_decoder.py

Playlists are ignored by git here. Never commit one.

## Licences

[GPL 3.0](LICENSE). Made from aaayd's Plex client for Sensus. Other parts keep their own licences: [THIRD-PARTY.md](THIRD-PARTY.md).
