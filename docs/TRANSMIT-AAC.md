# AAC, HE-AAC and xHE-AAC transmit

Dream can transmit DRM AAC, HE-AAC, HE-AAC v2 and xHE-AAC (ETSI ES 201 980 V4.3.1)
through our fdk-aac fork, a git submodule in `libs/fdk-aac`.

## Icecast AAC input

The Qt 6 build with FDK accepts a mono or stereo AAC mount over HTTP
or HTTPS in both DRM30 and DRM+. Select **Service 1 → Icecast AAC** in
`dream -t`, enter the direct mount URL and choose the DRM output codec
and bitrate as usual. The URL is held for the session only.

Use `-DUSE_QT=ON -DENABLE_VENDORED_FDK=ON` to build this input.
The same binary runs headless with `-n`. The following command records
DRM+ I/Q to a file without using RF.

```sh
dream -n -t --mode-e --audio-stream http://127.0.0.1:8090/live.aac \
    --iq-out radio.iq192
```

For DRM30, select the channel and audio parameters in Dream first.
To write the modulated signal to a file, use

```sh
dream -n -t --audio-stream http://127.0.0.1:8090/live.aac -O - > radio.pcm
```

Qt Network requests the stream with ICY metadata disabled. Dream finds
two consecutive ADTS or LOAS headers, so a connection can start inside
a frame. For LOAS, repeat the mux configuration regularly to support
late joins. FDK decodes to PCM and Dream converts the sample rate when
needed. The transmitter encodes the audio again using the selected DRM
profile and available MSC capacity. An SDR output uses the existing
capture clock correction. This input needs neither FFmpeg nor DRTV.

Use a direct AAC mount. WebM, MPEG-TS, playlists and interleaved ICY
metadata are unsupported by this input. Network errors stop the
transmitter. After restoring the source, start transmission again.
See [DRTV transmission](VIDEO.md#transmit-from-dream) for video sources.

## Build

    git submodule update --init       # or clone with --recurse-submodules
    cmake -S . -B build/console -DUSE_QT=OFF -DENABLE_VENDORED_FDK=ON
    cmake --build build/console

`ENABLE_VENDORED_FDK` builds `libs/fdk-aac` with CMake and links
`libfdk-aac` and `libfdk-xhe-aac` statically. The codecs appear in
the GUI (Transmit dialog) and the console transmitter when the library
provides them.

The fork (github.com/Drm-tools/fdk-aac_drm, `main`) adds the DRM AAC / HE-AAC
encoder (AOT 143/144/145, 960-sample transform, HCR) and lower xHE-AAC bit
rates (mono 4 kbit/s, stereo 10 kbit/s); see its `README.DRM.md`. `FdkAacEncCodec`
asks the linked library at run time whether it has the DRM object types, so with a
stock fdk-aac Dream can use the FAAC encoder described below. The source archives that GitHub makes
do not contain the submodule.

Licence: the Fraunhofer fdk-aac licence is not GPL compatible, so fdk-aac is
optional. Use `-DENABLE_FDK_AAC=ON` to link a system fdk-aac instead.
With both FDK options off, Dream can still transmit xHE-AAC using native
FAAC. Receiving xHE-AAC requires an FDK decoder with USAC support.
By default Dream tries the legacy AAC libraries.
It receives AAC and HE-AAC with FAAD2 if `libfaad_drm` is
installed (FAAD2 up to 2.11.4: 2.12.0 has no DRM support and is refused). The CI
builds and the Debian package use `ENABLE_VENDORED_FDK`, and CI checks it.

### Native FAAC and FAAD3

With both backends enabled, Dream checks the FDK encoder for DRM support
first. A DRM-capable FDK remains the default. When FDK is absent or only
has a standard AAC encoder, Dream can use native FAAC for transmission.
For xHE-AAC, Dream checks for the FDK xHE-AAC encoder first, then for
USAC support in FAAC 3.2 or newer.

Use the [DRM Tools branch of FAAC and FAAD3](https://github.com/Drm-tools/faac/tree/drm-aac)
while [upstream PR #196](https://github.com/FreewareAdvancedAudio/faac/pull/196)
is under review. To get a fresh checkout from the Dream source directory, run

    git clone --branch drm-aac https://github.com/Drm-tools/faac.git ../faac

Build both libraries from the same revision as their headers. Keep the
960-sample transform and SBR enabled. The FAAC headers must include
`faac_encoder_info.drm_sbr_bits`. Enable the optional PS encoder for HE-AAC v2.
From the Dream source directory, with the FAAC source tree in `../faac`, run

    meson setup build/faac ../faac --prefix="$PWD/build/codecs" -Dfrontend=false -Dencoder-ps=true -Dencoder-usac=true
    meson install -C build/faac
    cmake -S . -B build/native -DUSE_QT=OFF -DENABLE_FAAC3=ON -DCMAKE_PREFIX_PATH="$PWD/build/codecs"
    cmake --build build/native

For qmake, expose the installed `faac` and `faad3` pkg-config files and add
`CONFIG+=faac3`. The native option replaces the legacy AAC library loader.

Use the existing AAC controls or set `codec=AAC` in the transmitter service.
For Modes A–D, `audiosamplerate` signals a 12 or 24 kHz AAC core rate.

| Profile | audiomode | sbr | PCM rate | Samples per channel |
| --- | --- | --- | --- | --- |
| AAC-LC | mono or stereo | 0 | 12 or 24 kHz | 960 |
| HE-AAC v1 | mono or stereo | 1 | 24 or 48 kHz | 1920 |
| HE-AAC v2 | pstereo | forced on | 24 or 48 kHz | 1920 |

For regular stereo in Modes A–D, use a 24 kHz core. If the FAAC build lacks PS, Dream
uses regular stereo with a 24 kHz core. If it lacks SBR, Dream uses AAC-LC.
The SDC follows the profile used for transmission. FAAD3 receives all three
profiles when its SBR and PS decoders are enabled.

For Mode E, use `--mode-e-codec aac` for 48 kHz AAC-LC or
`--mode-e-codec aac24` for 24 kHz AAC-LC. The 48 kHz option requires
[FAAC and FAAD3 with Mode E support](https://github.com/Drm-tools/faac/commit/dd0ff165dc2dd99cc5cd832fb23ad9d35e4fbf6e).
Dream primes the encoder with silence before consuming programme audio.
The current FAAC encoder buffers two frames, adding 40 ms at 48 kHz or
80 ms at 24 kHz. Each Mode E audio superframe still spans 200 ms.

To test native Mode E transmission and reception, add
`-DENABLE_MODE_E_TESTS=ON` to the native build above, rebuild and run
`ctest --test-dir build/native -R modee_faac --output-on-failure`.

To cross-check both directions and FDK priority, add `-DENABLE_VENDORED_FDK=ON`
and `-DENABLE_CODEC_TESTS=ON` to the CMake invocation above, rebuild and run
`ctest --test-dir build/native --output-on-failure`. Alternatively, build
`DreamTests/DrmAacTests.pro` with `CONFIG+=faac3` and run `tst_drmaac`.
Add `CONFIG+=system-fdk` if the DRM fork is installed via pkg-config.

### FAAC xHE-AAC transmission

Enable `-Dencoder-usac=true` when building FAAC and `-DENABLE_FAAC3=ON`
when building Dream. Select xHE-AAC in the transmitter or set
`codec=xHE-AAC` in the service section. Dream checks the loaded library's
`FAAC_LIB_USAC` flag. A build without USAC can still supply AAC-LC and
the enabled HE-AAC profiles.

With both encoders installed, use the following command to select FAAC for
DRM30 and DRM+ radio transmission for one session.

```sh
DREAM_XHE_ENCODER=faac dream -t
```

Omit the environment variable to keep FDK first. This selection leaves
AAC-LC, HE-AAC, DRTV and the receiver unchanged.

FAAC supplies raw USAC access units at 48 kHz. Dream converts the
AudioSpecificConfig to SDC type 9 and adds the DRM xHE-AAC frame CRCs
and border directory. Automatic selection lowers the rate when the
encoder's frame length would require more than 15 entries per superframe.
An explicit Mode E rate must fit as requested.

## Console transmitter

Service keys: `codec` (AAC, xHE-AAC), `audiomode` (mono | stereo | pstereo),
`sbr` (0|1), `audiosamplerate` (12000|24000|48000 where allowed). Input and
output may be "-" (stdin/stdout, stereo) or "-mono". The transmitter stops
at end of input. For IQ output use an IF of 5000 Hz or more (default 6000);
at 0 Hz the signal does not decode.

## xHE-AAC settings

Select xHE-AAC and open **Codec Parameters** to choose mono or stereo and set
the live loudness target. Dream signals this level to receivers in the
DRM static configuration. FDK uses the live loudness setting. With FAAC,
match the source loudness to the signalled level before encoding. In the service
section of Dream.ini, `xheloudness` accepts whole LUFS from -31 to -10.
Missing or invalid values use -23 LUFS.

The encoder uses 48 kHz PCM. Dream selects the bit rate from the audio capacity
left after signalling and framing. If stereo cannot fit, Dream retries in mono.

## Tested

Loopback through Dream's own receiver and the fdk decoder, 10 kHz (mode B,
SO_3, protection level 1, CS_3_SM): xHE-AAC mono, AAC mono, HE-AAC mono and
stereo, HE-AAC v2. Unit tests: `DreamTests/XheAacTests.pro` (13),
`DrmAacTests.pro` (12).

## Limits

- Tested over RF on the bench only (sBitx transmitter into a dummy load, received with Dream on a
  second sBitx and an AirSpy); not with a third-party receiver.
- FDK xHE-AAC uses independent frames about 0.85 s apart. FAAC 3.2 uses a
  32-frame interval (about 1.37 s at 2,048 samples per frame and 48 kHz).
  Both allow at most 15 frames per audio
  super frame; ASF limited to 4096 bytes.
- HE-AAC uses long blocks only.
- AAC / HE-AAC frame size: the encoder is capped at the payload rate (AACENC_PEAK_BITRATE). If the
  encoder still cannot fit the payload (plain AAC below about 3 kbit/s, HE-AAC below the SBR table
  minimum, 4 kbit/s mono at 12 kHz core in the vendored fdk), whole frames are dropped and a warning
  is printed. Tested down to 4.8 kbit/s mono HE-AAC (mode B, 4.5 kHz, 16-QAM, protection 0); quality
  at the lowest rates has not been assessed.
- Narrow bandwidths (4.5 / 5 kHz): the SDC with 4-QAM (`sdc=CS_1_SM`, the default) is too small for
  the xHE-AAC audio entity (type 9) and for the service label, which are then dropped (a warning is
  printed): set `sdc=CS_2_SM`. With it xHE-AAC mono decodes at mode B, 5 kHz and 4.5 kHz, 16-QAM,
  protection 0 and 1, and mode A 4.5 kHz, at 4-6 kbit/s. Below 6 kbit/s needs the vendored fdk-aac
  (the stock open-source xHE-AAC encoder fails to open under 6 kbit/s because the SBR tuning table
  starts there); audio quality at 4 kbit/s is not assessed.

## MDI input (`--mdiin`)

Instead of encoding local audio, the transmitter can take its multiplex (FAC, SDC and MSC) from a
content server over MDI (DCP, AF/PFT over UDP, TCP or a file) and only do the channel coding and the
modulation. The content server of the BBC (`mdigen` in https://github.com/Drm-tools/wscs, branch
`rafael2k-main`) can produce DRM AAC, HE-AAC, HE-AAC v2 and xHE-AAC, several services and data (MOT
slideshow).

    dream --mdiin dump.mdi -O -            # console (no X needed), raw s16le stereo on stdout
    dream --mdiin 127.0.0.1:9998           # UDP; without --mdiin the normal transmitter

With a display a small window shows the address, the output device, Start/Stop and the state of the
input. See docs/MDI-INPUT-DESIGN.md.
