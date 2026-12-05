# Signing and notarizing Lauki on macOS

Without signing and notarization, macOS blocks the downloaded app and plugins ("cannot be opened"
or "is damaged"). Users can remove the quarantine by hand (`xattr -dr com.apple.quarantine …`, see
the README's *Install* section), but the normal route is to sign and notarize. The CI does it automatically as soon
as the secrets below exist; without them it uses an ad-hoc signature (enough for Apple Silicon to
load the binaries, but it does not remove the warning).

## What you need

1. **Apple Developer Program** membership (99 USD/year), personal or for ixi audio: https://developer.apple.com/programs/
   - A free Apple account is not enough: it cannot create *Developer ID* certificates.
2. A **"Developer ID Application" certificate** (signs apps and plugins distributed outside the App Store).
   - On a Mac: Xcode → Settings → Accounts → your team → *Manage Certificates* → `+` → *Developer ID Application*.
     (Or on developer.apple.com → Certificates, with a CSR made in *Keychain Access*.)
   - Export the certificate **with its private key** from *Keychain Access* as a `.p12` with a password.
   - A *Developer ID Installer* certificate is only needed for a `.pkg` installer.
3. Your **Team ID**: 10 characters, on developer.apple.com → Membership.
4. An **app-specific password** for notarization: https://account.apple.com → Sign-In and Security →
   *App-Specific Passwords*. `notarytool` uses it together with your Apple ID.

## GitHub secrets

Repository → Settings → Secrets and variables → Actions → *New repository secret*:

| Secret | Value |
|---|---|
| `MACOS_CERTIFICATE` | the `.p12` in base64: `base64 -i DeveloperID.p12 \| pbcopy` |
| `MACOS_CERTIFICATE_PWD` | the `.p12` password |
| `MACOS_SIGN_IDENTITY` | the exact name, e.g. `Developer ID Application: First Last (ABCDE12345)` (see `security find-identity -v -p codesigning`) |
| `APPLE_ID` | the email of your developer Apple ID |
| `APPLE_TEAM_ID` | the Team ID |
| `APPLE_APP_PASSWORD` | the app-specific password |

With the first three the CI signs. With all six it also notarizes. Secrets are not available to
pull requests from forks: those builds are signed ad hoc.

## What the CI does (`packaging/macos-sign.sh`)

1. Creates a temporary keychain and imports the certificate.
2. Signs with the hardened runtime and a timestamp (`codesign --options runtime --timestamp`):
   the LV2 binary, `Lauki.vst3` and `Lauki.app`.
3. Uploads all three to Apple with `xcrun notarytool submit --wait` (1 to 15 minutes).
4. Staples the ticket to `Lauki.app` and `Lauki.vst3` (`xcrun stapler staple`) so they work
   offline. The LV2 folder cannot be stapled: Gatekeeper checks its notarization online the first time.
5. Deletes the keychain.

Lauki uses neither the microphone nor the network, so it needs no entitlements.

## Checking on a Mac

```
codesign --verify --deep --strict --verbose=2 Lauki.app
spctl --assess --type execute --verbose Lauki.app      # expect: accepted, source=Notarized Developer ID
xcrun stapler validate Lauki.vst3
```

## Publishing a release

```
git tag v0.1.0
git push origin v0.1.0
```

The CI builds the three platforms and creates a GitHub *Release* with
`Lauki-Linux.tar.gz`, `Lauki-Windows.zip` and `Lauki-macOS.zip`.

## Windows

The Windows binaries are not signed: SmartScreen warns the first time ("More info" →
"Run anyway"). Removing that warning needs a paid code-signing certificate (e.g. Azure Trusted
Signing, or an OV/EV certificate); it is not essential for plugins.
