# TrapShack Voice Engine
**Engineering preview / source code** · Windows x64 VST3 target

A native, local, all-in-one microphone processor for voice chat and gaming, with a charcoal and red interface. No browser engine, networking, cloud inference or accounts.

## Preview status
Version 0.6.1 stops cutting off raised, high-pitched and shouted speech, and copes better with echoey rooms. Version 0.6.0 learns how loud you are at your mic and keeps out quieter voices and phones on speaker. Mic setup is now one step: talk normally for about five seconds. Version 0.5.0 replaced the noise removal and Smart Gate. Typing, clicks and desk knocks on their own now become digital silence in nearly all cases, and soft speech is no longer chopped at high gate strength. See the [before/after report](docs/BEFORE-AFTER-v0.5.0.md). The live Wave Link and Discord check is still pending.

Noise Removal uses RNNoise, a small speech denoiser that runs locally on the CPU. Smart Gate opens on evidence of speech, not on level alone. Voice Lock, overlapping-speaker separation, and room echo removal are future work. Other voices near the mic and crying can still pass through, especially when they overlap your speech.

## Implemented portable engine
- Mono or stereo processing in native C++. RNNoise runs at 48 kHz, and other sample rates are resampled around it. A mono mic on a stereo channel runs the model once.
- Smart Gate needs several frames of speech evidence, a clear voice band after denoising, and most of that band surviving the denoiser. Higher Gate strength asks for more evidence and closes sooner. At 50% and above, a closed gate outputs exact zeros. The processing delay lets the gate open before the word starts. It also compares each voice with yours. Voices well below your level stay out, and so do phone speakers, which lack low end.
- Optional 75 Hz rumble cut, three broad EQ bands, soft-knee compressor, de-esser, calibrated makeup gain, and a linked sample-peak limiter.
- Mic setup is one step. It counts only speech, so pauses, clicks and typing do not spoil it. It measures your level, your tone and the room between words. The gate also learns your voice by itself during use, and the learned level is saved with the preset.
- Fixed processing delay: 1536 samples (32 ms) at 48 kHz, 1463 at 44.1 kHz and 3172 at 96 kHz. Original is delay-aligned with smoothed transitions. Host and device latency are additional.
- No heap allocation, locks, file access or network use in the audio callback.
- Calibration levels persist with the plugin state, including legacy room and speech references. The automatic EQ profile and the manual settings are stored independently. An interrupted room recording never commits its average spectrum.
- JUCE wrapper source exposes host parameters, mono/stereo matched bus layouts, state persistence, latency reporting, input and output meters, a held input clipping indicator, reduction meters, and approximate callback budget.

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

Options **1** and **2** also save a ready-to-share kit in `dist/`. After option **4**, GitHub builds and tests the new version again and then publishes that kit on the [Releases page](https://github.com/Kronos-VII/TrapShack-Voice-Engine/releases). Nothing is released if the build or a test fails. Merging a pull request that raises the version does the same. A version is released only once.

The launcher uses the version in `CMakeLists.txt`. Build and install keep that version. Publish increases the patch number, for example `0.3.0 → 0.3.1`, and the tag and GitHub Actions artifacts use that same number. Use an existing clone if the GitHub repository already contains commits. For a new, empty repository, the launcher sets up the local checkout on the first publish. Git for Windows may ask you to sign in. The release commit stages the listed project source, tests, documentation, and workflow paths. Review the list before confirming.

For scripted builds, use `Build-Windows.ps1` directly. It supports `-CoreOnly`, `-Jobs` and `-JucePath`. To validate by hand, open the built `TrapShack Voice Engine.vst3` bundle in pluginval.

**Do not distribute compiled binaries until reviewing the applicable JUCE/VST3 license obligations.** JUCE is dual licensed. This project does not assign a commercial license to third-party components. It includes the RNNoise source and model, both BSD-3; see `third_party/rnnoise/COPYING` and `PROVENANCE.md`.

## Low CPU use on Windows

Use a mono signal at 48 kHz where your audio interface and host allow it. Leave Noise Removal on when you need it. In a quiet room, turning off **Noise removal** under **Advanced** removes most of the CPU cost while keeping the gate, tone, dynamics, and peak protection available. Give the host the buffer size it needs to avoid dropouts, and check **Advanced → Settings → Callback time / audio budget** with your game running.

The DSP keeps the same lookahead at each sample rate. For measurements, use a 48 kHz mono stream and observe callback time with the actual host, drivers, microphone and game running. The callback benchmark exercises the DSP separately from Windows host and driver overhead.

## Auto and manual tuning

On **Home**, check the input meter and select **Set up my mic → Start setup**. Talk normally until the bar fills. Effects start with default settings and apply a measured profile after successful setup. **Noise cleanup** adjusts Noise Removal. **Voice leveling** adjusts compressor strength in Automatic mode and links to the compressor in Manual mode. **Original / Processed** is available on every screen.

- **Vocal EQ** in Advanced starts in Automatic mode. It uses broad-band levels measured during normal speech and keeps each correction within 3 dB. The room sample helps avoid boosting bands where there is too little clean speech. Run calibration again after changing microphones, position, or input gain. Choose **Manual** to adjust Body, Definition and Brightness by up to 6 dB. The **Presence** control in **Settings** provides a broad brightness trim.
- **Compressor** in Advanced starts in Automatic mode. Your normal speech sets its threshold and ratio. **Voice leveling** controls the intensity. Choose **Manual** to set **Threshold** and **Ratio** directly. Threshold controls when compression kicks in, and Ratio controls how strongly it turns loud speech down. The gain-reduction meter shows how much compression the signal is receiving.
- EQ and compression modes are independent. Switching modes retains your adjustments, and each Manual card has its own **Reset sliders** button. Presets from older versions keep their existing settings. Recalibrate a preset that lacks measured EQ to add it.
- **Noise control** gives separate controls for Noise Removal and Smart Gate. **Output** holds the Auto gain toggle, speech target, and peak ceiling. **Settings** holds De-esser, Presence, meters and diagnostics.

## Tune the gate for a shared room

In **Advanced → Noise control**, turn on **Smart gate** and **Noise removal**. Higher **Gate strength** makes it harder for quieter sounds to open the gate and reduces leakage during pauses. It should still open for your voice. The **Gate reduction** reading shows when the gate is attenuating the mic. Use **Original / Processed** to compare while tapping the desk during a pause.

**Block other voices** starts at **0 dB**. Raise it if other people or a phone get through; 2 to 3 dB is a useful step, but it also cuts more of your soft speech. Lower it if your soft words drop out. A person as loud as you at the mic, or a voice that overlaps yours, can still pass.

## Signal order in Wave Link

Start with TrapShack as the only processor on the microphone channel so you can hear its full chain by itself. Set the interface's input gain before calibrating. Inside the plugin the order is:

```text
Noise removal → Rumble cut and EQ → Gate → De-esser → Compressor → Gain → Peak limiter
```

The gate uses the existing signal delay to open before speech. The compressor reacts to the gated and de-essed signal, and the limiter catches peaks after makeup gain. If you add external effects later, any processor that boosts level after TrapShack can push the final output above its ceiling. Track the final output level in Wave Link.

## Run core tests without JUCE
Use `cmake -S . -B build-core -DTVE_CORE_ONLY=ON` then `cmake --build build-core` and `ctest --test-dir build-core --output-on-failure`. Windows: `Build-Windows.ps1 -CoreOnly`.

## Usage after validation
For Standalone testing, select the intended input and output in the app’s audio settings. JUCE mutes input by default to prevent feedback. Use headphones before enabling monitoring. Start with your microphone's hardware gain adjusted so your loudest speech does not clip. Use **Set up my mic** and talk normally until the bar fills. Be the closest voice to the mic. Repeat setup if your microphone, distance, hardware gain or usual room noise changes. **Original** plays the unprocessed mic at the same delay, and **Processed** turns the effects back on. The comparison retains your settings. Avoid stacking multiple gates and denoisers during comparison. Compare at matched loudness to judge the processing.

## Source layout
- src/VoiceDSP.h — portable DSP and metering
- src/KeyboardCleanup.* — denoiser wrapper, resampling and speech gate
- third_party/rnnoise — RNNoise source, model and licence
- src/Calibration.h — guided capture, voice level and voice spectrum analysis
- src/VoiceTuning.h — smoothed voice EQ and soft-knee compression curve
- src/PluginProcessor.* — JUCE VST3 wrapper, host state and parameters
- src/PluginEditor.* — native UI, four consistent pages
- tests/core_tests.cpp — deterministic behavioral and stress tests
- tests/host_tests.cpp — loads the built VST3: latency, bypass, silence, presets and callback timing
- tests/measure/ — repeatable before/after measurements on recordings
- docs/test-results.txt and sanitizer-results.txt — actual local test output
- docs/RESEARCH-AND-VALIDATION.md — sources, architecture and acceptance gates
- Build-Windows.ps1 / Install-Preview.ps1 — build and optional install
- .github/workflows/windows-preview.yml — Windows CI with host validation and preview artifacts

For Windows release acceptance, verify processing in Wave Link on a headset, a USB microphone, and an XLR interface. Compare level-matched recordings against v0.1.0 and the existing Wave Link chain. Include quiet word beginnings and endings, sudden noises during pauses, and overlapping foreground and background sounds. Measure callback usage and dropouts with a game running.
