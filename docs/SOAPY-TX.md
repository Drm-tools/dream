# Direct SDR transmission

Dream can stream the modulator's complex I/Q samples directly to a SoapySDR
transmitter. The same output works with the ordinary transmitter and the MDI
modulator. GNU Radio and an audio loopback device are unnecessary.

## Build and device support

Install the SoapySDR and libsoxr development packages (`libsoapysdr-dev`
and `libsoxr-dev` on Debian). Set `-DENABLE_SDR_TX=ON` when configuring
[Dream with CMake](../README.md#building-the-qt-6-application). Set
`-DENABLE_SOAPYSDR=ON` independently for SoapySDR reception.

The Windows x64 ZIP includes HackRF, LimeSDR, PlutoSDR and USRP modules.
Extract the whole ZIP and run `bin\dream.exe` or `bin\cdream.exe`. Keep
`bin`, `lib` and `share` together. Run `.\bin\SoapySDRUtil.exe --info` to check
loaded modules. Windows USB drivers may need to be installed separately.

The bundle includes the default [UHD 4.10 firmware and FPGA images](https://github.com/EttusResearch/uhd/blob/v4.10.0.0/images/manifest.txt)
for USRP1, B100, B200, B210 and USRP2. For USB models, UHD loads the images
from `share\uhd\images`. Check the active directory with
`.\bin\uhd_config_info.exe --images-dir`. See `README.txt` if another UHD
installation overrides the bundled path. The Ethernet USRP2 boots from
an [SD card prepared separately](https://files.ettus.com/manual/page_usrp2.html).
Extracting the ZIP does not update that card.

For other builds, install the SoapySDR module for the radio separately.
Use `SoapySDRUtil --find`
to identify it and `SoapySDRUtil --probe="driver=…,serial=…"` to check TX
channels, rates, tuning ranges, gain names and antenna ports. Discovery can
also list receive-only devices. Dream requires a TX channel supporting
interleaved complex 16-bit integers (CS16) or floats (CF32).

## Using the transmitter

Starting SDR output can transmit RF. For bench tests, use a suitable dummy
load and begin at minimum gain. Check that the selected radio and frequency
are appropriate for your setup.

1. Open the transmitter with `dream -t`, or the MDI window with
   `dream --mdiin ADDRESS`.
2. In the transmitter, choose **SDR only (no recording)** in **Output**.
   **Audio input** selects the sound source for the programme.
   In the MDI window, click **SDR output…** and select
   **Use SDR output instead of the sound card**.
   Click **Find devices** or enter the SoapySDR device arguments. Use a serial
   number when several devices share a driver.
3. Enter the DRM reference frequency in Hz. Leave **Sample rate** blank to
   use the value shown for the selected radio, or enter a supported rate.
   Select the TX channel. Dream opens the radio to read its gain range without
   starting a stream. If the query fails, check the device and click **Retry**.
4. Check **Gain (dB)** before transmitting. Dream selects −6 dB when supported
   and otherwise uses the minimum. For example, a B100 reporting −20 to 0 dB
   starts at −6 dB. The control is disabled for fixed gain. Named stage overrides
   are optional and take precedence over the overall gain. Click **OK**.
5. Check the frequency on the SDR button. The **I/Q** slider next to it
   starts at +0.0 dB. Click **Transmit RF** (**Start** in the MDI window).
   You can move this slider during TX. Stop before changing the destination
   or editing device settings.

The SDR selection lasts for this session. Opening the application again
defaults to sound output for DRM30 or I/Q file output for DRM+ unless the
command line explicitly requests SDR TX.

### USRP B100 on USB 2.0

Dream defaults to 1 MS/s on a B100 and 8 MS/s on other devices. Both the
audio and MDI transmitters use this selection. An explicit rate stays in
effect when switching devices. Clear the field to restore automatic selection.

At 8 MS/s, 16-bit I and Q require 32 MB/s before packet headers, already
the [B100 link budget in UHD](https://github.com/EttusResearch/uhd/blob/v4.10.0.0/host/lib/usrp/b100/b100_impl.hpp).
At 1 MS/s the payload is 4 MB/s. This setting changes the transport rate
without changing the DRM channel bandwidth.

If the SDR underrun counter grows, hover over the SDR button to check the
actual rate and the separate live audio counters. Compare 1 and 2 MS/s
with the same audio source and gain settings. Record the change in each
counter over the same time interval.

### Checking the transmitted I/Q

Open **Settings → TX spectrum…** or use **TX spectrum…** next to the I/Q
meter in the audio or MDI transmitter. Opening the analyzer does not start
transmission or open another radio. It samples the digital stream accepted
by SoapySDR after resampling and I/Q gain. A separate RF receiver is needed
to measure the radio, amplifier, propagation or received SNR.

* Zero on the horizontal axis is the configured DRM frequency. Use **Span**
  to zoom out and look for images. **Full rate** includes the entire sampled band.
* The cyan trace shows a Hann-windowed FFT in dBFS per bin. A bin-centred
  complex tone at full scale reads 0 dBFS. **Peak hold** keeps the highest
  observed level in each bin in orange until reset or a new transmission.
* **99% bandwidth** excludes 0.5% of the snapshot's power at each edge of
  the sampled band. Zooming the plot does not change this estimate.
* **I/Q peak** is the largest complex magnitude in the snapshot. The full-scale
  warning stays on for the session, including if gain protection blocks a
  sample between snapshots.

### HackRF TX gain

When the driver offers both VGA and AMP, the dialog shows IF gain and an
independent RF amplifier checkbox. The amplifier defaults to off. Raising
IF gain leaves it off, including above 23 dB. The equivalent console setting
is `--sdr-gains AMP=0,VGA=30`. A complete pair takes precedence over
`--sdr-gain`. Aggregate gain alone still lets the driver switch the amplifier.

### Digital I/Q gain and peak level

The slider adds 0 to 12 dB to both I and Q after resampling. It also works
with fixed-gain hardware. Changes ramp over 10 ms. Changing the selected
device or channel resets the boost to zero.

For DRM30, **Match sound card** sets the digital gain to +12 dB when
the sound card's amplified output is enabled and to 0 dB otherwise. It
does not change hardware gain. The amplified sound card multiplies samples
by four (+12.04 dB). Direct SDR starts at unity, even with that option
checked. A +12 dB boost matches the amplified reference within 0.05 dB
before clipping, mixer adjustments or external processing.

Compare **RMS** (mean I² + Q² in dBFS over about 100 ms) at the same
modulation and audio settings. Check the TX log for driver-reported gain
stages. On a B100 with BasicTX, for example, a DAC gain of −6 dB still
attenuates the signal independently of the digital boost. On HackRF,
compare with the same VGA gain and RF amplifier state. Receiver MER is a
quality measurement and cannot establish absolute RF output power.

**Peak** shows the largest complex sample magnitude since the last display
update, in dBFS relative to unit magnitude. It cannot tell you the RF power
in watts or detect distortion in an external amplifier. Increase the gain
gradually and leave room for higher peaks. At +6 dB, sample amplitude nearly
doubles. If a boosted peak reaches full scale, Dream stops before sending
the affected block. Lower the I/Q gain before restarting.

### Independent input and output clocks

With live sound-card input, the SDR sets the pace. Dream buffers about
1.6 seconds of audio before starting transmission. It reads stereo audio
in 20 ms blocks and adapts the audio sample rate before encoding. The
modulator continues to produce a full DRM frame every 400 ms of SDR time.
Audio files and standard input bypass this correction.

The SDR button shows the audio correction in parts per million (ppm).
A negative value means Dream is shortening audio from a faster input.
Hover over the button for audio underrun and overrun counts. The console
logs these values every ten seconds. These counters are separate from
underruns reported by the SDR driver. A missing audio frame produces
silence while the buffer refills. Three consecutive missing frames stop TX.

Live MDI uses the same controller and two-channel resampler. It measures
packet age plus queued output and adjusts the modulated I/Q, because the
input already contains encoded services. Both paths let the buffer settle
for 20 to 60 seconds before applying corrections. Each correction is
limited to ±2000 ppm and changes by at most 5 ppm per DRM frame.

## Command line

For unattended operation supply the driver and frequency explicitly. The
following example uses a local MDI source. Replace the sample device arguments
with those of the intended transmitter before use.

```sh
dream -n --mdiin 9998 --sdr-tx 'driver=hackrf,serial=SERIAL' \
    --sdr-frequency 14300000 --sdr-rate 8000000
```

For normal audio input replace `--mdiin 9998` with `-t` and the desired
audio input options. The console build also accepts these SDR options.

| Option | Meaning | Default |
| --- | --- | --- |
| `--sdr-tx` | SoapySDR device arguments including driver | Off |
| `--sdr-frequency` | DRM reference frequency in Hz | Required for SDR TX |
| `--sdr-rate` | Device sample rate in complex samples/s | 1000000 on USRP B100, 8000000 otherwise |
| `--sdr-channel` | Zero-based TX channel | 0 |
| `--sdr-gain` | Overall gain in dB | −6 dB when supported, otherwise minimum. Omitted for fixed gain. |
| `--sdr-gains` | Comma-separated stage overrides such as `VGA=4` | None |
| `--sdr-sample-gain` | Digital I/Q gain in dB, 0 to 12 | 0 |
| `--sdr-bandwidth` | Hardware filter width in Hz | Device default |
| `--sdr-antenna` | TX antenna port | Device default |
| `--sdr-clock` | Clock source | Device default |
| `--sdr-settings` | Comma-separated device settings as `key=value` | None |

Dream subtracts the configured IF from the requested reference frequency.
For example, 14,300,000 Hz with a positive 6,000 Hz IF tunes the radio to
14,294,000 Hz. Enter the reference frequency without manually compensating.
The hardware filter is separate from the DRM spectrum occupancy.

The modulator keeps its normal signal rate. SDR TX uses positive complex I/Q
and bypasses the sound-card Hilbert filter, channel format and amplification
controls. Modes A–E keep I/Q in floating point through any MDI clock
correction and resampling to the device rate. For CS16 radios, conversion
to 16-bit integers at the device rate prevents a raised noise floor across
the original sample bandwidth. CF32 radios receive floating-point samples.
The radio paces writes. One additional
DRM frame can wait while the worker streams the current frame.

The SDR button and console report underruns when the driver provides them.
If the radio stalls or the active stream runs out of input for one second,
Dream stops the stream. Check the input, supported sample rate, host load
and USB throughput. A failed SDR setup does not fall back to audio output.

## Hardware-free tests

The Linux CI test in `DreamTests/tst_txfilter.cpp` checks the transmit
filter across a symbol boundary. It measures gain at every carrier frequency
for modes A–D and requires at least 70 dB rejection at the corresponding
mirror frequencies when the bands are separate. At zero IF it checks that
the filter preserves wanted carriers on both sides of DC.

From the repository root on Linux, run the same mock driver test as CI.

```sh
g++ -std=c++11 -O2 -pthread DreamTests/tst_soapytx.cpp src/sound/SoapyTx.cpp \
    -lSoapySDR -lsoxr -o /tmp/test-soapytx
/tmp/test-soapytx
```

The test exercises both stream formats, IF compensation, device controls,
a tone below half a 16-bit step at both 48 and 192 kS/s, live gain changes,
peak measurement, overload protection,
packet sizing, short writes, timeouts, underruns, continuity across frames,
invalid settings and cleanup. It does not measure RF quality.
