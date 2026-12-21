# RNNoise provenance

- Source: https://github.com/xiph/rnnoise, tag `v0.2` (commit `904a876dce1f9ab8860c0a5000ed151f9f6eef58`), BSD-3-Clause, see `COPYING`. Only the files needed for inference are included and none are modified.
- Model: https://media.xiph.org/rnnoise/models/rnnoise_data-0b50c45.tar.gz, the version pinned by the v0.2 `model_version` file.
  Archive SHA-256: `4ac81c5c0884ec4bd5907026aaae16209b7b76cd9d7f71af582094a2f98f4b43`
- `src/rnnoise_data.c` is that archive's `rnnoise_data_little.c` (SHA-256 `cf38e20a2c78e3e6080f848f3c045ea2c646abdea985e2097228e8ec3c803bef`) with its `#ifndef DISABLE_DEBUG_FLOAT` blocks removed. Those blocks hold float copies of the int8 weights and RNNoise's own default build excludes them. The weights that are compiled are unchanged.
- The little model was chosen on the tuning recordings: about half the false speech detections of the full model on keyboard and mouse noise, near-identical speech retention, and about a third less CPU.

Everything is compiled in. Nothing is downloaded, and no audio leaves the computer.
