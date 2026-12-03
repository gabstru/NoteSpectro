#!/bin/bash
set -euo pipefail

PLUGIN_NAME="Balaustra"
VERSION="0.1.0"
BUNDLE_ID="com.Bucaaa.NoteSpectro"
ARTIFACTS="cmake-build-release/NoteSpectro_artefacts/Release"
OUT_DIR="build_pkg"

rm -rf "$OUT_DIR"
mkdir -p "$OUT_DIR/root_au" "$OUT_DIR/root_vst3" "$OUT_DIR/scripts"

# 1. Copia AU e VST3 compilati in Release
cp -R "$ARTIFACTS/AU/${PLUGIN_NAME}.component" "$OUT_DIR/root_au/"
cp -R "$ARTIFACTS/VST3/${PLUGIN_NAME}.vst3" "$OUT_DIR/root_vst3/"

# 2. Firma ad-hoc (obbligatoria su Apple Silicon anche senza account Developer)
codesign --force --deep --sign - "$OUT_DIR/root_au/${PLUGIN_NAME}.component"
codesign --force --deep --sign - "$OUT_DIR/root_vst3/${PLUGIN_NAME}.vst3"

# 3. Script postinstall: rimuove la quarantena e aggiorna la cache AU di Logic/macOS
cat << EOF > "$OUT_DIR/scripts/postinstall"
#!/bin/bash
xattr -dr com.apple.quarantine "/Library/Audio/Plug-Ins/Components/${PLUGIN_NAME}.component" 2>/dev/null || true
xattr -dr com.apple.quarantine "/Library/Audio/Plug-Ins/VST3/${PLUGIN_NAME}.vst3" 2>/dev/null || true
killall -9 AudioComponentRegistrar 2>/dev/null || true
exit 0
EOF
chmod +x "$OUT_DIR/scripts/postinstall"

# 4. Evita che macOS "sposti" l'installazione su copie gia' presenti altrove
pkgbuild --analyze --root "$OUT_DIR/root_au" "$OUT_DIR/au.plist"
plutil -replace 0.BundleIsRelocatable -bool NO "$OUT_DIR/au.plist"

pkgbuild --analyze --root "$OUT_DIR/root_vst3" "$OUT_DIR/vst3.plist"
plutil -replace 0.BundleIsRelocatable -bool NO "$OUT_DIR/vst3.plist"

# 5. Crea i pacchetti AU e VST3
pkgbuild \
  --root "$OUT_DIR/root_au" \
  --component-plist "$OUT_DIR/au.plist" \
  --scripts "$OUT_DIR/scripts" \
  --identifier "${BUNDLE_ID}.au.pkg" \
  --version "$VERSION" \
  --install-location "/Library/Audio/Plug-Ins/Components" \
  "$OUT_DIR/${PLUGIN_NAME}_AU.pkg"

pkgbuild \
  --root "$OUT_DIR/root_vst3" \
  --component-plist "$OUT_DIR/vst3.plist" \
  --scripts "$OUT_DIR/scripts" \
  --identifier "${BUNDLE_ID}.vst3.pkg" \
  --version "$VERSION" \
  --install-location "/Library/Audio/Plug-Ins/VST3" \
  "$OUT_DIR/${PLUGIN_NAME}_VST3.pkg"

# 6. Unisce tutto in un unico installer .pkg
productbuild --synthesize \
  --package "$OUT_DIR/${PLUGIN_NAME}_AU.pkg" \
  --package "$OUT_DIR/${PLUGIN_NAME}_VST3.pkg" \
  "$OUT_DIR/distribution.xml"

productbuild \
  --distribution "$OUT_DIR/distribution.xml" \
  --package-path "$OUT_DIR" \
  "${PLUGIN_NAME}-${VERSION}-macOS.pkg"

echo "Installer pronto: ${PLUGIN_NAME}-${VERSION}-macOS.pkg"