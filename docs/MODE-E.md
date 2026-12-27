# Receiving DRM+ (robustness mode E)

Use **View → DRM+ (Mode E) receiver** in the Qt receiver, or run
`dream --mode-e`. The menu opens a separate Dream process. Release the
SDR in any other receiver before selecting it here.

## Listen to a recording

Choose a file with **Browse** and press **Start**. The first audio service
is selected automatically. Choose a different short ID in **Service** to
switch programmes. The receiver needs several hundred milliseconds of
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

## Use an SDR

Build with `ENABLE_SOAPYSDR=ON`. Select **SoapySDR receiver**, click
**Find receivers**, select a device and enter the centre frequency in kHz.
The device must support complex reception at 192 kS/s. Check the device
index each time the hardware configuration changes.

```sh
dream -n --mode-e -I "SoapySDR device #0" -r 100000
```

The example tunes to 100 MHz. Use the actual frequency of your local
DRM+ broadcast. The input uses the existing SoapySDR receive driver and
the radio's default gain settings.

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

## Implementation and tests

The reference is [ETSI ES 201 980 V4.3.1](https://www.etsi.org/deliver/etsi_es/201900_201999/201980/04.03.01_60/es_201980v040301p.pdf).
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
  uses Dream's audio parsers and codecs. It reads SDC types 0, 1 and 9.
  Data applications, text display, alternative-frequency switching
  and Mode E transmission are outside this receiver.

Add `-DENABLE_MODE_E_TESTS=ON` to the normal CMake configuration and run
the following commands from the source directory.

```sh
cmake --build build --target dream tst_modee
ctest --test-dir build -R '^modee$' --output-on-failure
```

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
