# DRTV H.265 and H.266 video in Dream

Dream can play the [DRTV format](https://github.com/rafael2k/DRTV)
in the Qt receiver for DRM30 and DRM+ (Mode E). The receiver uses one native DRM audio stream
and one synchronous video stream with the same service Short ID. A radio
can select the programme and decode its audio independently. SDC type 9
describes the audio. Type 5 signals stream mode in the DRM domain with
the tentative identifier `0x5254` (ASCII `RT`) for either codec.
Dream accepts the earlier `0xffff` for synchronous test recordings.
Neither value has a public assignment. Use these only by prior agreement. The original packet-mode receiver is available
from Git tag `archive/drtv-packet-20261230`.

For background on associating data applications with an audio service, see
[the Ginga transport paper](https://arxiv.org/abs/1811.04193). DRTV uses a separate synchronous stream
and a 90 kHz presentation clock.
The [Ginga and DRTV proposal](GINGA-VIDEO.md) describes the tentative
application identifiers and optional interactive overlay.

## Sign language

For video in Brazilian Sign Language (Libras), enter `bzs` in **Sign language**
in the transmitter or add `--video-sign-language bzs` to a video command.
Use the three lowercase letters of the appropriate ISO 639-3 code for
another sign language. Leave this field blank for ordinary video.
This identifies signing already present in the picture. The audio service
retains its own language.

The receiver displays **Video (Libras)** or the sign language code as soon
as it reads SDC type 5. The optional DRTV extension appends role `01` and
the three ASCII letters after `52 54`. For Short ID 0, stream 1, the complete
Libras entity is `0E 51 00 52 54 01 62 7A 73`. This costs four SDC bytes
and leaves MSC capacity unchanged. Earlier Dream builds recognise only
the shorter descriptor and can still play the audio of a labelled service.

## Build and test

Qt 6 builds detect the two playback codecs independently. HEVC uses
libavcodec and libavutil. VVC uses VVdeC 3. Set `ENABLE_HEVC_VIDEO` and
`ENABLE_VVC_VIDEO` to `AUTO` (default), `ON` (required) or `OFF` for each
codec. Disable both to omit the viewer.

On Debian 13 (trixie) with the [Hermes repository](https://debian.hermes.radio/hermes/)
configured, install the decoder development packages for playback.
The optional transmitter has separate dependencies.

```sh
sudo apt install libavcodec-dev libavutil-dev libvvdec-dev
```

With DRTV checked out next to Dream, run these commands from Dream's root.
Include your usual Qwt and audio options. On Linux, add `-DENABLE_ALSA=ON`
and `-DENABLE_VENDORED_FDK=ON` for the AAC playback example below.

```sh
cmake -S . -B build/video -DUSE_QT=ON -DENABLE_VVC_VIDEO=ON \
    -DENABLE_MODE_E_TESTS=ON
cmake --build build/video
ctest --test-dir build/video -R '^video_' --output-on-failure
```

The transport test checks reassembly, zero fill, loss and recovery. With
transmission enabled the tests also encode and decode HEVC and VVC where
available, including 576p25 and 480p30 with non-square sample aspect ratios.

To reproduce the pinned upstream builds, run
`bash ../DRTV/scripts/build-vvc.sh "$PWD/build/vvc"` and pass
`-DCMAKE_PREFIX_PATH="$PWD/build/vvc"` to CMake in a fresh build directory.
Check which library the resulting executable uses with `ldd build/video/dream`.

## Transmit from Dream

The Qt 6 transmitter can encode a programme directly. Enable
`ENABLE_DRTV_TX` at build time. It requires libdrtv 0.4.1 with VVenC,
DRM-capable FDK AAC, the libavformat (59 or later), libavcodec and
libavutil development packages, and `ffmpeg` on PATH. With the DRTV
checkout next to Dream and the vendored FDK source available, run

```sh
cmake -S ../DRTV -B build/drtv -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PWD/build/drtv-prefix"
cmake --build build/drtv --target install
cmake -S . -B build/video -DUSE_QT=ON -DENABLE_VENDORED_FDK=ON \
    -DENABLE_DRTV_TX=ON -DENABLE_MODE_E_TESTS=ON \
    -DCMAKE_PREFIX_PATH="$PWD/build/drtv-prefix"
cmake --build build/video
ctest --test-dir build/video -R '^video_tx$' --output-on-failure
build/video/dream -t
```

Dream defaults to **H.265 / HEVC** when libdrtv detects 8-bit x265.
Select **H.266 / VVC** for VVenC. Both use synchronous video.
The command-line equivalents are `--video-codec hevc` and `--video-codec vvc`.

In **Service 1** select **Audio + Video**, choose a source with audio,
then select the output and press **Start**. The thumbnail shows the input.
The counters report encoded two-second intervals, current frame rate, QP,
video bytes used and dropped intervals. Mode E provides separate I/Q file and
SDR outputs. DRM30 uses the usual transmitter output. For a file-only
Mode E test without RF, use

```sh
build/video/dream -n -t --mode-e --mode-e-qam 16 --mode-e-protection 1 \
    --video "$PWD/programme.mkv" --video-size 336x188 --video-fps 15 \
    --video-dar 16:9 --iq-out "$PWD/bearer.iq192"
```

Use `--video-loop` to repeat a file. Substitute `--video-stream URL`
for `--video FILE` for HTTP, HTTPS, RTSP or RTMP input. On Linux use
`--video-camera /dev/video0 --video-mic default` for V4L2 and ALSA.
For PulseAudio use `--video-mic pulse:default` or prefix a source name from
`pactl list short sources` with `pulse:`, for example `--video-mic pulse:pulse-input`.
The camera panel accepts the same names in **Audio input**. This requires
FFmpeg built with PulseAudio input support.

FFmpeg supplies timestamped video and mono PCM. Dream encodes AAC
and sends 8-bit I420 to libdrtv. This path supplies both components of
one service. MDI remains available for a prebuilt multiplex.

| Starting settings | Display | Rate | Initial HEVC QP | Initial VVC QP |
|---|---|---|---|---|
| DRM30 A/B, 160×120 | 4:3 | 8 fps | 47 | 50 |
| DRM+ E, 336×188 | 16:9 | 15 fps | 36 | 43 |

Capacity depends on the MSC configuration. Mode B at 10 kHz, 64-QAM,
protection 1 has 1,048 bytes per 400 ms. The encoder uses 411 bytes for
8 kbit/s HE-AAC with overhead and 637 bytes for video. Use 16-QAM SDC when the signalling cannot fit. A wider DRM30
channel or a more efficient MSC configuration increases video capacity.
Mode E uses a 100 kHz channel. With video enabled, it allocates 131 bytes
per 100 ms to mono AAC-LC at 24 kHz and 10 kbit/s, including room for
framing. At 16-QAM protection level 1, each 1,530-byte logical frame also carries
a 1,399-byte synchronous video field. Each active field starts with a
16-byte header. Two zero-filled guard frames leave 24,894 bytes per
two-second interval, including the picture length directory.

To use xHE-AAC with the vendored FDK build, select **xHE-AAC mono** in
the DRTV panel or add `--video-audio xhe-aac`. The default `aac` uses the
mode-specific settings above. USAC takes 48 kHz mono PCM. Its access
units can span superframes. Each superframe has a CRC-protected header
and a reverse directory of frame borders. Each access unit has a 16-bit
CRC. Dream signals the USAC configuration in SDC type 9.

| Mode | Logical audio allocation | Superframe | USAC target |
|---|---:|---:|---:|
| E | 140 bytes per 100 ms | 280 bytes per 200 ms | 10 kbit/s |
| DRM30 with at least 1,180 MSC bytes | 560 bytes per 400 ms | 560 bytes per 400 ms | 10 kbit/s |
| Smaller DRM30 multiplexes with at least 620 video bytes | 411 bytes per 400 ms | 411 bytes per 400 ms | 6 kbit/s |

The receiver shows the gross audio allocation, including framing and
padding. For example, 280 bytes every 200 ms correspond to 11.2 kbit/s.
USAC encoder lookahead is buffered internally. Only decoded priming samples
advance the programme audio. For 48 kHz xHE-AAC, the video header carries
the sample lag at the first audio superframe of each interval. This needs
a DRTV 001 V0.7.0 video receiver. Existing DRM receivers can play the audio.

The encoder adapts QP and cadence every two seconds. With the updated
libdrtv HEVC encoder, a capacity overrun preserves the longest prefix of
complete pictures that fits. The sender sets trailing directory lengths
to zero and recomputes the CRC over the shortened payload. Dream holds the
last picture until the next interval. Earlier receivers discard intervals
with zero lengths. VVC and intervals whose initial IDR cannot fit still
require dropping the entire interval. Choose
smaller pictures or increase `--video-qp` if this persists. The programme
delay is six seconds plus `--video-buffer` (0 to 60 in even seconds,
default 0 for HEVC and 10 for VVC). This gives nominal programme delays
of 6 and 16 seconds respectively. The fixed six seconds cover capture,
encoding and transmission, two seconds each. Use `--video-buffer 2` for
an eight-second delay. Additional buffering absorbs encoding jitter. It cannot
increase the bearer capacity. Allow time for the final interval to drain
when using a finite file.

For SoapySDR output, the radio clock paces the multiplex through the
bounded I/Q queue. File output uses the system clock. To diagnose a
reception problem, set `DREAM_MODEE_TRACE=1` on both processes. Dream
logs Mode E timing and FAC losses, periodic signal measurements and
SoapySDR transmit queue waits over 2 ms. The timestamps use monotonic
milliseconds and can be compared on the same host. A queue wait alone
does not establish that the radio underrun counter increased.

## Playback

For a Mode E recording generated with the transmitter above,
use the Qt receiver with AAC and an ALSA playback device on Linux.

```sh
build/video/dream --mode-e -f /absolute/path/to/bearer.iq192 -O default
```

Dream demodulates the recording, reassembles each coded sequence and
decodes it in a worker thread. The same receiver handles
live SDR input. Audio and video play in Dream.

Select the service marked **Video** and open **Multimedia** (Alt+U).
The viewer starts decoding at a complete random access picture. After a
packet loss it waits for the next one. Use real-time audio output when
replaying I/Q recordings. Fast replay can skip entire sequences.

The implementation supports two-second closed sequences with HEVC Main
(8-bit) or VVC (8-bit or 10-bit) 4:2:0 pictures up to 960 × 576. It schedules pictures using
the DRM logical frame number and the fixed two-second presentation offset.
AV2 playback is unavailable.

The status line identifies the current time reference.

* **Audio clock** uses the estimated playback position of the same service's
  AAC or marked 48 kHz xHE-AAC audio. The ALSA output reports software and device queue lengths.
  Dream accounts for the decoder delay reported by FDK and the extra
  concealment block in DRM30. The reference is updated after a 400 ms
  superframe in modes A and B or a pair of 100 ms logical frames in mode E.
  The viewer waits if audio stalls.
* **Local timer** uses a monotonic timer when there is no matching audio
  reference. This includes PCM piped to an external player, audio outputs
  without queue timing and unmarked xHE-AAC. A discontinuity invalidates
  the USAC position until the next sample reference. External buffering can
  affect lip sync.

The sender must allow for encoder priming. See the [DRTV timing experiment](https://github.com/rafael2k/DRTV/blob/main/docs/experiments.md#audio-and-video-timing)
for a file-based measurement. Physical display and loudspeaker delay remain
unmeasured.
