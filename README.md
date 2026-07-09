# Pigeon: Encrypted Content Retrieval and Delivery

This repository contains the C++17 prototype and experiment scripts for
**Pigeon: Encrypted Content Retrieval and Delivery**.

Pigeon is a privacy-preserving retrieval and delivery system for encrypted
digital resources. It separates public metadata discovery from protected
payload access: metadata descriptors are used for semantic discovery, while
selected encrypted records are fetched through Batch-PIR and decrypted only
after sender-controlled authorization.

## Repository Layout

```text
Pigeon/
  CMakeLists.txt
  README.md
  requirements.txt
  LICENSE
  .gitignore
  src/              C++ protocol entities, retrieval logic, benchmarks
  tests/            Protocol tests
  scripts/          Python and PowerShell utilities for data and plots
  configs/          Example experiment settings
  data/             Small sample data and PCA projection files
  results/          CSV experiment outputs
  figures/          Generated figures for papers or reports
  third_party/      External Batch-PIR source code used by CMake
```

## Implemented Flow

1. A service provider issues blind-signature-style admission tokens.
2. A sender uploads encrypted records and public metadata descriptors.
3. The bulletin board stores encrypted records, clustered public descriptors,
   and an OPRF evaluation helper.
4. A retriever performs clustered discovery and local descriptor ranking.
5. The retriever fetches selected complete records through Batch-PIR.
6. The sender releases the password after anonymous payment, and the retriever
   decrypts the selected payload locally.

The cryptographic layer in this prototype preserves the protocol shape for
experiments, but it is not production cryptography.

## Prerequisites

- CMake 3.16 or newer
- A C++17 compiler
- Microsoft SEAL 4.1 for the Vectorized Batch-PIR backend
- Python 3.10 or newer for data processing and plotting scripts

Optional Python dependencies are listed in `requirements.txt`. The default C++
demo can run with a lightweight hashing embedding backend; the Tiptoe-style
semantic embedding backend additionally requires `sentence-transformers` and
`torch`.

## Build

From the repository root:

```powershell
cmake -S . -B build `
  -DCMAKE_BUILD_TYPE=Release `
  -DPIGEON_USE_FAISS=ON `
  -DPIGEON_FETCH_FAISS=ON `
  -DPIGEON_USE_VECTOR_BATCH_PIR=ON `
  -DCMAKE_PREFIX_PATH=D:/path/to/seal-4.1.2-install

cmake --build build --target Pigeon
cmake --build build --target PigeonTests
```

For quick local checks without the external PIR dependency, disable the real
Batch-PIR backend:

```powershell
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DPIGEON_USE_VECTOR_BATCH_PIR=OFF
cmake --build build --target Pigeon
cmake --build build --target PigeonTests
```

## Run

```powershell
.\build\Pigeon.exe --demo-only
.\build\PigeonTests.exe
```

Example benchmark:

```powershell
.\build\Pigeon.exe --benchmark-only `
  --records 32 `
  --queries 3 `
  --clusters 4 `
  --topk 1 `
  --output-csv results\smoke_benchmark.csv
```

## Text Experiments

Prepare a text corpus with one document or metadata string per line:

```powershell
python scripts\prepare_c4_text.py `
  --input D:\data\c4_shards `
  --output data\c4_text_1m.txt `
  --limit 1000000 `
  --max-chars 2048
```

Run a single text benchmark:

```powershell
.\build\Pigeon.exe --benchmark-only `
  --corpus data\c4_text_1m.txt `
  --records 10000 `
  --queries 100 `
  --clusters 256 `
  --topk 1 `
  --skip-recovery `
  --output-csv results\single.csv
```

Run a Primrose-style parameter sweep:

```powershell
.\build\Pigeon.exe --sweep-grid `
  --corpus data\c4_text_1m.txt `
  --dataset-label C4-sample `
  --output-csv results\pigeon_grid.csv `
  --db-sizes 1000,16000,36000,100000 `
  --cluster-grid 256,512,1024 `
  --batch-sizes 500,1000,2000,5000 `
  --max-measured-queries 1000 `
  --topk 1
```

Generate the six-panel experiment figure:

```powershell
python scripts\plot_primrose_grid.py `
  --input results\pigeon_grid.csv `
  --out-dir figures `
  --fixed-clusters 512 `
  --fixed-records 16000 `
  --fixed-batch 1000
```

## Tiptoe-Style Embeddings

To use the Tiptoe-style semantic embedding backend:

```powershell
python -m pip install -r requirements.txt

cmake -S . -B build-tiptoe `
  -DCMAKE_BUILD_TYPE=Release `
  -DPIGEON_USE_TIPTOE_EMBEDDING=ON `
  -DPIGEON_USE_VECTOR_BATCH_PIR=OFF

$env:PIGEON_TIPTOE_PCA_PATH = "$PWD\data\smoke_pca_192.txt"
$env:PIGEON_TIPTOE_EMBED_SCRIPT = "$PWD\scripts\tiptoe_embed.py"

cmake --build build-tiptoe --target Pigeon
.\build-tiptoe\Pigeon.exe --demo-only
```

For larger corpora, fit a PCA projection:

```powershell
python scripts\tiptoe_fit_pca.py `
  --input data\corpus.txt `
  --output data\tiptoe_pca_192.txt `
  --components 192
```

## Data and Results

This repository keeps small sample files and CSV result summaries. Large raw
corpora, generated embeddings, build outputs, and local model caches are
excluded through `.gitignore`.

See `data/README.md` and `results/README.md` for details.

## Citation Link in the Paper

After pushing this repository to GitHub, the paper can use wording such as:

```text
The source code, experimental scripts, configurations, and selected results are
available at: https://github.com/<username>/Pigeon
```

For a stable paper artifact, create a release or tag and cite that version.

## Third-Party Code

`third_party/vectorized_batchpir` is included with its original MIT license.
The license for the Pigeon prototype itself is intentionally conservative; see
`LICENSE`.
