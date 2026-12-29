# ShaftScope

When a camera mount shakes, is the vibration synchronized with a spinning motor or coming from a separate source? ShaftScope compares two steady-speed recordings from a three-axis accelerometer. It tracks the shaft frequency and twice that frequency, then looks for a shared peak away from both. Applications include robot cooling fans, test rigs and motors running at steady speed.

## Reproduce an experiment

Linux or WSL, GNU Make and a C++20 compiler with Linux SPI headers. No external libraries. Replay works without hardware.

```sh
make test
./shaftscope demo 1800 > slow.csv
./shaftscope demo 2400 > fast.csv
./shaftscope compare slow.csv 1800 fast.csv 2400
./shaftscope spectrum slow.csv > spectrum.csv
```

Each ten-second simulation includes shaft rotation, its second harmonic, a fixed 93 Hz component, gravity and seeded Gaussian noise. Example results on GCC 14:

| Band | Slow Hz | Fast Hz | Slow RMS g | Fast RMS g |
|---|---:|---:|---:|---:|
| Shaft | 30 | 40 | 0.08478 | 0.08486 |
| Twice shaft | 60 | 80 | 0.02829 | 0.02828 |
| Shared candidate | 92.97 | 92.97 | 0.05658 | 0.05658 |

The first two rows use **supplied RPM** to choose where to measure energy. They do not estimate speed. A fixed candidate is the strongest common bin by minimum power outside a 3 Hz exclusion zone around those orders. Even noise can yield a candidate. Inspect both spectra before interpreting it. Two speeds cannot prove a fault or identify its cause.

## Instrument a bench rig

Use a Linux SBC with a dedicated four-wire ADXL345 on an enabled spidev bus. See the [ADXL345 datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/adxl345.pdf) for the electrical interface and register map. The driver changes the device configuration. Use a dedicated device with no competing driver. Attach the sensor to a stationary housing with the rig powered off. Keep the mounting and orientation unchanged between runs.

1. Confirm the device path and read/write access. Use a tachometer or controller telemetry for actual steady RPM.
2. At the first stable speed run `./shaftscope capture /dev/spidev0.0 > run1.csv`. Check the exit status. Use a fresh filename for each run.
3. Repeat at a second speed at least 150 RPM apart. Run `./shaftscope compare run1.csv 1800 run2.csv 2400` with your measured speeds. Valid range is 300–11000 RPM.
4. Repeat each speed several times. Compare against unloaded and motor-off spectra. Check for clipping and verify the sample clock against a known reference before reporting absolute amplitudes or frequencies.

## Design and limitations

- SPI mode 3 at 2 MHz. Device ID check, stream FIFO, six-byte burst per sample, signed little-endian conversion and nominal 3.9 mg/count scaling. Capture buffers 8,000 samples before writing CSV to avoid disk stalls. A full FIFO or long polling gap aborts the capture. Linux scheduling and sensor clock drift can still introduce timing errors.
- CSV requires zero-based consecutive indices and three axes in g at nominal 800 Hz. Replay accepts 2,048 to 480,000 rows. The index checks file continuity only. It cannot reconstruct samples lost inside the device.
- Remove each axis mean, apply a periodic Hann window, compute a 2,048-point FFT, sum one-sided power across axes and average windows with 50% overlap. Ignore partial trailing windows. Bin spacing is 0.390625 Hz. Band RMS is the square root of summed power within ±1.2 Hz. Changing speeds, aliasing above 400 Hz and overlapping harmonics can confound interpretation.
- Tests use a fake register bus, analytic sinusoids and CLI replay. Physical hardware validation remains open. No motor actuation or automatic maintenance decisions.
