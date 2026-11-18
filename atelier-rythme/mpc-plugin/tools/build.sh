#!/usr/bin/env bash
# build.sh - compile l'Atelier Rythme pour MPC et prépare le dossier à copier sur la clé USB / carte SD.
#
#   tools/build.sh            -> dist/Atelier - VST - Atelier Rythme/  (+ dist/Atelier-Rythme-MPC.zip)
#
# Compilateur : zig (https://ziglang.org), qui sait viser les MPC (ARM 32 et 64 bits, glibc 2.31) depuis n'importe quel PC.
#   pip install ziglang     puis lancer ce script (ou ZIG="zig" si zig est déjà installé).
# Tests : un hôte « MPC simulé » (test/host_sim.cpp) et un test fonctionnel (test/plugin_test.cpp) tournent sur le PC.
set -euo pipefail
cd "$(dirname "$0")/.."

ZIG="${ZIG:-python3 -m ziglang}"
NAME="Atelier Rythme"; VENDOR="Atelier"; SLUG="atelier-rythme"; VERSION="1.0.0"
OUT="dist/${VENDOR} - VST - ${NAME}"
SRC="src/AtelierRythme.cpp"
COMMON=(-std=c++17 -O2 -fPIC -shared -fvisibility=hidden -fvisibility-inlines-hidden -ffunction-sections -fdata-sections
        -Wall -Wextra -Iframework -Isrc -Wl,--gc-sections -Wl,-s -Wl,--version-script=tools/exports.map)

rm -rf "$OUT" && mkdir -p "$OUT/VST" build/native

echo "== PC (tests)"
$ZIG c++ -std=c++17 -O2 -fPIC -shared -Wall -Wextra -Iframework -Isrc -o build/native/$SLUG.so "$SRC"
c++ -std=c++17 -O2 -Iframework -o build/host_sim test/host_sim.cpp -ldl -lpthread
$ZIG c++ -std=c++17 -O2 -Iframework -Isrc -o build/plugin_test test/plugin_test.cpp
./build/host_sim build/native/$SLUG.so test --seconds 4 --playing --notes 36,38,42,44 | tail -n 1
./build/host_sim build/native/$SLUG.so test --seconds 2 | tail -n 1
./build/plugin_test | tail -n 1
./build/host_sim build/native/$SLUG.so dump > build/params.json

echo "== MPC 32 bits (MPC Live / Live II / One / One+ / X / Key 61 / Key 37 / Force)"
$ZIG c++ -target arm-linux-gnueabihf.2.31 -mcpu=cortex_a17 "${COMMON[@]}" -o "$OUT/VST/$SLUG-arm32.so" "$SRC"
echo "== MPC 64 bits (MPC Live III / XL / One G2 / Key 37 G2 et autres « Gen 2 »)"
$ZIG c++ -target aarch64-linux-gnu.2.31 -mcpu=cortex_a55 "${COMMON[@]}" -o "$OUT/VST/$SLUG-arm64.so" "$SRC"

echo "== écran tactile"
python3 tools/make_skin.py --params build/params.json --out "$OUT/Plugin Skins" --preview build/preview.html

cat > "$OUT/plugin.json" <<EOF
{
  "name": "$NAME",
  "manufacturer": "$VENDOR",
  "version": "$VERSION",
  "format": "vst2",
  "kind": "instrument",
  "uid": "AtRy",
  "category": "Drums",
  "numInputs": 0,
  "numOutputs": 2,
  "file32": "VST/$SLUG-arm32.so",
  "file64": "VST/$SLUG-arm64.so",
  "description": "Generateur de rythmes de batterie originaux mais coherents (17 styles, 5 mesures), avec ses propres sons, cale sur le tempo de la MPC. Export MIDI.",
  "license": "MIT"
}
EOF
cat > "$OUT/version.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<plugincontent version="1.0">
    <version>${VERSION}.0</version>
    <uiversion>0.1.0.0</uiversion>
</plugincontent>
EOF
cp INSTALLER.txt "$OUT/LISEZ-MOI.txt"
cp framework/LICENSE-MPC-SDK.txt "$OUT/LICENSE-MPC-SDK.txt"

echo "== vérifications des binaires MPC"
python3 tools/check_elf.py "$OUT/VST/$SLUG-arm32.so" "$OUT/VST/$SLUG-arm64.so"

(cd dist && rm -f Atelier-Rythme-MPC.zip && python3 -c "
import os, zipfile, sys
root = sys.argv[1]
with zipfile.ZipFile('Atelier-Rythme-MPC.zip', 'w', zipfile.ZIP_DEFLATED) as z:
    for d, _, fs in os.walk(root):
        for f in sorted(fs): z.write(os.path.join(d, f))
" "${VENDOR} - VST - ${NAME}")
echo "== prêt : $OUT  et  dist/Atelier-Rythme-MPC.zip"
