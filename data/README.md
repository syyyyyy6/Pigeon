# Data

This directory contains small sample inputs used for smoke tests and examples.

Included files:

- `c4_smoke_3.txt`: tiny text corpus for local checks.
- `c4_smoke_3_auto.txt`: generated tiny text corpus.
- `c4_smoke_3.emb.txt`: precomputed smoke embedding file.
- `smoke_pca_192.txt`: small PCA projection for Tiptoe-style smoke runs.
- `tiptoe_pca_192_c4_10k.txt`: PCA projection fitted for the C4-10K setting.

Large raw corpora and generated embeddings are intentionally excluded from the
Git repository. Regenerate them with the scripts in `scripts/` or keep them as
local-only files under `data/`.

Example:

```powershell
python scripts\prepare_c4_text.py `
  --input D:\data\c4_shards `
  --output data\c4_text_1m.txt `
  --limit 1000000 `
  --max-chars 2048
```
