#!/bin/bash
set -euo pipefail

PLUGIN_NAME="Balaustra"
VERSION="0.1.0"
BUNDLE_ID="com.Bucaaa.NoteSpectro"
OUT_DIR="build_uninstall_pkg"

rm -rf "$OUT_DIR"
mkdir -p "$OUT_DIR/scripts"

# 1. Script di rimozione eseguito con privilegi di amministratore
cat << 'EOF' > "$OUT_DIR/scripts/postinstall"
#!/bin/bash
PLUGIN_NAME="Balaustra"
BUNDLE_ID="com.Bucaaa.NoteSpectro"

# Rimuove AU e VST3 dalla cartella di sistema
rm -rf "/Library/Audio/Plug-Ins/Components/${PLUGIN_NAME}.component"
rm -rf "/Library/Audio/Plug-Ins/VST3/${PLUGIN_NAME}.vst3"

# Rimuove eventuali copie installate nella cartella utente
CONSOLE_USER=$(stat -f "%Su" /dev/console 2>/dev/null || true)
if [ -n "$CONSOLE_USER" ] && [ "$CONSOLE_USER" != "root" ] && [ -d "/Users/${CONSOLE_USER}" ]; then
    rm -rf "/Users/${CONSOLE_USER}/Library/Audio/Plug-Ins/Components/${PLUGIN_NAME}.component"
    rm -rf "/Users/${CONSOLE_USER}/Library/Audio/Plug-Ins/VST3/${PLUGIN_NAME}.vst3"
fi

# Cancella le ricevute dei pacchetti dal database di macOS
pkgutil --forget "${BUNDLE_ID}.au.pkg" 2>/dev/null || true
pkgutil --forget "${BUNDLE_ID}.vst3.pkg" 2>/dev/null || true

# Aggiorna la cache Audio Unit di macOS
killall -9 AudioComponentRegistrar 2>/dev/null || true

exit 0
EOF
chmod +x "$OUT_DIR/scripts/postinstall"

# 2. Pacchetto core senza file da copiare (--nopayload)
pkgbuild \
  --nopayload \
  --scripts "$OUT_DIR/scripts" \
  --identifier "${BUNDLE_ID}.uninstall.pkg" \
  --version "$VERSION" \
  "$OUT_DIR/Uninstall_${PLUGIN_NAME}_core.pkg"

# 3. File distribution.xml per titolo pulito e richiesta permessi root
cat << EOF > "$OUT_DIR/distribution.xml"
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Uninstall ${PLUGIN_NAME}</title>
    <options customize="never" require-scripts="false"/>
    <domains enable_localSystem="true"/>
    <choices-outline>
        <line choice="default"/>
    </choices-outline>
    <choice id="default" title="Uninstall ${PLUGIN_NAME}">
        <pkg-ref id="${BUNDLE_ID}.uninstall.pkg"/>
    </choice>
    <pkg-ref id="${BUNDLE_ID}.uninstall.pkg" version="${VERSION}" auth="root">Uninstall_${PLUGIN_NAME}_core.pkg</pkg-ref>
</installer-gui-script>
EOF

# 4. Genera il .pkg finale dell'uninstaller
productbuild \
  --distribution "$OUT_DIR/distribution.xml" \
  --package-path "$OUT_DIR" \
  "Uninstall-${PLUGIN_NAME}-${VERSION}-macOS.pkg"

echo "Uninstaller pronto: Uninstall-${PLUGIN_NAME}-${VERSION}-macOS.pkg"