# DRM+ (robustness mode E) receiver and transmitter

The main receiver has a mode selector, input selector and **Start/Stop**
button. **DRM30 (A–D)** starts automatically and also accepts sound card
input. Choose **DRM+ (E)** for wideband I/Q or run `dream --mode-e` to
preselect it. Stop reception to change the playback device under
**Audio Output → Device**. Switching modes releases the previous input.

## Listen to a recording

Select **I/Q recording** and click **Browse**, or choose **File → Open File**
in either mode. Opening a recording starts playback. Press **Start** to
replay it. The first audio service is selected automatically. Use the
numbered service buttons to switch programmes. The receiver needs several hundred milliseconds of
signal to fill the interleaver and assemble its first audio superframe.

Input must be complex baseband at 192,000 samples per second, centred on
the DRM signal. Dream checks both spectrum orientations. The supported
inputs are raw `.iq192` files (interleaved I then Q, signed 32-bit
little-endian), plus stereo WAV and FLAC with libsndfile enabled. Audio
recorded after FM demodulation cannot be used as I/Q input.

```sh
dream --mode-e -f edinburgh_medium.wav
dream -n --mode-e -f edinburgh_medium.wav --mode-e-service 2 -w programme.wav
dream -n --mode-e -f recording.iq192 -O null
```

With `-n`, Dream reports the modulation, estimated frequency offset,
service labels and final counts on stderr. Use `-O null` for a silent
decode or `-O -` for raw stereo PCM. The `-w` option directs decoded audio
to a stereo WAV file instead of the sound device. Gaps in reception are
skipped in the file.

The main receiver shows DRM text messages from the selected audio service.
The message area clears when the signal is lost or the new service has no
text. Open **View → Evaluation Dialog** (Alt+E) for frame and error counts.

## Data applications

Dream shows the application beside the service label. Click the numbered
service button to open its viewer, or use **View → Multimedia Dialog**
(Alt+U). Selecting a separate data service leaves the audio playing.
**Settings → Multimedia Settings** controls the shared data directory.

The receiver passes DAB packet applications to Dream's existing MOT
Slideshow, Journaline, Programme Guide and Broadcast Website handlers.
The website viewer requires Qt WebEngine. The decoder follows one data
stream at a time and uses the packet IDs within it. In console mode,
completed slides are reported by size on stderr.

## Use an SDR

Build with `ENABLE_SOAPYSDR=ON`. Select the radio by name in the input
selector. Use **Find devices** to refresh the list while stopped. Enter
the centre frequency in kHz and press **Start**.
The decoder needs complex I/Q at 192 kS/s. With libsoxr, Dream can
also use a radio whose lowest supported rate is higher. The **SDR rate**
selector shows the actual hardware rate and lets you switch rates during
reception. If the driver reports a range, you can type a value in kS/s
with up to three decimals and press Enter. For example, enter `1024`
for 1.024 MS/s. Dream converts the samples to 192 kS/s and reacquires the
signal. If the driver rejects a change, Dream tries to restore the previous
rate. Open **Gain** to access the gain stages and AGC offered by the radio.
Check the device index each time the hardware configuration changes.

```sh
dream -n --mode-e -I "SoapySDR device #0" -r 100000
```

The example tunes to 100 MHz. Use the actual frequency of your local
DRM+ broadcast. Dream uses the radio's default gain settings and starts at
1 MS/s for RTL-SDR when available. Otherwise it selects the lowest
reported rate that can supply 192 kS/s. DRM+ uses centred I/Q directly.

## System Evaluation

Open **View → Evaluation Dialog** (Alt+E) in either receiver mode. Dream
remembers a separate chart selection for DRM30 and DRM+. The DRM+ input
spectrum, averaged PSD and waterfall use signed frequency offsets from
the tuning centre, spanning −96 to +96 kHz. They work before lock.
Audio uses the same spectrum analyser as DRM30.

After FAC lock, the dialog shows the frequency offset, modulation, service
count and equalized constellations. SDC appears once per four frames. Its
last constellation is retained until the next block or loss of lock.
Protection levels require a valid SDC. The MSC service light follows
the selected audio decoder or data application.

The SNR estimate compares repeated samples of the cyclic prefix. Multipath
and timing errors can lower it. MSC MER compares equalized cells with the
nearest 4-QAM or 16-QAM points. Weighted MER uses the channel weights
from the equalizer. The SNR spectrum plots that weighted estimate per
carrier. These are receiver estimates, not calibrated RF measurements.

Unsupported charts and controls are disabled in Mode E. Stopping clears
the measurements. At the end of a recording the last frame remains
available for inspection.

## Reading the counters

* **FAC** counts fast access blocks that passed CRC and mode validation.
* **SDC** counts valid service descriptions. Labels may arrive separately.
* **MSC** counts recovered multiplex frames matching the signalled stream
  sizes. There is no general MSC CRC. This count alone cannot confirm
  correct audio.
* **Audio** counts PCM frames returned by the codec. The error counter
  includes rejected superframes and failed access units. A loss of FAC
  resets the interleaver and decoder, which can interrupt audio without
  incrementing the decoder error count.

## Generate a DRM+ signal

Run `dream -t` and choose **E (DRM+)** under **Robustness Mode**.
The shortcut `dream -t --mode-e` preselects E in the same window.
Choose **Audio input** under **Service 1**, enter a service label and
hexadecimal ID, then set the MSC constellation and protection level.
The codec and capacity follow the selected profile. Choose one destination
in **Output** next to the action button.

* **I/Q file only (no RF)** saves the modulated signal for replay. Choose
  a path with **Save as…** and click **Save I/Q file**. The receiver can
  open the resulting `.iq192` file.
* **SDR only (no recording)** sends the signal directly to the configured
  radio when you click **Transmit RF**. Dream ignores any file path left
  from an earlier recording. This option requires SoapySDR TX support.

For live audio, select **Live · device** in **Audio input**. For a studio
feed, choose the monitor of a dedicated programme bus and route receiver
playback to a different device to avoid feedback. Press **Stop** before
switching sources. **Open file…** selects a file instead. To return to live
input, choose the device again in the same list.

For a console loopback with a 48 kHz WAV file, use these commands.

```sh
dream -n -t --mode-e -f programme.wav --mode-e-label "Dream Test" --iq-out test.iq192
dream -n --mode-e -f test.iq192 -w decoded.wav
```

The transmitter accepts a 48 kHz sound card (`-I device`), a mono or stereo
file via libsndfile (`-f`), or interleaved 48 kHz stereo signed 16-bit PCM
from standard input (`-n -I -`). Files at 44.1 or 48 kHz work with libsndfile.
Builds with SpeexDSP also convert rates from 8 to 192 kHz divisible by 5,
including 22.05, 32 and 96 kHz. Dream duplicates mono on both channels. Each block consumes 400 ms of PCM. File and pipe EOF pad
the final block with silence and add three superframes to drain the encoder
and interleaver. An explicit stop skips this drain.

### Audio encoder controls

In **Service 1 → Audio and data**, choose **Audio codec**, **Mono** or
**Stereo**, and **Target bitrate**. Automatic keeps the stereo defaults in
the table below. Changing the codec leaves the constellation and protection
level unchanged. Dream mixes the left and right inputs equally for mono.

Before starting transmission, open **Codec Parameters** next to the start
button. The AAC dialog shows the selected encoder, AAC core rate and PCM
rate. Choosing SBR sets the core to 24 kHz. Parametric stereo also enables
SBR. For 48 kHz AAC-LC, choose mono or stereo and select the 48 kHz core.
Changing only the channels keeps an automatic profile tied to the constellation.

The xHE-AAC dialog shares its loudness target with Modes A–D through
`xheloudness` in the `[Transmitter Service 1]` section of Dream.ini.
Set the Mode E bitrate in the main window before starting transmission.

For example, to try parametric stereo at 24 kbit/s, run

```sh
dream -n -t --mode-e -f programme.wav --mode-e-codec he-aac-v2 --mode-e-bitrate 24 --iq-out test.iq192
```

- `--mode-e-codec` accepts `auto`, `aac` (48 kHz), `aac24` (24 kHz),
  `he-aac` (24 kHz core with SBR), `he-aac-v2` (SBR and parametric stereo)
  or `xhe-aac` (48 kHz, requires the xHE-AAC encoder).
- `--mode-e-channels 1` selects mono. The default is `2` for stereo.
  HE-AAC v2 requires stereo.
- `--mode-e-bitrate` sets the target in whole kbit/s. Use even numbers for
  xHE-AAC. Set it to `0` for automatic allocation.

The displayed ceiling accounts for framing and any slideshow. The encoder
can impose tighter limits. Dream checks the settings before opening the
output and reports when FDK would change an explicit AAC bitrate. Unused
multiplex capacity follows the streams as zero fill (ES 201 980 §6.2.3).
With MDI input, configure audio on the content server.

Dream carries one locally encoded audio service with short ID 0.
To send a picture alongside the audio, use **Service 1 → MOT slideshow**
or add `--mode-e-slide station.png` to the transmitter command. Choose
a PNG or JPEG up to 1 MiB. Dream repeats the image in stream 1 at
5.12 kbit/s including framing. Small images arrive faster. Clear the
field to return the full capacity to audio.

The default label is `Dream DRM+` and the test service ID is `0xD00001`.
Use `--mode-e-label` (up to 16 characters) and `--mode-e-id` (decimal)
to change them. The SDC uses rate 1/2 by default. Select
`--mode-e-robust-sdc` for rate 1/4.

| `--mode-e-qam` | Default audio profile | EEP 0 | EEP 1 | EEP 2 | EEP 3 |
|---|---|---:|---:|---:|---:|
| 4 (default) | HE-AAC stereo, 24 kHz core with SBR | 37.20 | 49.68 | 59.60 | 74.48 |
| 16 | AAC stereo, 48 kHz core | 99.36 | 122.40 | 149.04 | 186.32 |

Values are usable multiplex kbit/s including framing and CRCs.
`--mode-e-protection` defaults to 2. Level 0 provides the most redundancy.
Both profiles take 48 kHz PCM. Build with `ENABLE_VENDORED_FDK=ON` for the
tested DRM AAC encoder. A build without a compatible encoder reports an
error before opening the output.

### MDI input from a content server

Use the [WSCS Mode E example](https://github.com/Drm-tools/wscs/blob/mode-e-mdi/examples/services-mode-e.xml)
to generate a raw DCP AF file or send UDP to localhost. Run the transmitter
with the same `--mode-e` switch used by the receiver.

```sh
dream -n -t --mode-e --mdiin dump.mdi --iq-out test.iq192
dream -n --mode-e -f test.iq192 -w decoded.wav
dream -n -t --mode-e --mdiin 9998 --iq-out live.iq192
```

Omit `-n` to open the Qt MDI dialog. Choose an I/Q filename or configure
SoapySDR, then click **Start**. The content server supplies the FAC, SDC,
service labels and encoded streams. No audio encoder or PCM input is used.

The [TS 102 820 V4.1.1](https://www.etsi.org/deliver/etsi_ts/102800_102899/102820/04.01.01_60/ts_102820v040101p.pdf)
input uses DMDI major version 1, robustness 4, EEP, 4-QAM or 16-QAM, and
up to four streams. Supply the current type 0 in the first SDC of each
superframe. Dream aligns to the SDC, checks CRCs and lengths and reorders
packets by logical frame count within a bounded window. A gap outside the
window, an invalid group or a one-second timeout after synchronization
stops transmission. A UDP sender stopping normally also causes this timeout.
End files on a four-packet boundary. Each group yields exactly 76,800
complex samples. Include trailing programme time for interleaver drain.
Live UDP to SDR uses the shared TX clock correction. This is asynchronous
operation without TIST-scheduled SFN transmission.

### SoapySDR output

Build with `ENABLE_SDR_TX=ON`. Choose **SDR only (no recording)**, select
the device, enter the DRM centre frequency in Hz and confirm with **OK**.
Only **Transmit RF** activates the radio. Keep the output connected to a suitable test setup.
The spectrum view monitors digital samples before the radio hardware.
The live gain slider changes digital I/Q level. The configured radio gain
is independent.

The console accepts the [usual SDR options](SOAPY-TX.md) with
`-n -t --mode-e`. Choose exactly one destination, either `--iq-out` or
`--sdr-tx` with `--sdr-frequency`. The output is centred at zero IF and
the radio rate must be at least 192 kS/s. Live sound card input uses the
existing SDR-driven clock compensation. The file generator runs as fast
as the computer permits.

## Implementation and tests

The reference is [ETSI ES 201 980 V4.3.1](https://www.etsi.org/deliver/etsi_es/201900_201999/201980/04.03.01_60/es_201980v040301p.pdf).
The Qt transmitter and receiver each use one worker for all DRM modes.
Modes A–E share sound card capture, SDR clock adaptation, level meters,
audio superframe packing, SoapySDR output and receiver audio routing.
The complex input bypasses the narrowband IF conversion used for modes A–D.

* Clause 8 defines the 432-sample transform, 48-sample guard, 40 symbols
  per frame, reference positions and channel mapping at this sample rate.
  Acquisition correlates the cyclic prefix and gain references over a
  frame. It searches ±32 carriers and interpolates the channel between
  pilots within each symbol.
* Clause 7 defines the 244 FAC cells, 936 SDC cells, two MSC modulation
  schemes, six-frame interleaver and protection levels. A superframe
  contains four groups of 7,460 useful MSC cells followed by two dummy
  cells. The Mode E decoder handles the six-output mother code.
* Clauses 5 and 6 define the FAC and SDC fields and mapping of two
  100 ms logical frames to one 200 ms audio superframe. The receiver
  uses Dream's audio parsers and codecs. Both directions use SDC types
  0, 1, 5 and 9. Clause 6.6 packet data uses the same encoder and decoder
  as modes A–D. The receiver decodes the text field of the selected
  audio service. Synchronous data, packet FEC recovery and
  alternative-frequency switching remain outside this path.
* The transmitter assembles four multiplex frames, applies the six-frame
  interleaver and maps two dummy cells at the end of each superframe.
  Time, gain and AFS references follow tables 57–61. A 12-sample cyclic
  overlap and continuous 257-tap low-pass filter shape the output.

Add `-DENABLE_MODE_E_TESTS=ON` to the normal CMake configuration and run
the following commands from the source directory.

```sh
cmake --build build --target dream tst_modee tst_modee_evaluation
ctest --test-dir build -R '^modee' --output-on-failure
```

The Debian package build enables these tests. The C++ tests cover
channel coding and receiver measurements. Python 3 adds MDI framing
and CRC checks. With vendored FDK, the Python tests also run a local
PCM → I/Q → PCM loopback across both constellations, all four equal
protection levels and both SDC rates. It checks the recovered tones in
the left and right channels and a multi-packet MOT slide. No test in this set enables RF.

For an optional end-to-end check with the local Edinburgh trial archive,
build with `ENABLE_SNDFILE=ON` and `ENABLE_VENDORED_FDK=ON`. The script
compares two 16-QAM audio services and checks the first 30 seconds of an
inverted 4-QAM recording. It uses a temporary directory. No recording is
included in the repository.

```sh
python3 DreamTests/modee_replay.py build/dream "/path/to/DRM Samples.zip"
```

The captures exercise HE-AAC with SBR, equal protection and 48 kHz stereo
output. Mode E xHE-AAC, unequal protection, mobile multipath and live
broadcast reception still need independent signal tests.
