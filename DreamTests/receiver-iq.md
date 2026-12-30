# Receiver I/Q and Analog plot checks

Use a fresh working directory, a Qt build of Dream and a writable receiver
data directory. The following test uses a 13 kHz signal at 48 kS/s. It
requires no radio hardware. Stop the producer after the test.

```sh
ffmpeg -v error -re -f lavfi -i sine=frequency=13000:sample_rate=48000 -ac 2 -f s16le - | dream -I - -O null
```

1. In Analog, select **Input PSD**, **Input Spectrum**, then **Waterfall**.
   Confirm that the 13 kHz line remains visible. In either trace click to
   tune and move the bandwidth slider. Check the carrier marker and passband.
   Select **Input Spectrum** and switch to DRM and back. Check the selection
   again after a restart. An old `[AM Dialog]` setting of `waterfall=1` should
   select Waterfall if there is no `inputplot` setting.
2. Select **Record I/Q**. Check that the other window and the File menu
   reflect the same state. The filename should end in `.iq48`. Hover over
   the timer for the path. Stop after several seconds. The recording should
   stop growing immediately, at roughly 192,000 bytes per second of capture.
3. Choose **Play I/Q** and cancel. Check that the input is unchanged.
   Reopen the dialog and select the recording. Expect **I/Q Pos Split**.
   The 13 kHz tone is at +1 kHz on the signed frequency scale. The passband
   should remain aligned when playback loops. **Stop** should restore the
   original input, channel and rate. Repeat with **File → Close File**.
4. Repeat the recording and playback from the DRM window. Check that
   starting two captures within a single UTC second preserves both files.
   A zero-length file or an incomplete four-byte I/Q pair must produce a
   warning and leave the current input running.
