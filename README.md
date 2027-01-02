# SID Factory II

SID Factory II is a cross-platform editor for composing music that will work on
a Commodore 64. It uses the reSID emulator and is currently in open BETA. You
can download binary release builds from [here](http://blog.chordian.net/sf2/).
To build from source, have a look [here](DEVELOPMENT.md).

Main programming by Thomas Egeskov Petersen, with assistance by Jens-Christian
Huus, Michel de Bree and Thomas Jansson.

Notable features:

- Uses the renowned reSID emulator
- Tracker-like interface, using JCH's contiguous sequence stacking system and
  Protracker note input layout.
- Choice of various music drivers made by pioneer musicians
  [Laxity](https://deepsid.chordian.net/?file=/MUSICIANS/L/Laxity) and
  [JCH](https://deepsid.chordian.net/?file=/MUSICIANS/J/JCH) ,
  optimized for use in demos and games on the Commodore 64.
- A hotkey opens a surrounding overlay with help for both editor and driver.
- Imports Goattracker, CheeseCutter and MOD files.
- Supports both SID models 6581 and 8580 for PAL and NTSC.
- Unlimited undo
- Multiple songs
- Copy / paste and modify selected area
- Built-in packer and relocator to position the music anywhere in the Commodore
  64 memory. Relocate used zero page addresses.
- Includes demo tunes to learn from.
- Cross platform: Windows, macOS (Intel and ARM) and Linux versions.
- Configurable settings, shortcuts and keyboard layout
- ASID support, for playback on real SID hardware interfaces/instruments.
- Open source

![SID Factory II screenshot](screenshot.png)

## Changelog

![Last commit](https://img.shields.io/github/last-commit/chordian/sidfactory2)
![Build windows
binaries](https://github.com/Chordian/sidfactory2/workflows/Build%20windows%20binaries/badge.svg)
![Build macOS
binaries](https://github.com/Chordian/sidfactory2/workflows/Build%20macOS%20binaries/badge.svg)
![Build linux binaries (ALSA)](https://github.com/Chordian/sidfactory2/actions/workflows/build-linux-alsa.yaml/badge.svg)
![Build linux binaries (JACK)](https://github.com/Chordian/sidfactory2/actions/workflows/build-linux-jack.yaml/badge.svg)

Please report issues in our [issue tracker](https://github.com/Chordian/sidfactory2/issues).

![Commits since last
release](https://img.shields.io/github/commits-since/chordian/sidfactory2/release-20260314)

See [CHANGELOG.md](CHANGELOG.md) for the changes per release.
