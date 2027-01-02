# Dream
[![Build for Linux](https://github.com/Drm-tools/dream/actions/workflows/build_linux.yaml/badge.svg)](https://github.com/Drm-tools/dream/actions/workflows/build_linux.yaml)
[![Build for Windows](https://github.com/Drm-tools/dream/actions/workflows/build_windows.yaml/badge.svg)](https://github.com/Drm-tools/dream/actions/workflows/build_windows.yaml)

 * Parts (c) 2001-2003 Technische Universität Darmstadt, Institut für Fachbereich Übertragungstechnik
 * Parts Copyright (c) 2003, 2004 Fraunhofer IIS, Erlangen, Germany
 * Parts Copyright (c) 2004 - 2009 British Broadcasting Corporation
 
Originally written by Volker Fischer and Alexander Kurpiers
 
Additional contributions by Julian Cable, Rafael Diniz, Stephane Fillod, Mark J Fine, David Flamand, Oliver Haffenden, Peter Adam Homolya, Robert Kesterson, Adam Kiss, Tomi Manninen, Andrew Murphy, and Andrea Russo 
   
Dream is a free software receiver and transmitter for Digital Radio Mondiale
(DRM). It runs on Linux, Windows and macOS, with a Qt 6 interface or on the console.

| Program | Purpose |
| --- | --- |
| `dream_rx` | Receiver for DRM, AM and FM |
| `dream_tx` | DRM transmitter, and modulator for an MDI multiplex |

Until 2.4.1 both were the one program `dream`, see [Programs](#programs).

[Features](#features) ·
[New since release 2.3](#new-since-release-23) ·
[Documentation](#documentation) ·
[Building](#building-the-qt-6-application) ·
[Releases](https://github.com/Drm-tools/dream/releases)

Features
--------

Items marked * need an optional library, see [Build options](#build-options).

**Receiver**

- DRM robustness modes A to D, 4.5 to 20 kHz bandwidth
- AAC, HE-AAC, xHE-AAC and Opus audio*
- Analogue AM, LSB, USB, CW and FM, with noise reduction and AMSS decoding
- Text messages, Journaline, MOT slideshow, programme guide (EPG),
  broadcast websites* and Ginga applications (with an external player)
- Station list, live schedule and alternative frequencies (AFS)
- System Evaluation: signal values and charts of spectrum, SNR, constellations,
  impulse response and their history
- Reception log, with GPS position*

**Transmitter**

- DRM modes A to D with AAC, HE-AAC, xHE-AAC or Opus audio*, text messages
  and slideshow
- Audio from a sound card, a file or standard input
- Modulator for a ready-made multiplex from a content server (MDI)
- Real or I/Q output to a sound card or standard output, or directly to an
  SDR transmitter*

**Inputs, outputs and control**

- Sound with PulseAudio, ALSA, JACK or PortAudio*, or the built-in Windows driver
- SoapySDR radios*
- Recordings in WAV, FLAC and other formats*
- MDI and RSCI over the network or from files, including pcap captures*
- Remote control of receivers with Hamlib*

New since release 2.3
---------------------

Release 2.3 repaired xHE-AAC reception. The features below were added to the
`main` branch after it, on the way to 2.4.0.

**Transmitting**

- AAC, HE-AAC, HE-AAC v2 and xHE-AAC encoding with the DRM fork of fdk-aac
  ([guide](docs/TRANSMIT-AAC.md),
  [#54](https://github.com/Drm-tools/dream/pull/54)). FAAC and FAAD3 can be
  used for AAC instead ([#100](https://github.com/Drm-tools/dream/pull/100)).
- MDI input: Dream modulates the multiplex of a content server
  ([usage](docs/TRANSMIT-AAC.md#mdi-input---mdiin),
  [#54](https://github.com/Drm-tools/dream/pull/54))
- Direct transmission with SoapySDR radios, for audio and MDI
  ([guide](docs/SOAPY-TX.md),
  [#69](https://github.com/Drm-tools/dream/pull/69))
- Spectrum, occupied bandwidth and peak level of the transmitted I/Q
  ([guide](docs/SOAPY-TX.md#checking-the-transmitted-iq),
  [#77](https://github.com/Drm-tools/dream/pull/77))
- Separate IF gain and RF amplifier controls for the HackRF, and channel and
  loudness settings for xHE-AAC
  ([#102](https://github.com/Drm-tools/dream/pull/102))
- Programme audio from a file, once or repeated
  ([usage](#transmitting-an-audio-file),
  [#85](https://github.com/Drm-tools/dream/pull/85))

**Receiving**

- SoapySDR input ([#28](https://github.com/Drm-tools/dream/pull/28)), with
  tuning and gain in the DRM window
  ([#102](https://github.com/Drm-tools/dream/pull/102))
- Ginga-NCL interactive applications ([guide](docs/GINGA.md),
  [#117](https://github.com/Drm-tools/dream/pull/117))
- The broadcast website viewer works again, now with Qt WebEngine
  ([#64](https://github.com/Drm-tools/dream/pull/64))
- Fixes for AMSS, Opus and programme guide decoding
  ([#83](https://github.com/Drm-tools/dream/pull/83),
  [#92](https://github.com/Drm-tools/dream/pull/92)), pcap input
  ([#63](https://github.com/Drm-tools/dream/pull/63)) and audio stalls
  ([#80](https://github.com/Drm-tools/dream/pull/80))

**Program and packages**

- Receiver and transmitter are separate programs, `dream_rx` and `dream_tx`
  ([usage](#programs))
- Qt 6 and CMake ([#76](https://github.com/Drm-tools/dream/pull/76))
- Several sound systems in one build
  ([#28](https://github.com/Drm-tools/dream/pull/28))
- Editor for the settings file under **Settings → Settings File…**
  ([#96](https://github.com/Drm-tools/dream/pull/96))
- Console use in scripts: audio and signal through standard input and output,
  and on Linux the receiver status as JSON with `--status-file`
  ([#54](https://github.com/Drm-tools/dream/pull/54))
- Automatic builds for Windows x64, Ubuntu 26.04 (amd64) and Debian 13 (amd64
  and arm64) ([#66](https://github.com/Drm-tools/dream/pull/66),
  [#76](https://github.com/Drm-tools/dream/pull/76))

DRM+ (robustness mode E) is not in `main` yet. It is in the pre-releases from
2.4.0pre18, see the
[Mode E guide](https://github.com/Drm-tools/dream/blob/2.4.0pre23/docs/MODE-E.md).

See more in the [ChangeLog](ChangeLog.md).

Documentation
-------------

| Document | Contents |
| --- | --- |
| [AAC, HE-AAC and xHE-AAC transmit](docs/TRANSMIT-AAC.md) | Building the codecs, FAAC and FAAD3, settings, limits, MDI input |
| [Direct SDR transmission](docs/SOAPY-TX.md) | Supported radios, gain and level, TX spectrum, clock correction, command line |
| [Ginga interactive radio](docs/GINGA.md) | Installing a player, receiving and transmitting applications |
| [MDI input design](docs/MDI-INPUT-DESIGN.md) | For developers: how the modulator follows a content server |
| [Windows package](windows/README.txt) | Running the ZIP, SDR drivers and firmware |

Introduction
------------

AAC / HE-AAC / xHE-AAC transmit: see [docs/TRANSMIT-AAC.md](docs/TRANSMIT-AAC.md).
With a SoapySDR receiver selected, tune in kHz at the top of the DRM window.
Open **Gain** to adjust the stages reported by the radio. If the driver offers
automatic gain, turn it off to use manual gain. These controls apply to the
open stream. Changing input or sample rate can reset them to the radio defaults.

See [Ginga and NCLua](docs/GINGA.md) for interactive radio applications sent by WSCS.

Direct SDR transmission from audio or MDI input is described in [SoapySDR TX](docs/SOAPY-TX.md).

Digital Radio Mondiale (DRM) is the digital radio standard for the long-,
medium- and short-wave bands. The system is defined by ES 201 980 which
is freely downloadable from the European Telecommunications Standards Insitute
(ETSI). The system was designed by a consortium in co-operation with the 
International Telecommunication Union (ITU). It offers radio stations and
new service providers access to the multimedia age with small bit rates for 
large target areas and long distances.

For more information, visit www.drm.org. 


The bandwidth of a DRM bandpass signal is less than 20 kHz and the number of 
carriers used in the OFDM-modulation is relatively small (max. 460). These
features motivate a real-time software implementation of a DRM-receiver on a 
conventional personal computer (PC) using the sound card as the input and output 
device. A long, medium and short wave front-end with an intermediate frequency 
(IF) between 5 kHz and 15 kHz is used to receive the DRM signal. Any commercial 
front-end with an IF of 455 kHz should be usable by adding a 455 kHz to 12 kHz 
adaptor (asumed the receiver bandwith is sufficient for a DRM signal). 
Documentation of receiver modifications for DRM reception can be found at 
www.drmrx.org. 


With this software project we intend to implement a working software receiver 
with, at least, the basic features. Since this project is created at a university 
and the fundamental idea of such an institution is to teach and stimulate the 
creativity, this source-code is free under the GNU-General Public License (GPL). 
Dream is a development project which uses the open source model to improve DRM 
technology. The main aim of this project is to implement and test new research 
results on an existing system, whereby the synchronization and channel 
estimation is of special interest. 


The programming-language is C++. Start of the project was June 2001. The
software runs on Microsoft Windows, Linux and OSX


Although this software is distributed as free software under the terms of the
GPL this does not mean that its use is free of rights of others. The use may
infringe third party IP and thus may not be legal in some countries.

The intended audience of the Dream software are people who are interested in
how to decode a DRM stream and want to learn from the algorithms used in this
software and people who want to help us improving the performance of the receiver
and the source code.



Programs
--------

| Before | Now |
| --- | --- |
| `dream` | `dream_rx` |
| `dream -t` | `dream_tx` |
| `dream --mdiin ADDRESS` | `dream_tx --mdiin ADDRESS` |

Both have a window, and run on the console with `-n`. The other options are as
before, but each program has only its own ones: `--help` lists them. An option
of the other program ends the program with a message. `dream_tx` still accepts
`-t`, so a script only needs the new name.

Each program has its own settings file in the directory it is run from:
`dream_rx.ini` and `dream_tx.ini`. When a program does not find its file, it takes
its settings from the `Dream.ini` of earlier versions. `Dream.ini` itself is not
changed, and is no longer read once the new file exists.

Building the Qt 6 application
-----------------------------

Use CMake 3.18 or newer, a C++17 compiler and Qt 6.4 or newer. The GUI
draws plots and gauges with Qt Widgets. The following commands build a receiver
and transmitter with PulseAudio, SoapySDR and the optional
[DRM AAC codecs](docs/TRANSMIT-AAC.md).

```sh
sudo apt install build-essential cmake ninja-build pkg-config qt6-base-dev \
    qt6-webengine-dev libfftw3-dev zlib1g-dev libpulse-dev libsoapysdr-dev libsoxr-dev
git submodule update --init libs/fdk-aac
cmake -S . -B build/qt6 -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DENABLE_VENDORED_FDK=ON \
    -DENABLE_PULSEAUDIO=ON -DENABLE_SOAPYSDR=ON -DENABLE_SDR_TX=ON
cmake --build build/qt6
build/qt6/dream_rx
```

Run `build/qt6/dream_tx` for the transmitter. Add `-n --help` to either program
for its command-line options. Use `-DENABLE_BWS=OFF` to omit the
broadcast website viewer and its Qt WebEngine dependency, which only the
receiver has. A standalone console build uses `-DUSE_QT=OFF` and does not need Qt.

To build only one program, name its CMake target:
`cmake --build build/qt6 --target dream_tx`. Both are linked with the static
library `dream_core`, which holds the signal processing, codecs and sound drivers.

To run the plot and gauge tests, configure with `-DENABLE_PLOT_TESTS=ON`,
build and run `ctest --test-dir build/qt6 -R widgets_plot --output-on-failure`.

To run the AAC and xHE-AAC round-trip tests, add
`-DENABLE_CODEC_TESTS=ON` to the configure command, build and run
`(cd build/qt6 && ctest --output-on-failure)`.

To test the two programs themselves, add `-DENABLE_PROGRAM_TESTS=ON`. This needs
Python 3, but no radio or sound card. With `ENABLE_VENDORED_FDK` and
`ENABLE_SNDFILE` it also sends a tone through `dream_tx` and `dream_rx`.

For a Debian package, install the build dependencies from `debian/control`
with `sudo apt build-dep .`, prepare the submodule as above and
run `dpkg-buildpackage -us -uc -b` from the repository root.

### Build settings

Set these as appropriate for your platform.

| Option | Adds |
| --- | --- |
| `-DCMAKE_PREFIX_PATH=` | Path to Qt6 installation root, e.g. `/usr/local/Qt6/6.12.1/macos`; and/or Homebrew prefix, e.g., `$(brew --prefix)` for macOS. Path items should be separated by  semicolon (;) |
| `-DQt6_DIR=` | Path to Qt6 cmake scripts, in case the environment variable `Qt6_DIR` is not set, e.g. `/usr/local/Qt6/6.12.1/macos/lib/cmake/Qt6`. |

### Build options

Set these with `-DNAME=ON` or `-DNAME=OFF` when configuring. All are off by
default except `ENABLE_BWS`.

| Option | Adds |
| --- | --- |
| `ENABLE_VENDORED_FDK` | AAC, HE-AAC and xHE-AAC, receive and transmit, from `libs/fdk-aac` |
| `ENABLE_FDK_AAC` | The system fdk-aac instead |
| `ENABLE_FAAC3` | AAC and HE-AAC with [FAAC and FAAD3](docs/TRANSMIT-AAC.md#native-faac-and-faad3) |
| `ENABLE_FAAD2` | AAC reception linked to the system FAAD2 (otherwise loaded at run time if found) |
| `ENABLE_OPUS` | Opus, receive and transmit |
| `ENABLE_PULSEAUDIO`, `ENABLE_ALSA`, `ENABLE_JACK`, `ENABLE_PORTAUDIO` | Sound systems |
| `ENABLE_SOAPYSDR` | Reception with SoapySDR radios |
| `ENABLE_SDR_TX` | [Transmission with SoapySDR radios](docs/SOAPY-TX.md), also needs libsoxr |
| `ENABLE_SNDFILE` | WAV, FLAC, Ogg and other audio files |
| `ENABLE_SPEEXDSP` | Speex noise reduction for AM, and SpeexDSP resampling |
| `ENABLE_HAMLIB` | Remote control of receivers |
| `ENABLE_GPS` | Position from gpsd |
| `ENABLE_LIBPCAP` | MDI and RSCI from pcap files |
| `ENABLE_BWS` | Broadcast website viewer (Qt WebEngine) |


For a Fedora package, install `rpm-build`, prepare the submodule as above, commit
your changes and run `linux/make-srpm.sh`, `sudo dnf builddep dream.spec` and
`rpmbuild --rebuild --nosignature rpm/*.src.rpm`. The package is not signed: install it
with `sudo dnf install ./dream-*.rpm`, because `rpm -i` refuses it on Fedora 45.

### Transmitting an audio file

Tick **Audio from file** in the transmitter window and choose a WAV, FLAC, Ogg
or other mono or stereo file which libsndfile can read (configure with
`-DENABLE_SNDFILE=ON`; without it only raw 16-bit files such as `.pcm` work).
Each start begins at the start of the file. With **Repeat** the file is played
again and again, without it the transmitter stops at the end of the file. On the
command line use `dream_tx -I music.wav`; `audiofileloop=0` in the
`[Transmitter]` section of `dream_tx.ini` turns the repetition off.

### macOS

Both the Intel and ARM macOS builds were tested with Apple Clang 21.0.0, the macOS 28.0 SDK,
and Qt 6.8.3 through Qt 6.12.1.

Ensure that CMake, Ninja, pkg-config, FFTW, PortAudio, Hamlib, SoapySDR, and libsoxr are
installed. The user may optionally install opus, sndfile, speexdsp, libpcap, and faad2. Each
of these can be found via the Homebrew package manager.

Prepare the FDK submodule by issuing `git submodule update -- init libs/fdk-aac`, as above.

If you installed Qt outside the default search path, set `CMAKE_PREFIX_PATH` to its `macos`
directory, per the example shown under Build Settings.

If Homebrew is used to install any dependencies, ensure that
`$(brew --prefix)/Library/Homebrew/os/mac/pkgconfig/15`, `$(brew --prefix)/lib/pkgconfig`, and 
`$(brew --prefix)/share/pkgconfig` are prepended to the `PKG_CONFIG_PATH` environment variable.
If libpcap is included, it may additionally require `$(brew --prefix)/opt/libpcap/lib/pkgconfig`
be added to `PKG_CONFIG_PATH`. Note that `15` above can be replaced with `26` or `27` depending
upon the version of macOS installed, however `15` can be used for most installations.

For any other locally built dependencies, ensure that `/usr/local/lib/pkgconfig` and
`/usr/lib/pkgconfig` are likewise included within `PKG_CONFIG_PATH`.

The application may then be built by issuing the following. Note that the list of cmake options
may be modified using the list in Build Settings and Build Options (above) as appropriate:

```sh
cmake -S . -B build/mac -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DENABLE_VENDORED_FDK=ON \
    -DENABLE_PORTAUDIO=ON -DENABLE_HAMLIB=ON -DENABLE_CODEC_TESTS=ON \
    -DENABLE_SOAPYSDR=ON -DENABLE_SDR_TX=ON
cmake --build build/mac
(cd build/mac && ctest --output-on-failure)
build/mac/dream_rx
```

For local testing, put the matching Qt 6 `macdeployqt` on your `PATH` and run

```sh
macx/package-qt6.sh build/mac
```

The script writes `dream_rx.app`, `dream_tx.app` and `Dream.zip` with both to a new
directory under `build/mac` and prints their paths. If libraries are installed outside
the default search paths, append a `-libpath=/path/to/lib` argument for
each directory. The script signs the apps ad hoc and verifies the signatures.
It skips Developer ID signing and notarization.
