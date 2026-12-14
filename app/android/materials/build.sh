#!/usr/bin/env bash
# Compiles the app's materials (materials/*.mat) into app/src/main/assets/materials/*.filamat with
# Filament's material compiler, matc, of the same version as the Filament the app links
# (app/build.gradle.kts). The compiled files are committed, so building the app needs no matc.
#
#   MATC=/path/to/matc materials/build.sh
#
# On Windows' WSL a Windows matc.exe works: the script hands it Windows paths.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
out="$here/../app/src/main/assets/materials"
matc="${MATC:-matc}"
mkdir -p "$out"
work="$(mktemp -d "${MATC_TMP:-${TMPDIR:-/tmp}}/th-mat.XXXXXX")"
trap 'rm -rf "$work"' EXIT
path() { if [[ "$matc" == *.exe ]]; then wslpath -w "$1"; else printf '%s' "$1"; fi; }
for mat in "$here"/*.mat; do
  name="$(basename "$mat" .mat)"
  # "//#include sky.glsl" becomes that file: the sky's colour is one function, shared.
  python3 - "$mat" "$here" "$work/$name.mat" <<'PY'
import re, sys
src, here, out = sys.argv[1:]
text = open(src, encoding="utf-8").read()
text = re.sub(r"^//#include (\S+)$", lambda m: open(f"{here}/{m.group(1)}", encoding="utf-8").read(), text, flags=re.M)
open(out, "w", encoding="utf-8", newline="\n").write(text)
PY
  "$matc" --platform mobile --api opengl --optimize-size -o "$(path "$work/$name.filamat")" "$(path "$work/$name.mat")"
  cp "$work/$name.filamat" "$out/$name.filamat"
  echo "$name.filamat $(wc -c < "$out/$name.filamat") bytes"
done
