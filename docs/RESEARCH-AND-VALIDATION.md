# Research and release validation
Date: 2026-12-20
## Primary references
- Elgato Wave Link packaging: https://docs.elgato.com/wave-link/audio-effects/packaging/ — Windows VST3, 48/96 kHz support, 512-sample maximum Wave Link block. Handle varying host block lengths regardless.
- JUCE AudioProcessor: https://docs.juce.com/master/classjuce_1_1AudioProcessor.html — variable host block sizes and setLatencySamples.
- JUCE terms: https://juce.com/get-juce/ — dual licensing; review applicable version and distribution obligations before sharing binaries.
- RNNoise: https://github.com/xiph/rnnoise — lightweight neural denoiser candidate, BSD-3 source license; do not assume separate downloaded weights have identical redistribution terms (see https://github.com/xiph/rnnoise/issues/284).
- DeepFilterNet: https://github.com/Rikorose/DeepFilterNet and https://arxiv.org/abs/2305.08227 — 48 kHz real-time neural enhancement research, pretrained-weight availability and reported single-thread performance; benchmark on target PCs. Confirm code AND each model license.
- VoiceFilter-Lite: https://arxiv.org/abs/2009.04323 — streaming enrollment-conditioned separator for ASR, useful architecture research but not a ready-to-use full-band voice audio plugin.
- TargetVoice (Interspeech 2025): https://www.isca-archive.org/interspeech_2025/pallala25_interspeech.html — evidence for low-latency enrollment-conditioned extraction. No usable checkpoint or redistribution right verified in this project.
- Candidate REAL-TSE causal BSRNN baseline: https://github.com/oucxlw/Target-Speaker-Extraction-202612 — 16 kHz, 32 ms claimed algorithmic delay, 27.2M params; requires independent benchmark, full-band strategy, primary checkpoint and license verification. Likely unsuitable for lowest-spec default without optimization.
- pluginval: https://github.com/Tracktion/pluginval — cross-host validation tool.
- Microsoft DNS Challenge: https://github.com/microsoft/DNS-Challenge — noisy speech samples and evaluation direction; respect each dataset license.

## Engineering decisions
Conventional spectral subtraction provides a low-resource fallback without external pretrained weights. A 50%-overlap square-root Hann STFT gives unit reconstruction at unity gain and predictable latency. Room noise statistics are captured separately during calibration and committed only if speech calibration succeeds. Gain reductions are smoothed; downward expansion is preferred over a rigid hard gate. Peak protection is a sample-peak envelope limiter. Calibration does not learn speaker identity or an EQ curve; there is no claim of voice-specific separation.

Next: evaluate RNNoise versus DeepFilterNet on representative microphones and Intel i5-7400-class CPU. Build each in isolation; compare latency including resampling and staging, callback peak load, memory, artifact rate, quality. Evaluate target-speaker extraction separately using microphone bandwidth preserving models, not ASR-only systems. Select no model unless released weights, license, streaming state, exact input/output contracts and performance can be verified. A model must actively separate concurrent talkers, not only classify target speech. Local enrollment should use explicit consent, validation and deletion. No background learning of speaker identity.

## Release gates (all pending unless core tests explicitly cover)
1. Build x64 Release using pinned dependency; run CTest and pluginval strictness 5/10, including GUI tests.
2. 48/96 kHz, mono/mono and stereo/stereo with 1–512 sample blocks and variable host blocks; reopen plugin, save/restore state, switch rate, close UI, bypass, multiple instances. Run Wave Link on Windows.
3. Test real recordings: target alone (quiet voice, whispers, plosives, loud callouts), interference alone, overlapping target + background voices across same/different sexes, TV/music, keys, mouse, fans, HVAC, echo. Use consented recordings. Include SM7B/Cloudlifter, budget USB and headset mic captures. Compare with Elgato noise removal + ReaGate + comp, and unprocessed reference, level matched.
4. Measure clean speech SI-SDR/STOI and listening quality; report background attenuation separately for target absent/present. Don't infer speaker rejection from stationary noise reduction. Record clipped sound, missed syllables and musical noise.
5. Define pass thresholds after baseline: aim at 6 dB or more stationary noise improvement without substantial intelligibility loss; target speaker extraction should be assessed separately, with across-speaker failure rates. Aim under 20 ms added latency in standard mode, no audio callback deadline misses during actual gaming. Record every threshold as a target, not guarantee.
6. Benchmark on i5-7400-class and modern CPU, normal/loaded gaming, 48/96 kHz, UI open/closed, 24hr stability, CPU p50/p95/p99 and max callback time. Report callback budget separately from OS CPU utilization; test frame-time impact and memory.
7. Verify installation and uninstall; preserve old chain. Confirm third-party licenses and update manifests, no downloads or cloud during audio processing.
8. Verify interface screenshots and all controls: alignment at 760x540, 900x640 and 1260x896, DPI 100–200%, live metrics, unavailable feature states, accessibility/keyboard focus, bypass and calibration cancellation. Do not ship fake indicators or fabricated benchmark data.

## Current test context
The portable regression suite generates deterministic input and exercises the audio engine. The recorded-speech comparison below uses spoken digits mixed with generated noise. Host validation was performed on Linux. Windows Wave Link, listening quality across microphones, and performance while gaming remain release checks.

## Desk noise and shared-room setup in v0.3.2

The pause expander uses separate opening and closing criteria and a hold, as used in broadcast gate designs. It checks for sustained speech-band energy across short frames, using lookahead already available in the STFT. This keeps individual peaks from immediately opening the gate. [OBS noise gate implementation](https://github.com/obsproject/obs-studio/blob/master/plugins/obs-filters/noise-gate-filter.c)

Short high-band transients use a bounded reduction in the existing overlap-add path. WebRTC illustrates a more elaborate transient suppressor with detection and suppression stages. Xiph RNNoise documents a hybrid recurrent noise suppression path and the model files it requires. These are references for evaluating stronger future suppression under the plugin's CPU and latency budget. [WebRTC transient suppression](https://github.com/webrtc-sdk/webrtc/blob/main/modules/audio_processing/transient/transient_suppressor_impl.cc) · [Xiph RNNoise paper and implementation](https://github.com/xiph/rnnoise)

The room check estimates the quiet portion of its level distribution and skips the average noise spectrum after a loud interruption. It can extend the room window or keep the previous room settings and continue measuring foreground speech. Voice capture excludes brief high-crest spikes and isolated clipped frames. A continuous competing speaker can still interfere with calibration and can pass through processing.

In the gate-only comparison, three Free Spoken Digit Dataset clips were normalized to −43 dBFS RMS and mixed with Gaussian noise at −53 dBFS RMS. v0.3.2 reduced idle portions by 27.0 dB, compared with 20.8 dB in v0.3.0. The level of each spoken segment in the mix stayed within 0.23 dB of the input. The portable tests also exercise synthetic click/desk transients, clipped samples, a quiet room, and a busy-room fallback. Verify real desk recordings and overlapping voices in Wave Link on the target Windows machine. [Free Spoken Digit Dataset, CC BY-SA 4.0](https://github.com/Jakobovski/free-spoken-digit-dataset/tree/26eb9aaf76e81b692f806f9140c2d2777410d7a1)

The v0.3.2 Linux VST3 passed pluginval strictness 10. The launcher's validation profile produced 17 passing tests with a compatible JUnit report on Linux. The core tests passed from a fresh source ZIP extraction, and the same DSP code passed AddressSanitizer and UndefinedBehaviorSanitizer.

In a DSP-only Linux run at 48 kHz mono with 128-sample blocks, v0.3.2 used 13.51 µs median thread CPU time with Noise Removal on and 3.19 µs with it off. The previous DSP used 13.08 µs and 3.04 µs for the same synthetic workload. Separate wall-clock runs on the shared machine recorded occasional deadline misses, so these figures describe thread CPU work under the test workload. Processing still adds 512 samples (10.7 ms) at 48 kHz. Windows callback timing and dropouts during a game remain to be measured.

## Home and Advanced validation in v0.4.0

The Linux VST3 passed pluginval strictness 10 and CTest. A separate VST3 host opened the compiled editor, checked 900×640 and 760×540 layouts, and drove the controls with simulated mouse and keyboard input. The checks covered live input, clipping and silence, audition switching, calibration cancel and completion, the stored measured EQ and levels, independent Automatic/Manual modes, numeric entry, scoped EQ reset, and enabling Noise Removal from Home. The host also verified bypass alignment at 44.1, 48 and 96 kHz and a preset state round-trip.

The processor, parameter IDs and DSP sources are unchanged from v0.3.2. The separate host produced the same measured levels on the prior speech and desk-noise fixture. Native Windows and the Wave Link hardware check remain pending for v0.4.0.

### Windows build kit test fix

A Windows x64 build produced the VST3 and Standalone executable, then CTest reported an immediate segmentation fault in the DSP test executable. The test suite allocated one large engine per case inside its main function. Building the original suite on Linux with stack-slot reuse disabled reproduced the immediate crash under a 1 MiB stack limit. The reported main stack frame was about 3.5 MiB. Moving the test instances to heap storage reduced the reported frame to about 40 KiB and the complete suite passed with the same stack limit. The build kit still runs CTest and plugin validation before installation. A native Windows rerun of the fix is pending.

## Gate and transient checks in v0.4.1

The upper end of the gate strength control raises the required speech-band evidence, deepens attenuation, and shortens reopening leakage after a phrase. A steep, sharp impact can delay opening while the gate is already closed. Noise Removal detects sudden bass-dominant bursts and only cuts the lowest FFT bins, using the existing processing delay. Gate threshold trim adjusts the automatic opening level. Older presets receive a neutral 0 dB trim.

The Linux comparison used mono at 48 kHz, a common saved mic profile, Gate strength at 100%, Noise Removal at 72%, and the other effects enabled. Each value below is the level of the interference left in the output relative to the input interference, estimated by subtracting a matched render without the event. Nonlinear processing can contribute to that residual. The desk thump is synthetic. Knocks, mouse clicks, typing and crying are recorded reference sounds. Recorded speech fixtures were normalized to fixed levels and mixed with generated room noise.

| Isolated event or condition | v0.4.0 | v0.4.1 |
| --- | ---: | ---: |
| Synthetic desk thump during pause | −1.2 dB | −63.8 dB |
| Recorded mouse clicks during pause | +4.8 dB | −55.3 dB |
| Recorded typing during pause | +5.8 dB | −54.6 dB |
| Three recorded wood knock clips during pauses | +3.7 to +4.9 dB | −55.3 to −6.9 dB |
| Synthetic desk thump during speech | +0.3 dB | −3.2 dB |
| Background talker during speech | +5.3 dB | +5.3 dB |
| Two isolated distant-speech clips, v0.4.1 trim raised to +7 dB | +5.7 to +5.9 dB | −54.3 to −54.2 dB |

The six clean soft, normal and loud speech excerpts changed by less than 0.3 dB relative to v0.4.0, including the run with +7 dB trim. This is an excerpt-level measurement. The strong setting can still reject very soft speech or let through a loud nearby voice or cry. A broadband knock during speech remained audible. The portable suite adds regressions for ringing impacts, desk thumps after speech, a raised threshold, and low thumps during voiced audio.

A synthetic Linux DSP benchmark at 48 kHz mono with 128-sample blocks measured 13.50 µs median thread CPU time for v0.4.0 and 13.67 µs for v0.4.1 with Noise Removal on. The processing delay remains 512 samples at 48 kHz. Wave Link validation and CPU measurements on Windows are pending.

Recorded fixtures were used for local QA. [ESC-50, revision 33c8ce9eb2cf0b1c2f8bcf322eb349b6be34dbb6](https://github.com/karolpiczak/ESC-50/tree/33c8ce9eb2cf0b1c2f8bcf322eb349b6be34dbb6) · [Free Spoken Digit Dataset, revision 26eb9aaf76e81b692f806f9140c2d2777410d7a1](https://github.com/Jakobovski/free-spoken-digit-dataset/tree/26eb9aaf76e81b692f806f9140c2d2777410d7a1)

## RNNoise and speech gate in v0.5.0

This replaces the spectral noise removal and level-based gate described above. RNNoise v0.2 was chosen because its source and released model are BSD-3, it runs at 48 kHz, and one 10 ms frame takes about 45 µs. The smaller released model was used. Its delay is 1440 samples, plus 96 for the gate fade, so the earlier target of under 20 ms added latency is not met.

RNNoise's speech probability can be fooled by dull, rapid keys while its denoiser still removes most of their energy. The gate therefore also requires most of the voice band to survive denoising. On the tuning recordings that rule cut false openings by 44% (7.1 to 4.0 per minute), with speech loss at normal and loud levels unchanged to within 0.02 percentage points.

Results, checks and limits are in [BEFORE-AFTER-v0.5.0.md](BEFORE-AFTER-v0.5.0.md). The method is in [tests/measure](../tests/measure/README.md).
