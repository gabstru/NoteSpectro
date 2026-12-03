#!/bin/bash
set -euo pipefail

PLUGIN_NAME="Balaustra"
VERSION="0.2.0"
BUNDLE_ID="com.Bucaaa.NoteSpectro"
ARTIFACTS="cmake-build-release/NoteSpectro_artefacts/Release"
OUT_DIR="build_pkg"

AU_SRC="${ARTIFACTS}/AU/${PLUGIN_NAME}.component"
VST3_SRC="${ARTIFACTS}/VST3/${PLUGIN_NAME}.vst3"

if [ ! -d "$AU_SRC" ] || [ ! -d "$VST3_SRC" ]; then
    echo "Errore: mancano i build Release di AU o VST3 in ${ARTIFACTS}"
    exit 1
fi

rm -rf "$OUT_DIR"
mkdir -p "$OUT_DIR/root_au" "$OUT_DIR/root_vst3" "$OUT_DIR/scripts"

# 1. Copia AU e VST3 compilati in Release
cp -R "$AU_SRC" "$OUT_DIR/root_au/"
cp -R "$VST3_SRC" "$OUT_DIR/root_vst3/"

# 2. Firma ad-hoc (necessaria su Apple Silicon)
codesign --force --deep --sign - "$OUT_DIR/root_au/${PLUGIN_NAME}.component"
codesign --force --deep --sign - "$OUT_DIR/root_vst3/${PLUGIN_NAME}.vst3"

# 3. Postinstall: toglie quarantena e aggiorna cache AU
cat << EOF > "$OUT_DIR/scripts/postinstall"
#!/bin/bash
xattr -dr com.apple.quarantine "/Library/Audio/Plug-Ins/Components/${PLUGIN_NAME}.component" 2>/dev/null || true
xattr -dr com.apple.quarantine "/Library/Audio/Plug-Ins/VST3/${PLUGIN_NAME}.vst3" 2>/dev/null || true
killall -9 AudioComponentRegistrar 2>/dev/null || true
exit 0
EOF
chmod +x "$OUT_DIR/scripts/postinstall"

# 4. Disattiva relocation dei bundle
pkgbuild --analyze --root "$OUT_DIR/root_au" "$OUT_DIR/au.plist"
plutil -replace 0.BundleIsRelocatable -bool NO "$OUT_DIR/au.plist"

pkgbuild --analyze --root "$OUT_DIR/root_vst3" "$OUT_DIR/vst3.plist"
plutil -replace 0.BundleIsRelocatable -bool NO "$OUT_DIR/vst3.plist"

# 5. Pacchetti componenti AU e VST3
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

# 6. Distribution XML con nomi puliti nella finestra installer
cat << EOF > "$OUT_DIR/distribution.xml"
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>${PLUGIN_NAME} ${VERSION}</title>
    <options customize="allow" require-scripts="false"/>
    <domains enable_localSystem="true"/>
    <choices-outline>
        <line choice="au"/>
        <line choice="vst3"/>
    </choices-outline>
    <choice id="au" title="${PLUGIN_NAME} Audio Unit (AU)" description="Install AU plugin (Logic Pro, Ableton Live, GarageBand)">
        <pkg-ref id="${BUNDLE_ID}.au.pkg"/>
    </choice>
    <choice id="vst3" title="${PLUGIN_NAME} VST3" description="Install VST3 plugin (Ableton Live, Cubase, Reaper, FL Studio)">
        <pkg-ref id="${BUNDLE_ID}.vst3.pkg"/>
    </choice>
    <pkg-ref id="${BUNDLE_ID}.au.pkg" version="${VERSION}" auth="root">${PLUGIN_NAME}_AU.pkg</pkg-ref>
    <pkg-ref id="${BUNDLE_ID}.vst3.pkg" version="${VERSION}" auth="root">${PLUGIN_NAME}_VST3.pkg</pkg-ref>
</installer-gui-script>
EOF

# 7. Genera il .pkg finale
productbuild \
  --distribution "$OUT_DIR/distribution.xml" \
  --package-path "$OUT_DIR" \
  "${PLUGIN_NAME}-${VERSION}-macOS.pkg"

echo "Installer pronto: ${PLUGIN_NAME}-${VERSION}-macOS.pkg"