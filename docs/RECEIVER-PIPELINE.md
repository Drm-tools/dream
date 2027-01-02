# Receiver signal processing

How samples become audio and data in the Dream receiver. Written from the source
in January 2027. Names in `code` are classes, files or settings in `Dream.ini`.

Terms: a *cell* is one OFDM carrier in one symbol. FAC, SDC and MSC are the three
DRM channels: fast access (how to receive), service description, and the services.

## Overview

`CDRMReceiver::process()` in `src/DrmReceiver.cpp` runs the whole chain in one
thread, again and again.

```mermaid
flowchart TD
    IN["Sound card, SDR or file"] --> RD["CReceiveData<br/>channel selection, I/Q to real, 2X up or down"]
    RD --> MODE{"Receiver mode"}
    RD -.->|when recording| IQ["CWriteIQFile"]

    MODE -->|DRM| IR["CInputResample<br/>sample rate offset"]
    IR --> FS["CFreqSyncAcq<br/>frequency offset, mix to 6 kHz"]
    FS --> TS["CTimeSync<br/>robustness mode, symbol timing"]
    TS --> FFT["COFDMDemodulation<br/>FFT"]
    FFT --> SP["CSyncUsingPil<br/>frame sync, frequency tracking"]
    SP --> CE["CChannelEstimation<br/>equaliser, SNR, timing tracking"]
    CE --> DM["COFDMCellDemapping"]
    DM --> FAC["CFACMLCDecoder"]
    DM --> SDC["CSDCMLCDecoder"]
    DM --> DI["CSymbDeinterleaver"]
    DI --> MSC["CMSCMLCDecoder"]
    MSC --> DX["CMSCDemultiplexer<br/>up to 4 streams"]
    DX --> AD["CAudioSourceDecoder"]
    DX --> DD["CDataDecoder"]

    MODE -->|AM| AM["CAMDemodulation"]
    MODE -->|AM| AMSS["AMSS demodulator"]
    MODE -->|FM| FM["CConvertAudio<br/>copy only"]

    RSCI["MDI/RSCI input<br/>network or file"] --> DR["CDecodeRSIMDI"]
    DR --> DX2["FAC, SDC, audio and data<br/>used as in DRM mode"]

    AD --> WR["CWriteData<br/>sound card, WAV file"]
    AM --> WR
    FM --> WR
    AMSS --> SD["CUtilizeSDCData"]
    SDC --> SD
    FAC --> FD["CUtilizeFACData"]
```

Each step is a module (`src/util/Modul.h`) with its own block size. It runs only
when its input buffer holds a whole block. `SetInitFlag()` makes a module start
again with the current `CParameter` before its next block. `CParameter` also
carries the feedback between modules (offsets, modes, status).

## Sizes and times

At a signal rate of 48 kHz. Other rates (24, 96, 192 kHz) scale the sample counts.

| Mode | FFT | Guard | Symbol | Duration | Carrier spacing | Symbols per frame |
|---|---|---|---|---|---|---|
| A | 1152 | 128 | 1280 | 26.67 ms | 41.67 Hz | 15 |
| B | 1024 | 256 | 1280 | 26.67 ms | 46.88 Hz | 15 |
| C | 704 | 256 | 960 | 20 ms | 68.18 Hz | 20 |
| D | 448 | 352 | 800 | 16.67 ms | 107.14 Hz | 24 |

A frame is 400 ms, a super-frame is 3 frames. The SDC comes once per super-frame.

## DRM: from samples to cells

### 1. Input: `CReceiveData` (`src/creceivedata.cpp`)

Reads half a symbol of 16 bit stereo samples. The read blocks, so the sound card,
or a timer (`CPacer`) for a file, sets the pace of the receiver.

- Optional 2X interpolation (303 taps) or decimation (27 taps):
  `sigupratio`, `sigdownratio`.
- Channel selection (`inchansel`). The output is always one real signal:

| Setting | Processing |
|---|---|
| Left, right, mix (default), subtract | Copy or sum |
| I/Q positive, negative | Real part delayed by 50 samples plus Hilbert filter (101 taps) of the imaginary part |
| I/Q with 0 Hz IF | Shift up by 6 kHz first, then as above |
| I/Q split | Shift by a quarter of the sample rate and take the real part; uses the full bandwidth |

- Optional spectrum flip (`flipspectrum`).
- The spectrum display and the level meter take their data here.

A file at another sample rate is converted in `CAudioFileIn` by `CAudioResample`.

### 2. Sample rate offset: `CInputResample`

Converts by `Fs / (Fs - offset)` with `CResample` (12 taps, 10 phases, linear
interpolation). `Fs` is the signal rate and the offset is in Hz, so the ratio is
about `1 + offset / Fs`. The offset comes from step 6 and is limited to ±200 Hz at
48 kHz. With synchronous input (`SetSyncInput()`, simulation only) the samples are
copied.

### 3. Frequency offset: `CFreqSyncAcq` (`src/sync/FreqSyncAcq.cpp`)

*Acquisition.* Averages power spectra of 6144 samples (7.8 Hz per bin), divides
by the noise floor, and looks for the three frequency pilots at 750, 2250 and
3000 Hz above the DC carrier. They are the same in all modes. If the power differs
too much between the three places, it is taken for interference. No data goes on until this
succeeds; then the stored samples are sent on, so they are not lost. With the
band-pass filter they are dropped.

*Always.* Mixes the real signal to a complex one with the DC carrier at 6 kHz,
using the acquired offset plus the tracked one. Optional band-pass filter for the
DRM bandwidth (`filter`, off by default).

### 4. Symbol timing and robustness mode: `CTimeSync` (`src/sync/TimeSync.cpp`)

*Acquisition.* Filters to about 10 kHz, decimates by 4, and correlates each guard
interval with the end of its symbol, for all four modes.

- Mode: the correlation repeats at the symbol rate. The mode with the strongest
  line wins if it is 8 times stronger than the next. A change of mode starts the
  modules of this chain again.
- Timing: the averaged maximum gives the start of the FFT window.

*Tracking.* Only adds the correction from step 6. The module then reads a few
samples more or less for the next symbol.

Output: the useful part of one symbol.

### 5. FFT and pilots: `COFDMDemodulation`, `CSyncUsingPil`

The FFT keeps only the carriers in use. Then `CSyncUsingPil`:

- finds the first symbol of the frame by correlating neighbouring pilots;
- tracks the frequency from the phase change of the three frequency pilots
  between symbols (time constant 1 s). The result goes back to step 3.

### 6. Channel estimation: `CChannelEstimation` (`src/chanest`)

1. **Time direction** (`timeint`): a Wiener filter over the pilots of one carrier
   (default), or linear. The Doppler spread is estimated from the signal.
2. **Timing tracking** (`CTimeSyncTrack`, `timesync`): an inverse FFT of the
   pilots gives the impulse response. By default the window with the most energy
   sets the timing, back to step 4. The slow movement of the strongest path gives
   the sample rate offset, back to step 2: a first value after about 4 s, then
   slow tracking over 30 s.
3. **Frequency direction** (`freqint`): Wiener filter (default), DFT or linear.
   It uses the measured SNR and delay spread and is updated every symbol.
4. **Equaliser**: cell / channel. The magnitude of the channel goes along as the
   reliability of the cell.
5. **Quality**: SNR from the FAC cells or the pilots, MER from the MSC cells.

The time filter also needs later pilots, so the output is delayed:

| Mode | Wiener taps in time | Delay |
|---|---|---|
| A | 5 | 12 symbols, 320 ms |
| B | 7 | 10 symbols, 267 ms |
| C | 9 | 9 symbols, 180 ms |
| D | 9 | 13 symbols, 217 ms |

### Feedback loops

```mermaid
flowchart LR
    A["CInputResample"] --> B["CFreqSyncAcq"] --> C["CTimeSync"] --> D["FFT"] --> E["CSyncUsingPil"] --> F["CChannelEstimation"]
    E -->|"rFreqOffsetTrack"| B
    F -->|"iTimingOffsTrack"| C
    F -->|"rResampleOffset"| A
```

## DRM: from cells to services

### 7. Demapping: `COFDMCellDemapping`

Sorts the cells into FAC, SDC and MSC with the tables of `CCellMappingTable`.

### 8. Deinterleaver: `CSymbDeinterleaver` (MSC only)

Long interleaving spreads the cells over 5 frames (2 s), short over one. After a
start, the output begins after the first frame, with the missing cells marked as
unknown, so that decoding can begin before all 5 frames are there.

### 9. Multilevel decoder: `CMLCDecoder` (`src/mlc`)

One object each for FAC (4-QAM), SDC (4- or 16-QAM) and MSC (16- or 64-QAM, also
hierarchical). For each level of the constellation:

`CMLCMetric` → `CBitDeinterleaver` → `CViterbiDecoder` → encode again → next level

The bits found so far make the next level more certain. The MSC repeats the whole
pass `mlciter` times (default 1, so two passes). The metric is the distance to
the nearest point, weighted with the channel. At the end `CEngergyDispersal`
(spelled like this) removes the scrambling.

### 10. Use of the control channels

- `CUtilizeFACData`, each frame: checks the CRC, then sets bandwidth, interleaver
  depth, and the coding of MSC and SDC. A change starts the modules concerned
  again. The CRC also drives the receiver state, see below.
- `CUtilizeSDCData`, each super-frame: stream lengths and protection, labels,
  audio and data parameters, alternative frequencies, time.

### 11. Services

`CMSCDemultiplexer` splits the MSC frame into up to four streams.

**Audio**, `CAudioSourceDecoder`:

1. Take out the text message, if there is one.
2. Split the super-frame into audio frames and CRCs (`AACSuperFrame`,
   `XHEAACSuperFrame`).
3. Decode (`CAudioCodec`: AAC, xHE-AAC or Opus, depending on the build).
4. Convert to the sound card rate: `SpeexResampler` in builds with
   `ENABLE_SPEEXDSP`, otherwise `CAudioResample`.
5. `Reverb`: fade out bad frames, with optional reverberation (`reverb`), and fade
   in again.

**Data**, `CDataDecoder`: check the CRC of each packet, collect packets into data
units, and pass them on: MOT (slideshow, website, EPG), Journaline, Ginga.

### 12. Output: `CWriteData` (`src/DataIO.cpp`)

Blocks of 400 ms: channel selection, gain, mute, then the sound card and the WAV
file. The WAV file gets the audio before channel selection, gain and mute.

## Receiver state (DRM)

```mermaid
stateDiagram-v2
    [*] --> Acquisition
    Acquisition --> Tracking: one FAC CRC is right
    Tracking --> Signal: the next one too
    Signal --> Signal: after 2 more, timing tracking on
    Tracking --> Acquisition: no second good FAC in time
    Signal --> Acquisition: more than 10 wrong FACs in a row
    Acquisition --> Acquisition: 150 symbols without success
```

The start values are mode B, 10 kHz, long interleaver, 64-QAM MSC and 16-QAM SDC.
A signal like this is found without starting the modules again.

## AM and FM

### AM: `CAMDemodulation` (`src/AMDemodulation.cpp`)

The block size is that of one mode B symbol.

1. Carrier search: strongest line in a spectrum of 20 blocks (when enabled).
2. Band-pass filter of the chosen bandwidth, by FFT. Output is complex.
3. Mix to 0 Hz. The optional PLL follows the carrier.
4. Demodulate:

| Type | Method |
|---|---|
| AM | Magnitude, low-pass, DC removed |
| LSB, USB, CW | Real part; the band-pass filter selects the side |
| FM (narrow) | Phase change between samples, 3 kHz low-pass |

5. Noise reduction (own spectral method, or Speex if built in).
6. AGC: slow, medium, fast or off.
7. `CAudioResample` to the audio rate. The output is mono on both channels.

### AMSS: `src/AMSSDemodulation.cpp`

Runs beside the AM demodulator on a copy of the samples:

`CAMSSPhaseDemod` (PLL phase, low-pass) → `CInputResample` → `CAMSSExtractBits`
(every 4th sample, biphase bits) → `CAMSSDecode` (blocks, CRC) → `CUtilizeSDCData`

`CAMSSExtractBits` corrects the bit timing through `rResampleOffset`. It counts
256 samples per bit at 12 kHz, so it expects a signal rate of 48 kHz.

### FM receiver mode: `CConvertAudio`

Copies the input samples to both output channels. There is no demodulation, no
stereo decoding and no rate conversion in this mode.

## MDI/RSCI

- **Input** (`--rsiin`): `CUpstreamDI` and `CDecodeRSIMDI` deliver FAC, SDC and MSC
  bits, the MSC already split into streams. Steps 1 to 9 and the demultiplexer are
  not used.
- **Output** (`--rsiout`): `CSplitFAC`, `CSplitSDC` and `CSplitMSC` copy the decoded
  bits for `CDownstreamDI`. AM and FM audio is encoded first
  (`CAudioSourceEncoderRx`).

## Sample rate conversion at a glance

| Where | Class | Ratio |
|---|---|---|
| Sound file input | `CAudioResample` | fixed, file to signal rate |
| Input 2X | `InterpFIR_2X`, `DecimFIR_2X` | 2, 1/2 |
| Sample rate offset | `CResample` | close to 1, changes |
| Timing acquisition | `FirFiltDec` | 1/4 |
| AMSS bits | every 4th sample | 1/4 |
| Audio decoder | `SpeexResampler` or `CAudioResample` | fixed, codec to audio rate |
| AM audio | `CAudioResample` | fixed, signal to audio rate |
| Waterfall | `CSpectrumResample` | keeps the peaks, display only |

`CAudioResample` calculates its low-pass for the ratio (96 taps, more when the
rate is reduced). It has two ways to set the ratio:

- **Fixed output size** (sound files): the exact ratio of the two sample rates. The
  position is kept across blocks, so the number of input samples can change from
  block to block. `CAudioFileIn` allocates for `GetMaxInputSize()` once and asks
  `GetFreeInputSize()` before each read. From 44.1 to 48 kHz, half a symbol in
  mode D (400 samples) takes 367 and 368 samples in turn.
- **Fixed input size** (audio codecs, AM audio): the ratio of the two block sizes,
  which are whole numbers. Each block starts at the same position.
