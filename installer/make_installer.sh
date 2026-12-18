#!/bin/bash
# Builds dist/Quell-<version>.pkg, which installs Quell.vst3 into /Library/Audio/Plug-Ins/VST3.
#
# Without any environment variables the package is unsigned (fine on the Mac that built it,
# but Gatekeeper will block it on another Mac once it has been downloaded or AirDropped).
#
# For a package that installs anywhere with no security warning, set all three:
#   DEV_ID_APP="Developer ID Application: Your Name (TEAMID)"
#   DEV_ID_INSTALLER="Developer ID Installer: Your Name (TEAMID)"
#   NOTARY_PROFILE="profile-name"    # created once with: xcrun notarytool store-credentials
set -euo pipefail

cd "$(dirname "$0")/.."
VERSION=$(sed -n 's/^project(Quell VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
PLUGIN="build/Quell_artefacts/Release/VST3/Quell.vst3"
IDENTIFIER="com.quellaudio.quell.vst3"
WORK="build/installer"
OUT="dist/Quell-${VERSION}.pkg"

[ -d "$PLUGIN" ] || { echo "Build the plugin first: cmake --build build"; exit 1; }

rm -rf "$WORK" && mkdir -p "$WORK/root/Library/Audio/Plug-Ins/VST3" dist
ditto --norsrc --noextattr --noqtn "$PLUGIN" "$WORK/root/Library/Audio/Plug-Ins/VST3/Quell.vst3"

# Always (re)sign the staged copy: an incremental build can leave the bundle's seal stale.
# "-" is an ad-hoc signature, which is all Apple Silicon needs to load the plug-in locally.
if [ -n "${DEV_ID_APP:-}" ]; then
    codesign --force --deep --options runtime --timestamp --sign "$DEV_ID_APP" "$WORK/root/Library/Audio/Plug-Ins/VST3/Quell.vst3"
else
    codesign --force --deep --sign - "$WORK/root/Library/Audio/Plug-Ins/VST3/Quell.vst3"
fi
codesign --verify --deep --strict "$WORK/root/Library/Audio/Plug-Ins/VST3/Quell.vst3"

# Never let Installer "relocate" the bundle to some other copy of Quell.vst3 it finds on disk.
pkgbuild --analyze --root "$WORK/root" "$WORK/component.plist" > /dev/null
plutil -replace 0.BundleIsRelocatable -bool false "$WORK/component.plist"

pkgbuild --root "$WORK/root" --component-plist "$WORK/component.plist" \
    --identifier "$IDENTIFIER" --version "$VERSION" --install-location / \
    "$WORK/raw.pkg" > /dev/null 2>&1

# pkgbuild stores extended attributes (macOS stamps com.apple.provenance on every file) as
# AppleDouble "._" entries inside the bundle, which would invalidate its code signature.
# Rebuild the payload and bill of materials without them, owned by root:wheel.
pkgutil --expand "$WORK/raw.pkg" "$WORK/expanded"
( cd "$WORK/root" && find . | LC_ALL=C sort | COPYFILE_DISABLE=1 cpio -o --format odc -R 0:0 2> /dev/null | gzip -c ) > "$WORK/expanded/Payload"
mkbom "$WORK/root" "$WORK/tmp.bom"
lsbom "$WORK/tmp.bom" | sed -E $'s/\t[0-9]+\\/[0-9]+/\t0\\/0/' > "$WORK/bom.txt"
mkbom -i "$WORK/bom.txt" "$WORK/expanded/Bom"
FILES=$(find "$WORK/root" | wc -l | tr -d ' ')
KBYTES=$(du -sk "$WORK/root" | cut -f1)
sed -i '' -E "s/numberOfFiles=\"[0-9]+\"/numberOfFiles=\"$FILES\"/; s/installKBytes=\"[0-9]+\"/installKBytes=\"$KBYTES\"/" "$WORK/expanded/PackageInfo"
pkgutil --flatten "$WORK/expanded" "$WORK/QuellVST3.pkg"

cat > "$WORK/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Quell ${VERSION}</title>
    <options customize="never" require-scripts="false" hostArchitectures="arm64"/>
    <domains enable_localSystem="true" enable_currentUserHome="false" enable_anywhere="false"/>
    <choices-outline><line choice="quell"/></choices-outline>
    <choice id="quell" title="Quell VST3 plug-in"><pkg-ref id="${IDENTIFIER}"/></choice>
    <pkg-ref id="${IDENTIFIER}" version="${VERSION}">QuellVST3.pkg</pkg-ref>
</installer-gui-script>
XML

SIGN=()
[ -n "${DEV_ID_INSTALLER:-}" ] && SIGN=(--sign "$DEV_ID_INSTALLER" --timestamp)

rm -f "$OUT"
productbuild --distribution "$WORK/distribution.xml" --package-path "$WORK" ${SIGN[@]+"${SIGN[@]}"} "$OUT" > /dev/null

if [ -n "${NOTARY_PROFILE:-}" ]; then
    xcrun notarytool submit "$OUT" --keychain-profile "$NOTARY_PROFILE" --wait
    xcrun stapler staple "$OUT"
fi

echo "Built $OUT"
