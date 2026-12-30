# Dream
[![Build for Linux](https://github.com/Drm-tools/dream/actions/workflows/build_linux.yaml/badge.svg)](https://github.com/Drm-tools/dream/actions/workflows/build_linux.yaml)
[![Build for Windows](https://github.com/Drm-tools/dream/actions/workflows/build_windows.yaml/badge.svg)](https://github.com/Drm-tools/dream/actions/workflows/build_windows.yaml)

 * Parts (c) 2001-2003 Technische Universität Darmstadt, Institut für Fachbereich Übertragungstechnik
 * Parts Copyright (c) 2003, 2004 Fraunhofer IIS, Erlangen, Germany
 * Parts Copyright (c) 2004 - 2009 British Broadcasting Corporation
 
Originally written by Volker Fischer and Alexander Kurpiers
 
Additional contributions by Stephane Fillod, Andrea Russo, Julian Cable, Mark J Fine, David Flamand, Andrew Murphy, Oliver Haffenden, Tomi Manninen, Robert Kesterson
   
Introduction
------------

See the [Mode E guide](docs/MODE-E.md) for DRM+ reception and transmission.

AAC / HE-AAC / xHE-AAC transmit: see [docs/TRANSMIT-AAC.md](docs/TRANSMIT-AAC.md).
With a SoapySDR input running, the DRM30, DRM+, AM and FM windows show
the tuned frequency in kHz and **SDR rate** in kS/s. The list comes from
the driver. For a range, select a preset or type a value in kS/s and press
Enter. For example, enter `1024` for 1.024 MS/s or `900.001` for 900001 S/s.
Dream checks the driver's limits, gaps and step sizes. RTL-SDR starts at
1 MS/s when available. The selected rate is the hardware rate. With libsoxr,
Dream converts higher rates to the receiver's signal rate (192 kS/s in
DRM+). Without libsoxr, the device must support the signal rate directly.
For DRM30, AM and FM, set the processing bandwidth separately under
**Settings → Sound Card → Signal Input → Sample Rate**.

For DRM30, tune the SDR to the station frequency. Dream defaults to
**I/Q Pos Zero** for direct SDR input and remembers the sound card channel
separately. If an older configuration expects a nonzero IF, click **Center I/Q**
to receive a centred signal. This changes the input path and leaves the
tuner calibration unchanged. DRM+ already uses centred I/Q.

Open **Gain** to adjust the stages reported by the radio. If the driver offers
automatic gain, turn it off to use manual gain. Radios that support frequency
correction show **Gain / ppm**. Use a known reference to calibrate the receiver.
An offset measured between two radios includes both oscillators.
These controls apply to the open stream. Changing input or sample rate
can reset them to the radio defaults.

**System Evaluation → Volume** adjusts playback from −24 to +24 dB for
both DRM30 and DRM+. Start at 0 dB. Reduce the gain if loud programmes
overload the audio output. This adjustment leaves the RF gain unchanged.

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



Building the Qt 6 application
-----------------------------

Use CMake 3.18 or newer, a C++17 compiler and Qt 6.4 or newer. The GUI
uses Qwt for plots and gauges. On Debian 13, build Qwt 6.3 with Qt 6
using the pinned source archive. The following commands build a receiver
and transmitter with PulseAudio, SoapySDR and the optional
[DRM AAC codecs](docs/TRANSMIT-AAC.md).

```sh
sudo apt install build-essential cmake ninja-build pkg-config qt6-base-dev \
    qt6-webengine-dev libfftw3-dev zlib1g-dev libpulse-dev libsoapysdr-dev libsoxr-dev
git submodule update --init libs/fdk-aac
cmake -P cmake/FetchQwt.cmake
cmake -S . -B build/qt6 -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DQWT_SOURCE_DIR="$PWD/libs/qwt-6.3.0" -DENABLE_VENDORED_FDK=ON \
    -DENABLE_PULSEAUDIO=ON -DENABLE_SOAPYSDR=ON -DENABLE_SDR_TX=ON
cmake --build build/qt6
build/qt6/dream
```

Run `build/qt6/dream -t` for the transmitter or `build/qt6/dream -n --help`
for command-line options. With a system Qwt built for Qt 6, skip the
fetch step and omit `QWT_SOURCE_DIR`. Use `-DENABLE_BWS=OFF` to omit the
broadcast website viewer and its Qt WebEngine dependency. A standalone
console build uses `-DUSE_QT=OFF` and needs neither Qt nor Qwt.

To run the AAC and xHE-AAC round-trip tests, add
`-DENABLE_CODEC_TESTS=ON` to the configure command, build and run
`(cd build/qt6 && ctest --output-on-failure)`.

For a Debian package, install the build dependencies from `debian/control`
with `sudo apt build-dep .`, prepare the submodule and Qwt as above and
run `dpkg-buildpackage -us -uc -b` from the repository root.

### Transmitting an audio file

Tick **Audio from file** in the transmitter window and choose a WAV, FLAC, Ogg
or other mono or stereo file which libsndfile can read (configure with
`-DENABLE_SNDFILE=ON`; without it only raw 16-bit files such as `.pcm` work).
Each start begins at the start of the file. With **Repeat** the file is played
again and again, without it the transmitter stops at the end of the file. On the
command line use `dream -t -I music.wav`; `audiofileloop=0` in the
`[Transmitter]` section of `Dream.ini` turns the repetition off.

### macOS

The Intel macOS build was tested with Apple Clang 21, the macOS 26.5 SDK
and Qt 6.8.3. Use PortAudio for Core Audio. With CMake, Ninja, pkg-config,
FFTW, PortAudio, Hamlib, SoapySDR and libsoxr installed, prepare Qwt and
the FDK submodule as above. If you installed Qt outside the default search
path, set `CMAKE_PREFIX_PATH` to its `macos` directory. For a separate
dependency prefix, include its `lib/pkgconfig` in `PKG_CONFIG_PATH`.

```sh
cmake -S . -B build/mac -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DQWT_SOURCE_DIR="$PWD/libs/qwt-6.3.0" -DENABLE_VENDORED_FDK=ON \
    -DENABLE_PORTAUDIO=ON -DENABLE_HAMLIB=ON -DENABLE_CODEC_TESTS=ON \
    -DENABLE_SOAPYSDR=ON -DENABLE_SDR_TX=ON
cmake --build build/mac
(cd build/mac && ctest --output-on-failure)
build/mac/dream
```

For local testing, put the matching Qt 6 `macdeployqt` on your `PATH` and run

```sh
macx/package-qt6.sh build/mac
```

The script writes `Dream.app` and `Dream.zip` to a new directory under
`build/mac` and prints their paths. If libraries are installed outside
the default search paths, append a `-libpath=/path/to/lib` argument for
each directory. The script signs the app ad hoc and verifies the signature.
It skips Developer ID signing and notarization.
