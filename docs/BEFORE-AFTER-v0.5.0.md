# v0.5.0 before/after report

Date: 2026-12-21. Windows 11, Ryzen 7 9800X3D, native x64 Release build.

## Why Discord lit up

v0.4.1 opened its gate on the level of the voice band. Keystrokes have as much energy there as a soft word, so they opened it. When closed, it turned the mic down by 36 to 60 dB but never to zero. Raising Gate strength only raised the level needed, which also cut off soft speech.

## What changed

- **Noise Removal** now uses RNNoise, a small speech denoiser that runs locally inside the plugin.
- **Smart Gate** opens on evidence of speech. The model must hear speech for several frames, a clear voice band must remain after denoising, and most of that band must have survived. A closed gate outputs exact zeros when Gate strength is 50% or higher.
- The delay is now 32 ms at 48 kHz. It was 10.7 ms.

## Noise alone

Percentage of 10 ms frames with peaks above −55 dBFS, on recordings not used for tuning. "Max" is Gate strength 100%.

| Sound | Scenes | v0.4.1 default | v0.5.0 default | v0.4.1 max | v0.5.0 max |
| --- | ---: | ---: | ---: | ---: | ---: |
| Sustained typing | 9 | 48.0 | **0** | 0 | 0 |
| Rapid gaming keys | 9 | 75.4 | **0** | 0 | 0 |
| Rapid gaming keys, second set | 54 | 85.7 | **0.90** | 0 | 0.37 |
| Recorded typing | 48 | 61.5 | **0.31** | 6.3 | 0.21 |
| Mouse clicks | 48 | 35.3 | **0.56** | 4.5 | 0.31 |
| Desk knocks | 48 | 35.2 | **0.46** | 9.3 | 0.25 |
| Desk thumps (synthetic) | 9 | 35.9 | **0.76** | 0.25 | 0.23 |

v0.4.1 never output digital silence. v0.5.0 is exactly silent in 98.6% or more of frames in every row, and stays below −55 dBFS throughout 89% of the scenes at default. The worst scene is loud, very fast keys (18 per second, peaking at −12 dBFS): 22% of frames at default and 12% at maximum.

## Speech

| Check, held-out speakers | v0.4.1 default | v0.5.0 default | v0.4.1 max | v0.5.0 max |
| --- | ---: | ---: | ---: | ---: |
| Speech frames lost, normal voice | 0% | 0.3% | 7.0% | 0.4% |
| Speech frames lost, normal voice over noise | 0% | 0.3% | 4.7% | 0.6% |
| Speech frames lost, soft voice | 1.5% | 1.5% | 31.6% | 2.1% |
| Speech frames lost, soft voice over noise | 0.2% | 4.0% | 27.3% | 4.6% |
| Words recognised, normal voice over noise | 99% | 99% | 93% | 98% |
| Words recognised, loud voice over noise | 91% | 92% | 82% | 92% |
| Words recognised, soft voice | 88% | 87% | 61% | 84% |
| Words recognised, soft voice over noise | 79% | 69% | 58% | 70% |
| Words recognised, whisper over noise | 90% | 63% | 34% | 58% |
| Time to digital silence after speech | never | 0.15–0.25 s | never | 0.10–0.18 s |

Words were counted by Whisper base.en. The unprocessed mic scores 79% for soft voice over noise. Normal and loud endings lost nothing. At default, normal starts lost 0–3% of their first 60 ms.

## CPU and delay

Timed through the built VST3 for 60 s per row, 128-sample blocks. A mono mic on a stereo channel costs the same as mono.

| Format | Mean, v0.4.1 → v0.5.0 | 99th percentile | Worst callback, v0.5.0 | Time allowed |
| --- | ---: | ---: | ---: | ---: |
| 48 kHz mono | 6.0 → 17.9 µs | 116 µs | 395 µs | 2667 µs |
| 48 kHz stereo | 13.2 → 31.2 µs | 173 µs | 510 µs | 2667 µs |
| 96 kHz mono | 7.1 → 14.4 µs | 83 µs | 389 µs | 1333 µs |
| 96 kHz stereo | 14.2 → 24.7 µs | 128 µs | 264 µs | 1333 µs |

Reported latency: 1463 samples at 44.1 kHz, 1536 at 48 kHz and 3172 at 96 kHz (32–33 ms).

## Checks

Passed:

- Windows x64 Release build through the build kit, CTest (core and VST3 host suites), and pluginval strictness 5
- Original is bit-exact at the reported delay, mono and stereo, at 44.1, 48 and 96 kHz
- Presets restore. All 21 v0.4.1 parameters keep their IDs and defaults, and a v0.4.1 preset loads
- No C++ heap allocation while processing. AddressSanitizer is clean
- Install and update in a temporary folder, with the old version backed up
- The built VST3 matches the measured renders to within 3e-8

Failed: pluginval strictness 10, in one test, "Discrete parameter state restoration". v0.4.1 fails it the same way. The validator sets on/off switches to fractions such as 0.79 and expects them back, but a switch rounds to on or off.

Pending: live Wave Link → Discord test, CPU with a game running, and a human listening check.

## Limits

- Very soft speech and whispers over typing lose more words than with v0.4.1 at default. Lower Gate strength or Gate threshold trim if this affects you.
- Keys struck while you talk are reduced, not erased.
- Another person talking near the mic is speech, so it can pass. This removes keyboard and room noise. It does not isolate one speaker.
- The recordings were passed through four simulated mic types, not recorded on real ones. RNNoise's training data may include some of the public recordings used here.

## v0.6.0: other voices and phone calls

v0.5.0 opened for any speech, so it let quiet phone calls through more than v0.4.1 did. v0.6.0 learns the user's level at the mic and rejects voices well below it. It also rejects small loudspeakers, which have almost no low end. Mic setup is now a single "talk normally" step that counts only speech.

Percentage of 10 ms frames above -55 dBFS while only the other voice was talking. Four held-out speakers and four simulated mics. The levels say how much quieter the other voice was.

| Other voice | v0.4.1 max | v0.5.0 default | v0.6.0 default | v0.6.0 max |
| --- | ---: | ---: | ---: | ---: |
| Phone on speaker, 8 dB quieter | 82 | 87 | 30 | 17 |
| Phone on speaker, 12 dB quieter | 76 | 85 | 22 | 10 |
| Phone on speaker, 16 dB quieter | 68 | 82 | 10 | 1.5 |
| Phone on speaker, 20 dB quieter | 49 | 79 | 2 | 0 |
| Person in the room, 8 dB quieter | 82 | 86 | 84 | 61 |
| Person in the room, 16 dB quieter | 67 | 83 | 38 | 1.5 |
| Person in the room, 20 dB quieter | 46 | 80 | 5 | 0 |
| User's normal speech lost | 6.5 | 0.3 | 0.7 | 1.7 |
| User's speech lost when 10 dB softer than usual | 15 | 0.3 | 8 | 50 |

At maximum, speaking much more softly than usual gets cut off. Run setup in the voice you normally use. A person nearly as loud as the user still gets through.

Release build, CTest and pluginval strictness 5 passed for v0.6.0. Callback timing and strictness 10 were not rerun for v0.6.0. The phone was simulated with a 350-3600 Hz speaker and room echo.

## v0.6.1: more people and more mics

24 further EARS speakers (women, men and people who gave another or no answer, ages 18 to 75), each on five of ten simulated mics and rooms. Twelve speakers were used for tuning. The table shows the other twelve, 60 sessions. Each session runs mic setup, then a phone 14 dB and a person 16 dB below the user, clicks, and several ways of talking. `tests/measure/wide.py` makes and measures them.

| Unseen speakers, mean % | v0.6.0 default | v0.6.1 default | v0.6.0 max | v0.6.1 max |
| --- | ---: | ---: | ---: | ---: |
| Normal speech lost | 1.1 | 1.1 | 2.8 | 2.8 |
| High-pitched speech lost | 40.3 | 0.5 | 40.6 | 1.1 |
| Shouted speech lost | 4.0 | 0.1 | 3.8 | 0.1 |
| Normal speech lost just after shouting | 1.9 | 2.1 | 8.5 | 9.1 |
| Speech 9 dB softer than usual lost | 21 | 22 | 89 | 89 |
| Phone heard before the user has talked much | 25 | 27 | 5.7 | 7.9 |
| Person heard | 36 | 36 | 2.6 | 3.3 |
| Clicks, keys and thumps heard | 0.2 | 0.2 | 0 | 0 |

Causes found: v0.6.0 mistook a raised voice for a phone speaker because both lack low end, and it treated the large cut the denoiser makes to an echoey voice as noise.

The cost is a loud phone close to the mic. In the separate phone test, a phone 8 dB below the user was heard 66% of the time at default (30% in v0.6.0) and 51% at maximum (17%). At 12 dB below it was 39% (22%) and 25% (10%). At 16 dB and beyond nothing changed. Block other voices now tightens the phone limit too: +3 dB at default gives 43% and 13%, and +2 dB at maximum gives 37% and 4%, but more soft speech is lost.

Setup succeeded in 58 of 60 sessions. The two rejections were a mic set so hot that it clipped, which setup is meant to refuse. The worst speaker and mic pair, a deep voice on a boomy mic, still lost 22% of normal speech at default.

Release build, CTest, pluginval strictness 5, AddressSanitizer core tests and v0.6.0 preset recall passed. Callback mean at 48 kHz mono, 128 samples: 16 us, maximum 230 us of a 2667 us budget. All mics and rooms here were simulated and all speech was English.
