# DRM30 with a 4-QAM MSC

`DRM30-4QAM_MSC` is a private Dream profile for laboratory comparisons.
Enable it explicitly on the transmitter. Updated Dream receivers detect it
automatically in DRM30 mode. Conventional DRM30 receivers may reject the
multiplex or interpret it as legacy hierarchical 64-QAM.

## Operation

In `dream -t`, select robustness mode A or B and the desired bandwidth.
Choose **DRM30-4QAM_MSC (lab)** in the MSC constellation menu. Select
**4-QAM** for the SDC and **xHE-AAC mono** for audio. Start with protection
level 3. The transmitter command is `dream -t --drm30-4qam-msc`. The
profile requires local multiplexing. MDI input supplies its own FAC.

For reception, start `dream` and leave **DRM30 (A–D)** selected. Use the
ordinary DRM30 inputs. Dream reads the profile from the FAC, obtains
the protection level from the SDC and displays **4-QAM (lab)** under
**System Evaluation**. The receiver follows changes of MSC constellation
on the same input.

The original 2.4.1pre1.4qam1 receiver still requires manual selection of
**DRM30-4QAM_MSC (lab)** or `dream --drm30-4qam-msc`. Updated receivers
accept the old command line and use automatic detection. The signal format
is unchanged.

Example transmitter settings for Mode A at 20 kHz in `Dream.ini`

```ini
[Transmitter]
robustness=RM_ROBUSTNESS_MODE_A
spectocc=SO_5
msc4protlevel=3
sdc=CS_1_SM

[Transmitter Service 1]
codec=xHE-AAC
audiomode=mono
label=Test
```

Use `SO_3` for 10 kHz or `RM_ROBUSTNESS_MODE_B` for Mode B.

## Multiplex and signalling

[ETSI ES 201 980 V4.3.1](https://www.etsi.org/deliver/etsi_es/201900_201999/201980/04.03.01_60/es_201980v040301p.pdf)
defines 4-QAM MSC for robustness mode E. This profile retains the DRM30
OFDM grid, pilots, FAC and SDC coding, symbol interleaving and 400 ms
multiplex timing. It uses Mode E's equal-protection 4-QAM encoder and
soft decoder with the cell count from tables 41 and 42.

The private FAC marker uses the reserved combination of RM flag 0 and
MSC mode 01, with toggle 0 and the following RFU bit set to 1 (bit 19
counting from zero). Detection requires a valid FAC CRC and DRM30 spectrum
occupancy 0 through 5, including on lenient RSCI inputs. The RFU bit
distinguishes this profile from Dream's legacy HMmix mapping. This use
of reserved values has no ETSI assignment. The GUI identifies
this combination as a profile of the selected OFDM robustness mode.

Part A has length zero. The SDC type 0 part B protection index selects
the rate from table 29. For N useful MSC cells and rate X/Y the payload
in bytes is `floor(floor((2*N - 12) / Y) * X / 8)`. The encoder pads
the final partial byte position with zero bits before energy dispersal.
Payload includes all stream framing, audio directories, CRCs and text.

| Mode | Width | N | PL0 (1/4) | PL1 (1/3) | PL2 (2/5) | PL3 (1/2) |
|---|---:|---:|---:|---:|---:|---:|
| A | 10 kHz | 2959 | 184 | 246 | 295 | 369 |
| A | 20 kHz | 6118 | 382 | 509 | 611 | 764 |
| B | 10 kHz | 2337 | 145 | 194 | 233 | 291 |
| B | 20 kHz | 4774 | 298 | 397 | 476 | 596 |

## Verification

With the bundled FDK encoder and the settings above, the following
mono xHE-AAC encoder rates in kbit/s produced decoded audio in a clean
software loopback. A dash indicates insufficient codec capacity. Dream
reports an error before writing IF samples in these cases.

| Mode | Width | PL0 | PL1 | PL2 | PL3 |
|---|---:|---:|---:|---:|---:|
| A | 10 kHz | — | 4 | 4 | 6 |
| A | 20 kHz | 6 | 8 | 10 | 14 |
| B | 10 kHz | — | — | 4 | 4 |
| B | 20 kHz | 4 | 6 | 8 | 10 |

On Linux, build with `ENABLE_VENDORED_FDK=ON` and `ENABLE_MODE_E_TESTS=ON`.
Run `ctest --test-dir build -R '^(modee|drm30_msc4)$' --output-on-failure`.
The channel tests verify byte budgets, rate-½ reference vectors and
correction of a flipped cell. The loopback test uses 48 kHz stereo PCM and
real IF. It checks automatic decoding with a 997 Hz tone, switches between
4-QAM and 16-QAM with distinct tones in both directions, and verifies
64-QAM including legacy HMmix and HMsym signals. RF acquisition,
fading performance and the minimum usable SNR require separate measurements.
