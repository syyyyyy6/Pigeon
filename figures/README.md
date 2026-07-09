# Figures

Generated paper or thesis figures can be written here.

Example:

```powershell
python scripts\plot_primrose_grid.py `
  --input results\supplementary_20260708_112325\full_grid_r1.csv `
  --out-dir figures `
  --fixed-clusters 512 `
  --fixed-records 16000 `
  --fixed-batch 1000
```

Generated `.png` and `.pdf` files are ignored by default so that drafts do not
accidentally add large binary files. Remove those ignore rules if you want to
publish final figures in the repository.
