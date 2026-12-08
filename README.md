# Real-Time Embedded Audio Multi-FX Processor & Spectrum Visualizer

> Bare-metal **C++20** audio DSP on **STM32F411E-Discovery** (on-board CS43L22 out + external WM8782 ADC in), paired with a **Qt 6** desktop host over USB CDC — control, streaming, and real-time spectral analysis.

![EmbeddedDSP Host — demo mode with spectrum and effect rack](docs/images/host-main.png)

**Host UI without a board:** build the Host → **Built-in Simulator** (rack/presets/spectrum; tones are Host-local for the FFT plot only).  
**Audible bench on the MCU:** enable firmware `USE_VIRTUAL_AUDIO` — on-device oscillator → full `FxChain` → I2S out (no analog in).

---

## Highlights

- **Low-latency MCU audio** — I2S + DMA double-buffering: external **WM8782** (ADC in) + on-board **CS43L22** (DAC out) on STM32F411E-Discovery
- **Static FX pipeline** — `std::variant` / `std::visit`, no vtables on the sample path
- **Shared wire contract** — one `Protocol/` + shared DSP math compiled into firmware and Host
- **Qt Host** — effect rack, 9 user presets, live spectrum, EQ magnitude overlay
- **Built-in Host simulator** — UI without a board; synthetic tones for the spectrum only (not the MCU FX path)
- **Firmware bench input** — CMake `USE_VIRTUAL_AUDIO`: `VirtualSource` → full chain → I2S DAC
- **PC unit tests** — DSP, protocol, mocked Host controller, FFT checks (no flash required)

**Stack:** C++20 · STM32F411E-Discovery · external WM8782 (I2S ADC in) · on-board CS43L22 (I2S DAC out) · Qt 6 (Widgets, SerialPort) · CMake · GoogleTest / gMock

---

## Effect rack

Six slots (manifest `C:SLOTS`), one Delay max (shared SRAM delay line):

| Effect | Notes |
|--------|--------|
| **Compressor** | Peak GR, soft knee, makeup — Threshold / Ratio / Attack / Release / Makeup / Knee |
| **Overdrive** | Soft-clip + tone LPF + level |
| **EQ** | Bass / Mid / Treble + Mid Freq and Q; overlay EQ curve on the spectrum |
| **Tremolo** | Stereo-linked LFO depth / rate |
| **Delay** | Mono `int16` line in shared buffer, interpolated read |
| **Bitcrusher** | Bit depth + downsample + mix |

Chain snapshot → flash via **PresetStore** (9 banks); Host **PresetBar** load/save.

---

## Architecture

The **effect engine runs on the MCU** (`App::Dsp::FxChain` — real-time sample processing). The Qt Host is control + visualization: it sends parameters over USB and shows the upstream spectrum; it does not process the audio signal.

| Layer | Role |
|--------|------|
| **Firmware** | **DSP engine** (all FX in the rack), I2S I/O, USB CDC, manifest, flash presets |
| **Shared** | `Protocol/*` packets & IDs; `Dsp/*` filter design / dB helpers (MCU realtime + Host EQ curve) |
| **Host** | Rack / presets / spectrum UI; `SerialDevice` or `DemoDevice` on a worker thread |

```text
┌────────────────────────────────────────────────────────────────────┐
│  Qt Host (GUI) — control + spectrum (not the FX DSP path)          │
│  MainWindow → EffectRack / PresetBar / SpectrumPanel               │
│               → AppController (int slot API)                       │
└───────────────────────────────┬────────────────────────────────────┘
                                │ worker QThread
┌───────────────────────────────▼────────────────────────────────────┐
│  DeviceSession → SerialDevice  |  DemoDevice (no MCU; local FFT)   │
│  ControlPacket TX/RX · AudioFrame → AudioFrameWorker → FFT         │
└───────────────────────────────┬────────────────────────────────────┘
                                │ USB CDC (0483:5740)
                                │ params + ACKs/reports · audio up
┌───────────────────────────────▼────────────────────────────────────┐
│  STM32F411E-Discovery — realtime FX engine (`FxChain`)             │
│  external WM8782 (I2S in) → FX → on-board CS43L22 (I2S out) · up   │
└────────────────────────────────────────────────────────────────────┘
         ▲
         │  EmbeddedDSP_Shared (Protocol + Dsp) — Host and Firmware
         └──────────────────────────────────────────────────────────
```

**Control (9 bytes):** SOF `0xA5`, command, slot, payload, CRC. High nibble = direction (`0x0*` device→host, `0x1*` host→device).

**Audio upstream:** SOF `0xA6`, **128 samples** / frame (`Protocol::AUDIO_SAMPLES`), CRC-16.

---

## Hardware

- **STM32F411E-Discovery** — MCU + on-board **CS43L22** (I2S DAC → headphone jack)
- **WM8782** breakout — external **I2S ADC** (line in); wired to Discovery I2S3 full-duplex

MCU is I2S **master** (Philips, 16-bit, 48 kHz). Set the WM8782 jumpers to **Slave 16-bit** + **48 kHz**.

| WM8782 | Discovery | Role |
|--------|-----------|------|
| DOUT / DATA | **PC11** (`I2S3_ext_SD`) | ADC → MCU (RX) |
| BCLK | PC10 | Bit clock |
| LRCK | PA4 | Word select |
| MCLK | PC7 | Master clock |
| VCC / GND | 3V3 / GND | Power |

No ADC on the bench? Build firmware with `USE_VIRTUAL_AUDIO` (on-device oscillator → full FX chain → CS43L22).

---

## Repository layout

```text
EmbeddedDSP-FX/
├── CMakeLists.txt              # ARM → Firmware; native PC → Host
├── EmbeddedDSP_Firmware/       # STM32 CubeMX + App/ (DSP, Audio, Comm, Storage)
├── EmbeddedDSP_Host/           # Qt 6 app (also buildable standalone)
│   ├── Core/                   # AppController, threading helpers
│   ├── Device/                 # Serial + Demo backends
│   ├── Processing/             # AudioFrameWorker, FFT
│   ├── Models/                 # Manifest / connection DTOs
│   └── UI/                     # Main window, rack, spectrum
├── EmbeddedDSP_Shared/
│   ├── Protocol/               # Wire types, EffectId, sample rate
│   └── Dsp/                    # BiquadCoeffs, EqToneStack, DspMath
├── tests/                      # dsp_unit_tests + host_unit_tests
└── docs/images/                # README screenshot
```

---

## Building

### Prerequisites

| Target | Needs |
|--------|--------|
| **Firmware** | `arm-none-eabi-gcc` (C++20), CMake ≥ 3.22 |
| **Host** | Qt **6** (Core, Widgets, SerialPort), CMake ≥ 3.19 |
| **Tests** | Native C++20 + Qt 6 Core (for Host tests) |

### Firmware (ARM)

```bash
cmake -B build-firmware -DCMAKE_TOOLCHAIN_FILE=EmbeddedDSP_Firmware/cmake/gcc-arm-none-eabi.cmake
cmake --build build-firmware
```

Optional lab input: CMake `USE_VIRTUAL_AUDIO` (default **OFF**) — `App::Audio::VirtualSource` instead of I2S ADC; signal still runs the full FX chain and I2S output.

### Host (Qt 6)

```bash
cd EmbeddedDSP_Host
cmake -B build -DCMAKE_PREFIX_PATH="<path-to-Qt6>"
cmake --build build
```

Or open `EmbeddedDSP_Host/CMakeLists.txt` in Qt Creator / CLion. At runtime pick **Built-in Simulator** (UI + local spectrum tones) or a COM port (real device audio upstream).

### Unit tests (PC)

From repo root (native toolchain, no ARM file):

```bash
cmake -B build-tests -DCMAKE_PREFIX_PATH="<path-to-Qt6>"
cmake --build build-tests
ctest --test-dir build-tests --output-on-failure
```

- **`dsp_unit_tests`** — effects, `FxChain`, protocol / Comm helpers (`FIRMWARE_UNIT_TESTS`)
- **`host_unit_tests`** — manifest parser, mocked `AppController`, `FftProcessor`

---

## Testing approach

Embedded bring-up is slow, so correctness is pushed to the PC first:

1. Header-only / portable DSP → native gtest (clipping, compress, EQ coeffs, chain rules)
2. `IDevice` / factory / scanner mocks → Host async paths without serial
3. Shared headers → one packet layout; CRC covered in protocol tests
