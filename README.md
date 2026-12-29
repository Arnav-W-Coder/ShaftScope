# ShaftScope | Live motor vibration monitor

Track a motor at a known steady speed. ShaftScope reads an ADXL345 over Linux SPI or generates a reproducible signal, computes spectra in C++20 and shows persistent changes in a local browser. A separate comparison tool helps distinguish vibration synchronized with shaft motion from a fixed-frequency source.

## Run the live experiment

Linux or WSL, Make, a C++20 compiler with Linux SPI headers and Python 3.10+ with SQLite. No package downloads or accounts are required once those tools are installed.

```sh
make test
python3 monitor.py
```

Open [127.0.0.1:8766](http://127.0.0.1:8766). Leave it running for 36 seconds. Switch between overall vibration, shaft frequency and the second harmonic. Ctrl+C stops acquisition. Start a new run to compare it with an earlier one using the history selector.

### What to look for

The simulated 1,800 RPM shaft runs at 30 Hz. Every 36 seconds its amplitude rises from 0.09 to 0.32 g between seconds 12 and 24. The 60 Hz harmonic and independent 93 Hz component remain unchanged. The table records a local simulated run. Times are based on sample indices, excluding browser polling delay.

| Elapsed | State | Overall RMS | Interpretation |
| --- | --- | ---: | --- |
| 2.56 s | Learning | 0.0731 g | First complete window |
| 11.52 s | Stable | 0.0731 g | First check against frozen reference |
| 14.08 s | Watch | 0.2280 g | Elevated readings |
| 16.64 s | Alert | 0.2292 g | Overall and shaft bands persist above limits |
| 29.44 s | Stable | 0.0731 g | Three recovery windows |

### Hardware monitoring

Follow the bench setup below first. Only start on a known healthy machine at steady speed. Substitute the actual device and measured RPM.

```sh
python3 monitor.py --device /dev/spidev0.0 --rpm 1800 --healthy-start
```

The first seven overlapping windows (10.24 seconds) become the reference **on every start**. An existing fault during calibration may be missed. Keep load, mounting and speed consistent. The detector tracks changes in amplitude. It cannot identify bearing failures, predict remaining life or replace machine protection.

### Data path

1. A dedicated C++ acquisition thread feeds an 8,192-sample bounded ring. A second thread computes a new spectrum every 1,024 samples (1.28 seconds). Queue saturation stops acquisition instead of silently joining discontinuous data. This is a soft real-time design.
2. Each line from `./shaftscope stream demo 1800` carries the exclusive sample count, overall RMS, 1× and 2× band RMS, peak Hz above bin 2, and 200 display maxima. Python checks line width, finite values and sequence continuity. The dashboard uses reduced spectra. The RMS calculations use full resolution.
3. Each band has its own threshold equal to its reference median plus the largest of 0.015 g, half the median and six scaled median absolute deviations (scale 1.4826). Three consecutive exceedances trigger an alert. Three readings below 90% of that limit clear the band. These are experimental heuristics. Overlapping windows are correlated.
4. SQLite WAL stores derived metrics and states in `shaftscope.sqlite`. The writer prunes data older than 30 days every 256 windows and on the first frame. Only the current spectrum lives in memory. Use `--db PATH` to isolate machines. Run one monitor per database.
5. A loopback-only HTTP server serves the dashboard and JSON at `/api`. Use `/api?3` for run 3. The dashboard lists the latest 50 runs and shows the last 240 windows per run. For full history query the database directly.

```sql
SELECT run, n / 800.0 AS elapsed_s, rms, shaft, harmonic, reason
FROM frames WHERE state = 'Alert' ORDER BY run, n;
```

### Verification

`make test` exercises register transactions, queue overflow and wraparound, spectral normalization, CSV validation, threshold persistence, corrupt stream rejection, database retention and an accelerated 36-second C++ to Python simulation. The fake SPI bus checks software behavior only. Physical timing, calibration and detection accuracy on real machines remain unverified.

## Two-speed comparison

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
