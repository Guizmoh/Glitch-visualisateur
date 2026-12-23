#!/usr/bin/env bash
# Construit courses/mes-courses.apk : la page web du dossier courses/, embarquée dans une
# petite appli Android. Il faut Java et le SDK Android (plateforme 34 + build-tools 35.0.0),
# avec ANDROID_HOME qui pointe dessus.
set -euo pipefail

ICI="$(cd "$(dirname "$0")" && pwd)"
SDK="${ANDROID_HOME:?Indique le dossier du SDK Android dans ANDROID_HOME}"
OUTILS="$SDK/build-tools/35.0.0"
PLATEFORME="$SDK/platforms/android-34/android.jar"
# Le numéro de version doit augmenter à chaque nouvelle APK pour qu'elle s'installe par-dessus
VERSION_CODE="${VERSION_CODE:-$(git -C "$ICI" rev-list --count HEAD)}"
VERSION_NOM="${VERSION_NOM:-1.$VERSION_CODE}"
TRAVAIL="$(mktemp -d)"
trap 'rm -rf "$TRAVAIL"' EXIT

# 1. La page web, rangée dans l'APK
mkdir -p "$TRAVAIL/assets/courses"
cp "$ICI/../index.html" "$ICI/../partage.html" "$ICI/../direct.js" "$ICI/../icone.svg" "$ICI/../manifest.webmanifest" "$TRAVAIL/assets/courses/"

# 2. Ressources (icônes, thème) et manifeste
"$OUTILS/aapt2" compile --dir "$ICI/res" -o "$TRAVAIL/res.zip"
"$OUTILS/aapt2" link -o "$TRAVAIL/base.apk" -I "$PLATEFORME" \
  --manifest "$ICI/AndroidManifest.xml" -A "$TRAVAIL/assets" \
  --min-sdk-version 24 --target-sdk-version 34 \
  --version-code "$VERSION_CODE" --version-name "$VERSION_NOM" \
  "$TRAVAIL/res.zip"

# 3. Code Java → classes.dex
mkdir -p "$TRAVAIL/classes"
javac -source 8 -target 8 -bootclasspath "$PLATEFORME" -classpath "$OUTILS/core-lambda-stubs.jar" -Xlint:-options -encoding UTF-8 \
  -d "$TRAVAIL/classes" $(find "$ICI/src" -name '*.java')
"$OUTILS/d8" --release --min-api 24 --lib "$PLATEFORME" --output "$TRAVAIL" \
  $(find "$TRAVAIL/classes" -name '*.class')
(cd "$TRAVAIL" && zip -q base.apk classes.dex)

# 4. Alignement et signature (toujours la même clé, sinon les mises à jour ne s'installent pas)
"$OUTILS/zipalign" -f -p 4 "$TRAVAIL/base.apk" "$TRAVAIL/aligne.apk"
"$OUTILS/apksigner" sign --ks "$ICI/mes-courses.keystore" --ks-pass pass:mescourses \
  --ks-key-alias mescourses --out "$ICI/../mes-courses.apk" "$TRAVAIL/aligne.apk"
"$OUTILS/apksigner" verify "$ICI/../mes-courses.apk"
rm -f "$ICI/../mes-courses.apk.idsig"
echo "APK prête : $(cd "$ICI/.." && pwd)/mes-courses.apk (version $VERSION_NOM)"
