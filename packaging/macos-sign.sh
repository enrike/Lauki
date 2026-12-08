#!/usr/bin/env bash
# Signs (and notarizes, given credentials) the Standalone, VST3, AU and LV2 on macOS.
# Usage: macos-sign.sh <artefacts folder>
# Variables (GitHub secrets; see docs/macos-signing.md):
#   MACOS_CERTIFICATE (base64 p12), MACOS_CERTIFICATE_PWD, MACOS_SIGN_IDENTITY
#   APPLE_ID, APPLE_TEAM_ID, APPLE_APP_PASSWORD  (for notarization)
# No certificate: ad-hoc signature (arm64 binaries need one to load).
set -euo pipefail
ART="$1"
APP="$ART/Standalone/Lauki.app"
VST3="$ART/VST3/Lauki.vst3"
LV2="$ART/LV2/Lauki.lv2"
AU="$ART/AU/Lauki.component"

lv2_binaries() { find "$LV2" -type f \( -name '*.so' -o -name '*.dylib' \); }

if [ -z "${MACOS_CERTIFICATE:-}" ]; then
  echo "No certificate: ad-hoc signature (not notarized)."
  codesign --force --deep --sign - "$APP" "$VST3" "$AU"
  lv2_binaries | while read -r f; do codesign --force --sign - "$f"; done
  exit 0
fi

# Temporary keychain with the Developer ID Application certificate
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
sign "$AU"
sign "$APP"
codesign --verify --strict --verbose=2 "$APP" "$VST3" "$AU"

if [ -n "${APPLE_ID:-}" ] && [ -n "${APPLE_TEAM_ID:-}" ] && [ -n "${APPLE_APP_PASSWORD:-}" ]; then
  echo "Notarizing…"
  STAGE="$RUNNER_TEMP/notarize/Lauki"
  mkdir -p "$STAGE"
  cp -R "$APP" "$VST3" "$AU" "$LV2" "$STAGE/"
  ditto -c -k --keepParent "$STAGE" "$RUNNER_TEMP/notarize.zip"
  xcrun notarytool submit "$RUNNER_TEMP/notarize.zip" --apple-id "$APPLE_ID" --team-id "$APPLE_TEAM_ID" \
    --password "$APPLE_APP_PASSWORD" --wait --timeout 30m
  # The ticket is stapled into the bundles (the LV2 folder cannot be stapled: Gatekeeper checks it online)
  xcrun stapler staple "$APP"
  xcrun stapler staple "$VST3"
  xcrun stapler staple "$AU"
  spctl --assess --type execute --verbose "$APP"
else
  echo "Signed but not notarized (APPLE_ID / APPLE_TEAM_ID / APPLE_APP_PASSWORD missing)."
fi
security delete-keychain "$KC"
