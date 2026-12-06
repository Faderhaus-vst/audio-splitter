# Audio Splitter

Plays your PC audio on several devices at once (via Hi-Fi Cable), with clock drift correction, volume and offset per device.

Speakers, headphones and Bluetooth earbuds at the same time. Runs in the background (icon next to the clock) and can start with Windows.

Part of [Faderhaus](https://github.com/Faderhaus-vst), the free open-source plugin suite for Windows. The easiest way to install it is the Faderhaus app.

Deutsch: [docs/README.de.md](docs/README.de.md)

## How it works

```
Programs ──► Windows default output = "Hi-Fi Cable Input"
                         │  (virtual cable)
                         ▼
              "Hi-Fi Cable Output" ──► Audio Splitter ──┬──► Headphones
                                                        ├──► Speakers
                                                        └──► Monitor ...
```

1. Install a second virtual cable, e.g. the free [VB-Audio Hi-Fi Cable](https://vb-audio.com/Cable/) –
   your normal VB-CABLE stays free for Vocal Chain/Discord.
2. Windows sound: set **Hi-Fi Cable Input** as the default playback device.
3. Set **Hi-Fi Cable Input** (playback) and **Hi-Fi Cable Output** (recording) to the same sample rate, ideally 48 kHz
   (Properties → Advanced). Hi-Fi Cable does not convert by itself; Audio Splitter tells you when the rates differ.
4. In Audio Splitter pick **Hi-Fi Cable Output** as the source (suggested on first start) and switch on the devices below.

Each device has volume, mute and **delay**: delay a device on purpose, e.g. to match speakers to Bluetooth headphones
that play 150–250 ms later on their own. A timeline shows how far apart the devices are and which one to delay.

## Technology

- Every device runs on its own clock (WASAPI shared mode – other programs can keep using the devices).
- Between the source and each output sits a buffer with **clock drift correction**: it measures the fill level and
  adjusts the resampling ratio very slightly (PI controller, typically < 50 ppm). No drifting apart over hours, no clicks.
  Different sample rates (44.1/48/96 kHz) are converted on the way.
- Added latency: about 25 ms (buffer) plus each device's own latency.
- Devices that disappear (Bluetooth off, USB unplugged) are reopened automatically when they come back.
- Output to the source's own cable is blocked (it would feed back).

## Usage

- **X** closes the window, the splitter keeps running (can be turned off). Quit: right-click the icon → Quit.
- **Start with Windows** starts it invisibly with `--background`.
- `"Audio Splitter.exe" --quit` ends a running instance cleanly.
- Settings: `%APPDATA%\AudioSplitter\AudioSplitter.settings`, log next to it.

## Language

English and German. By default it follows Windows (German Windows → German, otherwise English); the **Language**
choice at the bottom of the window can fix it to English or German. The choice is stored in
`%APPDATA%\Faderhaus\settings.json` (key `appLanguage`) and shared with Vocal Chain.

## Build

Requirements: Windows 10/11, Visual Studio 2022 (Desktop development with C++), CMake 3.22 or newer, Git.

```
git clone --recursive https://github.com/Faderhaus-vst/audio-splitter.git
cd audio-splitter
cmake -S . -B build -A x64
cmake --build build --config Release
```

The `--recursive` matters: JUCE and the other libraries come in as git submodules. The built files land under `build\..._artefacts\Release\`.

Tests: `DriftTest [hours]` (simulates source and output with different clocks, rates and block sizes),
`AudioSplitterI18nTest` (no missing translation), `AudioSplitterUiLogicTest` and `DesignSystemTest`.

## License

Audio Splitter is licensed under the [GNU Affero General Public License v3.0](LICENSE).

Third-party code:

- [JUCE](https://github.com/juce-framework/JUCE) (AGPLv3 / commercial dual licence) as a git submodule in `libs/JUCE`. JUCE bundles the Steinberg VST3 SDK (MIT).
- `design/` is a copy of the [Design System](https://github.com/Faderhaus-vst/design-system) (AGPLv3); it is changed there, not here.

## Contributing

Issues welcome; this repo is maintained by the owner, pull requests may not be merged.
