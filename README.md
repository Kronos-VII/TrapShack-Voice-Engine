# TrapShack Voice Engine
**Engineering preview / source code** · Windows x64 VST3 target

A native, local, all-in-one microphone processing project designed for voice chat and gaming. Black #090909 and Netflix-red #E50914 product identity. No browser engine, networking, cloud inference, accounts or artificial status indicators.

## Preview status
Version 0.1.0 passed Windows pluginval strictness 5 after installation. Version 0.3.0 adds automatic and manual tuning. Build and validate this version on Windows before using it in Wave Link.

The preview removes stationary or slowly changing noise using conventional spectral processing. It includes a level-based adaptive gate and microphone level calibration. Voice Lock, overlapping-speaker separation, neural denoising, and room echo removal are future work. Background voices and crying can still pass through, especially when they overlap your speech.

## Implemented portable engine
- Fixed-capacity stereo or mono, native floating-point C++ with FFT-based spectral noise suppression and a measured quiet-room noise estimate.
- Adaptive expansion with a smoothed detector, separate opening and closing thresholds, and a hold to protect quiet syllables and word endings. The detector uses the existing processing delay for lookahead.
- Optional 75 Hz rumble cut, three broad EQ bands, soft-knee compressor, de-esser, calibrated makeup gain, and a linked sample-peak limiter.
- One-button guidance through room sound, normal speech, quiet speech, and a loud callout. Brief room interruptions can be ignored when enough steady audio remains. If the capture clips or lacks a usable level, the app keeps the active calibration and explains what to retry.
- Fixed processing delay: 512 samples at 44.1/48 kHz, 1024 at 96 kHz, 2048 at 192 kHz. Bypass is delay-aligned with smoothed transitions. Noise Removal off and bypass keep the same delay while skipping FFT work. Host and device latency are additional.
- No audio-callback heap allocation, locks, I/O, network or model inference in the engine.
- Calibration levels persist with the plugin state, including legacy room and speech references. The automatic EQ profile and the manual settings are stored independently. The spectral noise profile is transient and adapts during quiet frames. An interrupted room recording never commits its average spectrum.
- JUCE wrapper source exposes host parameters, mono/stereo matched bus layouts, state persistence, latency reporting, real output level history, reduction meters, a held input clipping indicator, and approximate callback budget.

## Build and install on Windows

Install Visual Studio 2022 Build Tools with **Desktop development with C++** and a Windows SDK, plus CMake 3.22+ and Git for Windows. Add CMake and Git to PATH when installing. Extract the ZIP and double-click **`TrapShack-Tools.bat`** inside the `TrapShackVoiceEngine` folder.

| Menu | Action |
| --- | --- |
| **1** | Build the Windows x64 Release, run CTest and pluginval, then install the VST3 system-wide. Close Wave Link first and approve the administrator prompt for installation. |
| **2** | Build and validate without installing. The VST3 and Standalone outputs are in `build/TrapShackVoiceEngine_artefacts/Release/`. |
| **3** | Validate the existing build and install it. An old system-wide bundle is backed up outside the VST3 scan directory. |
| **4** | Build and validate the next patch version, show the files to publish, then commit, tag and push to the project's GitHub `main` branch after you type `PUSH`. |
| **5** | Retry pushing a release already committed locally, using the same version. |

The first build downloads pinned JUCE and the launcher downloads a checksum-verified copy of pluginval. Automated validation runs at strictness 5 with GUI tests disabled. For a manual host smoke check, open the editor in Wave Link and test live audio, bypass and state restoration.

The launcher uses the version in `CMakeLists.txt`. Build and install keep that version. Publish increases the patch number, for example `0.3.0 → 0.3.1`, and the tag and GitHub Actions artifacts use that same number. Use an existing clone if the GitHub repository already contains commits. For a new, empty repository, the launcher sets up the local checkout on the first publish. Git for Windows may ask you to sign in. The release commit stages the listed project source, tests, documentation, and workflow paths. Review the list before confirming.

For scripted builds, use `Build-Windows.ps1` directly. It supports `-CoreOnly`, `-Jobs` and `-JucePath`. To validate by hand, open the built `TrapShack Voice Engine.vst3` bundle in pluginval.

**Do not distribute compiled binaries until reviewing the applicable JUCE/VST3 license obligations.** JUCE is dual licensed. This project does not assign a commercial license to third-party components and does not include third-party model weights.

## Low CPU use on Windows

Use a mono signal at 48 kHz where your audio interface and host allow it. Leave Noise Removal on when you need it. In a quiet room, turning off **Noise removal** under **Processing** removes the FFT cost while keeping the gate, tone, dynamics, and peak protection available. Give the host the buffer size it needs to avoid dropouts, and check **Settings → Callback time / audio budget** with your game running.

The Linux callback benchmark used 48 kHz mono, 128-sample blocks, and five 30-second synthetic runs. The median for calibrated processing was 0.32% of the audio block budget with Noise Removal on and 0.10% with it off. Windows drivers, host overhead, CPU scheduling, and gaming load require measurements on the target PC.

## Auto and manual tuning

Open **Tuning** after running the 13-second microphone calibration.

- **Vocal EQ** starts in Automatic mode. It uses broad-band levels measured during normal speech and keeps each correction within 3 dB. The room sample helps avoid boosting bands where there is too little clean speech. Run calibration again after changing microphones, position, or input gain. Turn **Automatic** off to adjust Low, Mid, and High by up to 6 dB. The **Presence** control on Processing remains available as a broad brightness trim.
- **Compressor** starts in Automatic mode. Normal speech and the loud callout set its threshold and ratio. **Auto strength** controls the intensity. Turn **Automatic** off to set **Threshold** and **Ratio** directly. The gain-reduction readout shows how much compression the signal is receiving.
- You can switch between Automatic and manual tuning without rewriting the other mode's settings. Presets from older versions keep their existing settings, and the new controls start at their defaults. Recalibrate an older preset to get measured EQ.

## Signal order in Wave Link

Start with TrapShack as the only processor on the microphone channel so you can hear its full chain by itself. Set the interface's input gain before calibrating. Inside the plugin the order is:

```text
Noise removal → Rumble cut and EQ → Gate → De-esser → Compressor → Gain → Peak limiter
```

The gate uses the existing signal delay to open before speech. The compressor reacts to the gated and de-essed signal, and the limiter catches peaks after makeup gain. If you add external effects later, any processor that boosts level after TrapShack can push the final output above its ceiling. Track the final output level in Wave Link.

## Run core tests without JUCE
Linux/macOS (C++20 compiler):
```sh
g++ -std=c++20 -O3 -Wall -Wextra -Wpedantic -I src tests/core_tests.cpp -o tve_core_tests
./tve_core_tests
```
Or `cmake -S . -B build-core -DTVE_CORE_ONLY=ON` then `cmake --build build-core` and `ctest --test-dir build-core --output-on-failure`. Windows: `Build-Windows.ps1 -CoreOnly`.

## Usage after validation
For Standalone testing, select the intended input and output in the app’s audio settings. JUCE mutes input by default to prevent feedback. Use headphones before enabling monitoring. Start with your microphone's hardware gain adjusted so your loudest speech does not clip. On Overview select **Start calibration** and follow the prompts for **room** (3 seconds), **normal speech** (4 seconds), **quiet speech** (3 seconds), and **loud speech** (3 seconds). Use your normal microphone position throughout. If the room stays busy, wait for a steadier stretch. A rejected attempt leaves the previous settings active. On the Processing page adjust only what you need. Avoid stacking multiple gates/denoisers during comparison. Compare loudness-matched audio before deciding whether this is better.

## Source layout
- src/VoiceDSP.h — portable DSP and metering
- src/Calibration.h — guided capture, voice level and spectral analysis
- src/VoiceTuning.h — smoothed voice EQ and soft-knee compression curve
- src/PluginProcessor.* — JUCE VST3 wrapper, host state and parameters
- src/PluginEditor.* — native UI, four consistent pages
- tests/core_tests.cpp — deterministic behavioral and stress tests
- docs/test-results.txt and sanitizer-results.txt — actual local test output
- docs/RESEARCH-AND-VALIDATION.md — sources, architecture and acceptance gates
- Build-Windows.ps1 / Install-Preview.ps1 — build and optional install
- .github/workflows/windows-preview.yml — Windows CI with host validation and preview artifacts

For Windows release acceptance, verify processing in Wave Link on a headset, a USB microphone, and an XLR interface. Compare level-matched recordings against v0.1.0 and the existing Wave Link chain. Include quiet word beginnings and endings, sudden noises during pauses, and overlapping foreground and background sounds. Measure callback usage and dropouts with a game running.
