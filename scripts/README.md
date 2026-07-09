# Scripts

Utilities in this directory support data preparation, embedding generation,
PCA fitting, and result plotting.

- `prepare_c4_text.py`: convert C4 JSONL or JSONL.GZ shards to one text item
  per line.
- `download_c4_sample.py`: helper for downloading a small C4 sample.
- `tiptoe_embed.py`: emit one Tiptoe-style semantic embedding.
- `tiptoe_fit_pca.py`: fit a PCA projection consumed by the C++ embedding
  backend.
- `precompute_tiptoe_embeddings.py`: precompute embeddings for a corpus.
- `plot_primrose_grid.py`: render the six-panel Primrose-style experiment
  figure from a CSV grid.
- `setup_python_env.ps1`: helper for installing Python dependencies.
