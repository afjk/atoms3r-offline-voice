#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
root="$PWD"
cache="$root/.cache"
mkdir -p "$cache/chibi-weights" "$cache/dialogue" models
python_bin="${PYTHON:-python3}"
verify() {
  "$python_bin" - "$1" "$2" <<'PY'
import hashlib, pathlib, sys
path, expected = pathlib.Path(sys.argv[1]), sys.argv[2]
h = hashlib.sha256()
with path.open('rb') as f:
    for block in iter(lambda: f.read(1024 * 1024), b''):
        h.update(block)
if h.hexdigest() != expected:
    raise SystemExit(f'Unexpected SHA-256: {path}: {h.hexdigest()}')
print(f'SHA-256 verified: {path.name}')
PY
}
fetch() {
  local url="$1" dest="$2" sha="$3"
  if [ ! -f "$dest" ]; then
    curl --fail --location --retry 2 "$url" -o "$dest.tmp"
    mv "$dest.tmp" "$dest"
  fi
  verify "$dest" "$sha"
}
asrrev=bee9f64dd4298ae1edae0ddcab22ff058512387f
base="https://huggingface.co/simulacra-inc/chibi-asr/resolve/$asrrev"
fetch "$base/config.json" "$cache/chibi-weights/config.json" 59089c8bd5f4572d4d19e072e0b3024e8c32baa2e1a1b0fd35dac9c79ee4faff
fetch "$base/model.safetensors" "$cache/chibi-weights/model.safetensors" 6378aa24c831f9c434f64a1d6a0872f0bc737d952b0146788dac3ce676b6557e
"$python_bin" tools/convert_chibi_asr.py --weights "$cache/chibi-weights" --quant q4_row --out models/chibi6.bin
verify models/chibi6.bin ed87092c961208a2eaef6548c14c86899c148aea440377a4261cb7e1dc524e5c
if [ ! -f "$cache/dialogue/model.bin" ]; then
  curl --fail --location --retry 2 https://github.com/ochisamu/stackchan-offline-talk/releases/download/v0.8.1/stackchan-k151-offline-talk-v0.8.1.zip -o "$cache/dialogue/k151.zip"
  unzip -p "$cache/dialogue/k151.zip" model.bin > "$cache/dialogue/model.bin"
fi
verify "$cache/dialogue/model.bin" 65afe1b36f683bc6d105b2fe5f9e77ba409225ebe3c611a5c0e6dd804fbb1310
"$python_bin" tools/quantize_dialogue.py "$cache/dialogue/model.bin" models/model-mixed4.zlib --mixed4 --verify-header firmware/main/lm_model.h
verify models/model-mixed4.zlib 4ac96ca6c4d475cc2af4166f0f3f96f1678377c6ab305e2af2657c44982c0b1a
koyori_rev=ae6da0502c52b38479ec8a2324d95fcfffc4cb04
if [ ! -e firmware/Koyori ]; then
  mkdir -p "$cache/koyori"
  curl --fail --location --retry 2 "https://codeload.github.com/yossy79/Koyori-TTS-Nano/tar.gz/$koyori_rev" -o "$cache/koyori.tar.gz"
  tar -xzf "$cache/koyori.tar.gz" -C "$cache/koyori" --strip-components=1
  patch -d "$cache/koyori" -p1 < patches/koyori-esp-idf.patch
  printf '%s\n' "$koyori_rev" > "$cache/koyori/.atoms3r-prepared"
  mv "$cache/koyori" firmware/Koyori
fi
if [ ! -f firmware/Koyori/.atoms3r-prepared ] || [ "$(cat firmware/Koyori/.atoms3r-prepared)" != "$koyori_rev" ]; then
  echo 'Koyori directory already exists without the expected preparation marker. Preserve it separately before retrying.' >&2; exit 1
fi
echo 'Models and Koyori source prepared. Check licensing notices before any redistribution.'
