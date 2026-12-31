# Whose work this is

This app is under the GNU General Public License 3.0 (`LICENSE`), because it is made from aaayd's Plex client for Sensus 1.0.1 and Android Auto+, which are. Its source is in the repository the package came from. These parts keep their own licences:

| Part | By | Licence |
|---|---|---|
| `third_party/ffmpeg/` | the H.264 decoder of [FFmpeg](https://ffmpeg.org) 7.1.6, unmodified files; built into the program with the small stand-ins in `h264/` | LGPL 2.1 or later, `licenses/ffmpeg-lgpl-2.1.txt` |
| `core/media/aac_tables.h` | the tables of [FFmpeg](https://ffmpeg.org)'s AAC decoder | LGPL 2.1 or later, `licenses/ffmpeg-lgpl-2.1.txt` |
| `third_party/bearssl/` | [BearSSL](https://www.bearssl.org/) by Thomas Pornin | MIT, `licenses/bearssl.txt` |
| `qml/icons/` | Google's [Material Icons](https://github.com/google/material-design-icons) | Apache 2.0, `licenses/material-icons.txt` |
| `content/cacert.pem` | Mozilla's list of certificate roots, as [certifi](https://github.com/certifi/python-certifi) has it | [MPL 2.0](https://www.mozilla.org/MPL/2.0/) |
| `ihu/openihu/` | [OpenIHU](https://github.com/x119/OpenIHU) (X119) | MIT, `licenses/openihu.txt` |
| the player, sound decoder, screens and everything else not named here | aaayd's Plex client for Sensus 1.0.1, from [Homebrew](https://github.com/aaayd/SPAppstore)'s store; changed for live TV in December 2026 | GPL 3.0 |
| sound, decoder, drawing and driver display code in `view/` | [Android Auto+](https://github.com/aaayd/SensusAndroidAutoPlus) and its contributors | GPL 3.0 |
| start-up, HMI, network and toolchain code in `view/`, `core/` and `ihu/` | [Homebrew / SPAppstore](https://github.com/aaayd/SPAppstore), given under the GPL here by its author; the HMI sequence follows sls13n's [sensus-sdk](https://github.com/sls13n/sensus-sdk) | GPL 3.0 |
