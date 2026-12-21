# Before/after noise and speech measurements

These scripts build the test scenes, render them through two plugin versions and measure the processed samples. The recordings are not in this repository: EARS (CC BY-NC 4.0), ESC-50 (CC BY-NC 3.0) and the kbsim key samples (no licence file) are for local testing only.

Run everything from an empty working folder with Python 3.11+ and `numpy scipy soundfile matplotlib faster-whisper`. `M` is the path to this folder.

1. Get the recordings: `python M/fetch_ears.py dl/ears`, `python M/fetch_esc.py dl/esc`, unpack [kbsim](https://github.com/tplai/kbsim) to `dl/kbsim/`, and save the EARS `transcripts.json` in `dl/ears/`. Create the folders first. EARS is about 280 MB.
2. Build the scenes: `python M/corpus.py`. The seeds are fixed, so the audio is identical every time.
3. Build `tve_render` for the current source. For an older version, compile `tests/render.cpp` against that version's `src` folder.
4. Render: `python M/jobs.py new_def cal`, then `tve_render out/new_def.jobs gateAmount=0.75`. Use `gateAmount=1` for maximum.
5. Measure: `python M/measure.py held,held2 new_def:1536`. The number is the reported latency (v0.4.1 is 512).
6. Word retention: `python M/wer.py held new_def:1536`.
7. Listening files: `python M/listen.py listening`. It expects the tags `f4_def`, `f4_max`, `f5_def` and `f5_max`.

`tune`, `dev` and `dev2` were used for tuning. `held` and `held2` share no speaker, key switch or ESC-50 fold with them. If you tune against the held sets, replace them.

| Column | Meaning |
| --- | --- |
| loud, nz | % of 10 ms noise-only frames above −55 dBFS peak, and % that are not exactly zero |
| false-open/min | separate bursts above −55 dBFS per minute of noise |
| drop, dropS | % of speech frames, and of strong speech frames, more than 20 dB down after loudness matching |
| on, off | the same for the first and last 60 ms of each phrase |
| tail | ms from the last strong speech frame to digital silence (2400 = never) |
| ploud, pnz | loud and nz during pauses in speech scenes |
| pump | spread of the gain over strong speech frames, in dB |

## Other voices and many mics

- `phone.py make`, then `phone.py measure tag:latency ...`: a phone on speaker or a person at set levels below the user.
- `wide.py make`, then `wide.py measure tag ...`: 24 speakers on ten simulated mics, including mic setup. Render with `tve_render <jobs> setup=1`. `FULL=1` lists each mic and speaker.

Set `SPLIT=tune` while changing the gate and `SPLIT=held` only to confirm the result.
