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
Tests are synthetic and use deterministic noise/sine waveforms, not real microphone recordings. They exercise the audio engine, not the JUCE plugin, Windows runtime, or actual game load. Timing is wall time in the shared Linux environment, not an estimate of PC-wide CPU percentage. No voice separation, perceptual MOS or gaming performance claim is made.
