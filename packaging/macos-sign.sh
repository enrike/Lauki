#!/usr/bin/env bash
# Firma (y notariza si hay credenciales) Standalone, VST3 y LV2 en macOS.
# Uso: macos-sign.sh <carpeta de artefactos>
# Variables (secrets de GitHub; ver docs/macos-firma.md):
#   MACOS_CERTIFICATE (p12 en base64), MACOS_CERTIFICATE_PWD, MACOS_SIGN_IDENTITY
#   APPLE_ID, APPLE_TEAM_ID, APPLE_APP_PASSWORD  (para notarizar)
# Sin certificado: firma ad hoc (los binarios arm64 la necesitan para cargarse).
set -euo pipefail
ART="$1"
APP="$ART/Standalone/Lauki.app"
VST3="$ART/VST3/Lauki.vst3"
LV2="$ART/LV2/Lauki.lv2"

lv2_binaries() { find "$LV2" -type f \( -name '*.so' -o -name '*.dylib' \); }

if [ -z "${MACOS_CERTIFICATE:-}" ]; then
  echo "Sin certificado: firma ad hoc (no notarizado)."
  codesign --force --deep --sign - "$APP" "$VST3"
  lv2_binaries | while read -r f; do codesign --force --sign - "$f"; done
  exit 0
fi

# Llavero temporal con el certificado Developer ID Application
KC="$RUNNER_TEMP/lauki.keychain-db"
KCPWD="$(openssl rand -hex 16)"
security create-keychain -p "$KCPWD" "$KC"
security set-keychain-settings -lut 3600 "$KC"
security unlock-keychain -p "$KCPWD" "$KC"
echo "$MACOS_CERTIFICATE" | base64 --decode > "$RUNNER_TEMP/cert.p12"
security import "$RUNNER_TEMP/cert.p12" -k "$KC" -P "$MACOS_CERTIFICATE_PWD" -T /usr/bin/codesign
rm -f "$RUNNER_TEMP/cert.p12"
security set-key-partition-list -S apple-tool:,apple:,codesign: -s -k "$KCPWD" "$KC" > /dev/null
security list-keychains -d user -s "$KC" $(security list-keychains -d user | tr -d '"')

sign() { codesign --force --timestamp --options runtime --keychain "$KC" --sign "$MACOS_SIGN_IDENTITY" "$@"; }
lv2_binaries | while read -r f; do sign "$f"; done
sign "$VST3"
sign "$APP"
codesign --verify --strict --verbose=2 "$APP" "$VST3"

if [ -n "${APPLE_ID:-}" ] && [ -n "${APPLE_TEAM_ID:-}" ] && [ -n "${APPLE_APP_PASSWORD:-}" ]; then
  echo "Notarizando…"
  STAGE="$RUNNER_TEMP/notarize/Lauki"
  mkdir -p "$STAGE"
  cp -R "$APP" "$VST3" "$LV2" "$STAGE/"
  ditto -c -k --keepParent "$STAGE" "$RUNNER_TEMP/notarize.zip"
  xcrun notarytool submit "$RUNNER_TEMP/notarize.zip" --apple-id "$APPLE_ID" --team-id "$APPLE_TEAM_ID" \
    --password "$APPLE_APP_PASSWORD" --wait --timeout 30m
  # El "ticket" se graba dentro de los bundles (la carpeta LV2 no admite grapa: Gatekeeper lo comprueba en línea)
  xcrun stapler staple "$APP"
  xcrun stapler staple "$VST3"
  spctl --assess --type execute --verbose "$APP"
else
  echo "Firmado pero sin notarizar (faltan APPLE_ID / APPLE_TEAM_ID / APPLE_APP_PASSWORD)."
fi
security delete-keychain "$KC"
