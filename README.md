# Plex for the Sensus (unofficial client)

**Unofficial Plex client**: films, series and music from your own Plex server on a Volvo Sensus head unit with IHU 3.0, 3.1 or 3.2.

**Not made or endorsed by Plex or Volvo.** Plex and its icon are trademarks of Plex, Inc., used here only to say which service this app is for. The icon is not under this app's licence.

> [!CAUTION]
> Unofficial software can permanently damage the head unit; you use this at your own risk.

> [!IMPORTANT]
> **It runs in a car with an IHU 3.2. On a 3.0 or 3.1 nobody has tried it in a car yet.** For the 3.0 it was checked on a PC: on an emulated Cortex-A9, and every function of the system that it uses against the 3.0's own files. That processor is slower, so films may come in a smaller picture there.

| Home | Film | Half screen |
|---|---|---|
| ![home](docs/home.png) | ![film](docs/film.png) | ![half](docs/half.png) |

- **Log in with your phone**: scan the code on the screen, or type it in at plex.tv/link. No password is typed in the car.
- **Everything on your server**: libraries, what you were watching, collections, genres, playlists, search. Shared servers and the users of a Plex Home (with PIN) too.
- **Films and series**: goes on where you stopped, on any device. Next episode by itself, skip intro and credits, choice of sound track and subtitles.
- **Music**: albums and playlists without gaps, shuffle, repeat.
- **In the car**: the steering wheel's buttons, what plays on the driver display. The setting *Picture only while the car stands* leaves only the sound while driving; it is **off** at first. The driver must not watch while driving.

The app has its own decoder for the picture (FFmpeg's), and uses the car's when that is too slow; the settings let you choose.

The server converts films for the car (480p), so it needs Remote Access switched on and enough speed to convert. The unit needs an internet connection that lets apps out, such as a phone's hotspot. A film uses about 0.8 GB an hour, or 0.4 GB with the setting "Little data".

The login is kept unencrypted on the head unit. **Log out** in the settings deletes it there; to end the access itself, remove the device in your Plex account too.

## Building

You need Python 3.9 or newer, and `pip install ziglang`.

    python build.py package            build/pkg, the folder for a unit
    python build.py host               the core for a PC
    python tools/preview.py            the app in a window (needs PySide6-Essentials)
    python tests/test_core.py          tests; also test_decoder.py, test_screens.py and emulate.py (need ffmpeg, Pillow, unicorn)

## Licences

[GPL 3.0](LICENSE). Other parts keep their own licences: [THIRD-PARTY.md](THIRD-PARTY.md).
