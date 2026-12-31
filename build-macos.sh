#!/usr/bin/env bash
set -e

# OpenWav CMake & Kit Build Script for macOS (with Code Signing & Notarization)
# Usage:
#   ./build-macos.sh                                       # Builds for macOS Monterey Intel x86_64
#   ./build-macos.sh --universal                           # Builds Universal (arm64 + x86_64)
#   ./build-macos.sh --sign "Developer ID Application: .." # Builds and signs binaries
#   ./build-macos.sh --sign "..." --notarize               # Builds, signs, and notarizes with Apple

TARGET_TYPE="universal"
SIGN_IDENTITY="${CODESIGN_IDENTITY:-}"
DO_NOTARIZE=false
APPLE_ID="${APPLE_ID:-}"
APPLE_APP_SPECIFIC_PASSWORD="${APPLE_APP_SPECIFIC_PASSWORD:-}"
APPLE_TEAM_ID="${APPLE_TEAM_ID:-}"

while [[ $# -gt 0 ]]; do
    case "$1" in
        --universal)
            TARGET_TYPE="universal"
            shift
            ;;
        --native)
            TARGET_TYPE="native"
            shift
            ;;
        --sign)
            SIGN_IDENTITY="$2"
            shift 2
            ;;
        --notarize)
            DO_NOTARIZE=true
            shift
            ;;
        --apple-id)
            APPLE_ID="$2"
            shift 2
            ;;
        --password)
            APPLE_APP_SPECIFIC_PASSWORD="$2"
            shift 2
            ;;
        --team-id)
            APPLE_TEAM_ID="$2"
            shift 2
            ;;
        *)
            echo "Unknown option: $1"
            echo "Usage: ./build-macos.sh [--universal|--native] [--sign <identity>] [--notarize] [--apple-id <email>] [--password <app-pwd>] [--team-id <team-id>]"
            exit 1
            ;;
    esac
done

echo "==> Building OpenWav for target: $TARGET_TYPE"

BUILD_DIR="build"
CMAKE_EXTRA_FLAGS=()
DIST_NAME=""

if [ "$TARGET_TYPE" = "universal" ]; then
    DIST_NAME="OWMB-macOS-Universal"
    CMAKE_EXTRA_FLAGS+=(
        "-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64"
        "-DCMAKE_OSX_DEPLOYMENT_TARGET=10.15"
    )
else
    DIST_NAME="OWMB-macOS-Native"
fi

# 0. Convert icons in Mac/ to Apple ICNS format
echo "==> Converting icons in Mac/ to high-resolution Apple ICNS format..."
mkdir -p "$BUILD_DIR/OWMB.iconset"
cp Mac/icon_*.png "$BUILD_DIR/OWMB.iconset/"
iconutil -c icns "$BUILD_DIR/OWMB.iconset" -o "Mac/OWMB.icns"
cp -f "Mac/OWMB.icns" "Mac/icon.icns" 2>/dev/null || true
cp -f "Mac/OWMB.icns" "Mac/Icon.icns" 2>/dev/null || true
rm -rf "$BUILD_DIR/OWMB.iconset"

# 1. Configure CMake
echo "==> Configuring CMake..."
cmake -B "$BUILD_DIR" -S . -DCMAKE_BUILD_TYPE=Release "${CMAKE_EXTRA_FLAGS[@]}"

# 2. Build
echo "==> Compiling OpenWav (VST3, AU, Standalone)..."
cmake --build "$BUILD_DIR" --config Release --parallel $(sysctl -n hw.ncpu 2>/dev/null || echo 4)

# 2b. Embed full Apple ICNS into all built bundles
echo "==> Embedding full Apple ICNS into build bundles..."
for bundle in \
    "$BUILD_DIR/OpenWav_artefacts/Release/Standalone/OWMB.app" \
    "$BUILD_DIR/OpenWav_artefacts/Release/VST3/OWMB.vst3" \
    "$BUILD_DIR/OpenWav_artefacts/Release/AU/OWMB.component" \
    "$BUILD_DIR/OpenWav_artefacts/Standalone/OWMB.app" \
    "$BUILD_DIR/OpenWav_artefacts/VST3/OWMB.vst3" \
    "$BUILD_DIR/OpenWav_artefacts/AU/OWMB.component"; do
    if [ -d "$bundle" ]; then
        mkdir -p "$bundle/Contents/Resources"
        cp -f "Mac/OWMB.icns" "$bundle/Contents/Resources/Icon.icns"
        cp -f "Mac/OWMB.icns" "$bundle/Contents/Resources/OWMB.icns"
        cp -f "Mac/OWMB.icns" "$bundle/Contents/Resources/icon.icns"
        if [ -f "$bundle/Contents/Info.plist" ]; then
            plutil -replace NSDesktopFolderUsageDescription -string "OWMB requires access to your Desktop to scan and load audio samples." "$bundle/Contents/Info.plist" 2>/dev/null || true
            plutil -replace NSDocumentsFolderUsageDescription -string "OWMB requires access to your Documents folder to scan and load audio samples." "$bundle/Contents/Info.plist" 2>/dev/null || true
            plutil -replace NSDownloadsFolderUsageDescription -string "OWMB requires access to your Downloads folder to scan and load audio samples." "$bundle/Contents/Info.plist" 2>/dev/null || true
            plutil -replace NSRemovableVolumesUsageDescription -string "OWMB requires access to external drives and removable volumes to scan and load audio sample libraries." "$bundle/Contents/Info.plist" 2>/dev/null || true
            plutil -replace NSNetworkVolumesUsageDescription -string "OWMB requires access to network volumes to scan and load audio sample libraries." "$bundle/Contents/Info.plist" 2>/dev/null || true
            plutil -replace NSMicrophoneUsageDescription -string "OWMB requires microphone access for audio sample recording." "$bundle/Contents/Info.plist" 2>/dev/null || true
        fi
        xattr -cr "$bundle" 2>/dev/null || true
        touch "$bundle"
    fi
done

# 3. Code Signing (if identity provided or found in Keychain)
ENTITLEMENTS_FILE="entitlements.plist"

if [ -z "$SIGN_IDENTITY" ]; then
    # Try to auto-detect a Developer ID Application certificate
    DETECTED_ID=$(security find-identity -v -p codesigning 2>/dev/null | grep "Developer ID Application:" | head -n 1 | sed -E 's/.*"([^"]+)".*/\1/' || true)
    if [ -n "$DETECTED_ID" ]; then
        echo "==> Auto-detected Developer ID signing certificate: $DETECTED_ID"
        SIGN_IDENTITY="$DETECTED_ID"
    fi
fi

if [ -n "$SIGN_IDENTITY" ]; then
    echo "==> Signing binaries with identity: $SIGN_IDENTITY"
    if [ ! -f "$ENTITLEMENTS_FILE" ]; then
        echo "Warning: $ENTITLEMENTS_FILE not found. Signing without explicit entitlements."
        ENTITLEMENTS_ARG=""
    else
        ENTITLEMENTS_ARG="--entitlements $ENTITLEMENTS_FILE"
    fi

    # Find and sign active Release VST3, AU, and Standalone App bundles
    TARGET_BUNDLES=(
        "$BUILD_DIR/OpenWav_artefacts/Release/VST3/OWMB.vst3"
        "$BUILD_DIR/OpenWav_artefacts/Release/AU/OWMB.component"
        "$BUILD_DIR/OpenWav_artefacts/Release/Standalone/OWMB.app"
    )

    sign_bundle_with_retry() {
        local target="$1"
        local max_tries=5
        for ((k=1; k<=max_tries; k++)); do
            echo "    -> Signing bundle: $target (attempt $k/$max_tries)"
            xattr -cr "$target" 2>/dev/null || true
            if codesign --force --deep --options runtime --timestamp \
                $ENTITLEMENTS_ARG \
                --sign "$SIGN_IDENTITY" "$target"; then
                codesign --verify --deep --strict --verbose=2 "$target"
                return 0
            fi
            echo "Warning: codesign failed on $target (attempt $k). Retrying in 2s..."
            sleep 2
        done
        echo "ERROR: Failed to sign $target after $max_tries attempts."
        return 1
    }

    for bundle in "${TARGET_BUNDLES[@]}"; do
        if [ -d "$bundle" ]; then
            sign_bundle_with_retry "$bundle"
        fi
    done
    echo "==> Code signing complete!"
else
    echo "==> Note: No codesigning identity provided. Binaries built unsigned (adhoc)."
fi

# 4. Packaging
echo "==> Packaging release into dist/$DIST_NAME..."
rm -rf "dist/$DIST_NAME" "$DIST_NAME.zip" "$DIST_NAME.dmg" "$DIST_NAME-Installer.dmg" "$DIST_NAME-Installer.pkg"
mkdir -p "dist/$DIST_NAME"

# Copy bundles from build artifacts (support both multi-config Release/ and single-config layouts)
copy_bundle_if_exists() {
    local rel_subpath="$1"
    local name="$2"
    if [ -d "$BUILD_DIR/OpenWav_artefacts/Release/$rel_subpath/$name" ]; then
        cp -R "$BUILD_DIR/OpenWav_artefacts/Release/$rel_subpath/$name" "dist/$DIST_NAME/"
    elif [ -d "$BUILD_DIR/OpenWav_artefacts/$rel_subpath/$name" ]; then
        cp -R "$BUILD_DIR/OpenWav_artefacts/$rel_subpath/$name" "dist/$DIST_NAME/"
    fi
}

copy_bundle_if_exists "VST3" "OWMB.vst3"
copy_bundle_if_exists "AU" "OWMB.component"
copy_bundle_if_exists "Standalone" "OWMB.app"

# 4a. Create Native macOS PKG Product Installer
echo "==> Creating Native macOS PKG Installer: $DIST_NAME-Installer.pkg..."
PKG_STAGING="build/pkg_root_$DIST_NAME"
PKG_SCRIPTS="build/pkg_scripts_$DIST_NAME"
PKG_COMPONENTS="build/pkg_build_$DIST_NAME"
PKG_RESOURCES="build/pkg_resources_$DIST_NAME"
rm -rf "$PKG_STAGING" "$PKG_SCRIPTS" "$PKG_COMPONENTS" "$PKG_RESOURCES"
mkdir -p "$PKG_STAGING/Applications" \
         "$PKG_STAGING/Library/Audio/Plug-Ins/VST3" \
         "$PKG_STAGING/Library/Audio/Plug-Ins/Components" \
         "$PKG_SCRIPTS" \
         "$PKG_COMPONENTS" \
         "$PKG_RESOURCES"

if [ -f "Mac/pkg_background.jpg" ]; then
    cp -f "Mac/pkg_background.jpg" "$PKG_RESOURCES/background.jpg"
elif [ -f "rack_heavy_wear.jpg" ]; then
    cp -f "rack_heavy_wear.jpg" "$PKG_RESOURCES/background.jpg"
fi

[ -d "dist/$DIST_NAME/OWMB.app" ] && cp -R "dist/$DIST_NAME/OWMB.app" "$PKG_STAGING/Applications/"
[ -d "dist/$DIST_NAME/OWMB.vst3" ] && cp -R "dist/$DIST_NAME/OWMB.vst3" "$PKG_STAGING/Library/Audio/Plug-Ins/VST3/"
[ -d "dist/$DIST_NAME/OWMB.component" ] && cp -R "dist/$DIST_NAME/OWMB.component" "$PKG_STAGING/Library/Audio/Plug-Ins/Components/"

# Postinstall script to clear quarantine attributes and ensure proper system permissions
cat << 'EOF' > "$PKG_SCRIPTS/postinstall"
#!/bin/bash
# Remove Gatekeeper quarantine attributes from installed app and plugins
xattr -r -d com.apple.quarantine "/Applications/OWMB.app" 2>/dev/null || true
xattr -r -d com.apple.quarantine "/Library/Audio/Plug-Ins/VST3/OWMB.vst3" 2>/dev/null || true
xattr -r -d com.apple.quarantine "/Library/Audio/Plug-Ins/Components/OWMB.component" 2>/dev/null || true

# Ensure correct file permissions for audio hosts & system
chmod -R 755 "/Applications/OWMB.app" 2>/dev/null || true
chmod -R 755 "/Library/Audio/Plug-Ins/VST3/OWMB.vst3" 2>/dev/null || true
chmod -R 755 "/Library/Audio/Plug-Ins/Components/OWMB.component" 2>/dev/null || true
exit 0
EOF
chmod +x "$PKG_SCRIPTS/postinstall"

rm -f "$DIST_NAME-Installer.pkg" "$PKG_COMPONENTS/OWMB-Component.pkg"

# Build component package with recommended root:wheel ownership and postinstall script
pkgbuild --root "$PKG_STAGING" \
    --scripts "$PKG_SCRIPTS" \
    --ownership recommended \
    --identifier "com.samplaman.owmb.pkg" \
    --version "1.0.0" \
    --install-location "/" \
    "$PKG_COMPONENTS/OWMB-Component.pkg"

# Create distribution file for product archive specifying LocalSystem domain
cat << EOF > "$PKG_COMPONENTS/Distribution.xml"
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>OWMB</title>
    <background file="background.jpg" alignment="center" scaling="proportional"/>
    <background-darkAqua file="background.jpg" alignment="center" scaling="proportional"/>
    <options customize="never" require-scripts="false" hostArchitectures="x86_64,arm64"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <choices-outline>
        <line choice="default">
            <line choice="com.samplaman.owmb.pkg"/>
        </line>
    </choices-outline>
    <choice id="default"/>
    <choice id="com.samplaman.owmb.pkg" visible="false">
        <pkg-ref id="com.samplaman.owmb.pkg"/>
    </choice>
    <pkg-ref id="com.samplaman.owmb.pkg" version="1.0.0" onConclusion="none">OWMB-Component.pkg</pkg-ref>
</installer-gui-script>
EOF

INSTALLER_SIGN_ID=$(security find-identity -v 2>/dev/null | grep "Developer ID Installer:" | head -n 1 | sed -E 's/.*"([^"]+)".*/\1/' || true)
if [ -n "$INSTALLER_SIGN_ID" ]; then
    echo "==> Auto-detected Developer ID Installer certificate: $INSTALLER_SIGN_ID"
    productbuild --distribution "$PKG_COMPONENTS/Distribution.xml" \
        --package-path "$PKG_COMPONENTS" \
        --resources "$PKG_RESOURCES" \
        --sign "$INSTALLER_SIGN_ID" \
        "$DIST_NAME-Installer.pkg"
else
    echo "==> Building PKG Product Archive (unsigned)..."
    productbuild --distribution "$PKG_COMPONENTS/Distribution.xml" \
        --package-path "$PKG_COMPONENTS" \
        --resources "$PKG_RESOURCES" \
        "$DIST_NAME-Installer.pkg"
fi


# 4b. Create DMG Disk Image Installer with shortcuts and Volume Icon
detach_existing_volumes() {
    local name="$1"
    hdiutil info 2>/dev/null | grep -E "/Volumes/${name}|/Volumes/OWMB" | awk '{print $1}' | while read -r dev; do
        if [ -n "$dev" ]; then
            echo "==> Detaching busy disk image device: $dev"
            hdiutil detach "$dev" -force 2>/dev/null || true
        fi
    done
    if [ -d "/Volumes/$name" ]; then
        echo "==> Detaching mountpoint: /Volumes/$name"
        hdiutil detach "/Volumes/$name" -force 2>/dev/null || true
    fi
}

create_dmg_with_retry() {
    local volname="$1"
    local src="$2"
    local out="$3"
    local temp_rw="build/${out%.dmg}-rw.dmg"

    detach_existing_volumes "$volname"
    rm -f "$out" "$temp_rw"
    sync

    local max_attempts=4
    for ((try_idx=1; try_idx<=max_attempts; try_idx++)); do
        echo "==> Creating DMG Disk Image ($out, attempt $try_idx/$max_attempts)..."
        if hdiutil create -volname "$volname" -srcfolder "$src" -fs HFS+ -ov -format UDRW "$temp_rw"; then
            local mount_dir=""
            mount_dir=$(hdiutil attach -readwrite -noverify -noautoopen "$temp_rw" | awk '/\/Volumes\// {sub(/^.*\t/, ""); print}' | head -n 1 | sed 's/[[:space:]]*$//' || true)
            if [ -n "$mount_dir" ] && [ -f "$mount_dir/.background/background.jpg" ]; then
                echo "==> Applying DMG background image at $mount_dir..."
                local bg_posix="$mount_dir/.background/background.jpg"
                local vol_disk_name
                vol_disk_name=$(basename "$mount_dir")
                chmod 644 "$bg_posix" 2>/dev/null || true
                osascript << APPLESCRIPT || echo "Warning: Finder layout step failed (headless or permission denied)."
tell application "Finder"
    tell disk "$vol_disk_name"
        open
        set current view of container window to icon view
        set toolbar visible of container window to false
        set statusbar visible of container window to false
        set the bounds of container window to {200, 140, 960, 568}
        set viewOptions to the icon view options of container window
        set arrangement of viewOptions to not arranged
        set icon size of viewOptions to 96
        set text size of viewOptions to 12
        set background picture of viewOptions to (POSIX file "$bg_posix" as alias)
        try
            set position of item "OWMB.app" of container window to {160, 112}
        end try
        try
            set position of item "Applications (Shortcut)" of container window to {160, 308}
        end try
        try
            set position of item "OWMB.vst3" of container window to {380, 112}
        end try
        try
            set position of item "VST3 Plugins (Shortcut)" of container window to {380, 308}
        end try
        try
            set position of item "OWMB.component" of container window to {600, 112}
        end try
        try
            set position of item "AU Plugins (Shortcut)" of container window to {600, 308}
        end try
        close
        open
        update without registering applications
        delay 2
    end tell
end tell
APPLESCRIPT
                sync
                sleep 1
                hdiutil detach "$mount_dir" -quiet 2>/dev/null || hdiutil detach "$mount_dir" -force 2>/dev/null || true
            fi

            if hdiutil convert "$temp_rw" -format UDZO -imagekey zlib-level=9 -ov -o "$out"; then
                rm -f "$temp_rw"
                echo "==> DMG successfully created: $out"
                return 0
            fi
            rm -f "$temp_rw"
        fi
        echo "Warning: hdiutil create failed (attempt $try_idx/$max_attempts). Detaching lingering mounts, waiting, and retrying..."
        detach_existing_volumes "$volname"
        sleep 2
        sync
    done

    echo "ERROR: Failed to create DMG $out after $max_attempts attempts."
    return 1
}

echo "==> Setting up DMG shortcuts, background & Volume Icon..."
ln -sfn /Applications "dist/$DIST_NAME/Applications (Shortcut)"
ln -sfn "/Library/Audio/Plug-Ins/VST3" "dist/$DIST_NAME/VST3 Plugins (Shortcut)"
ln -sfn "/Library/Audio/Plug-Ins/Components" "dist/$DIST_NAME/AU Plugins (Shortcut)"

if [ -f "Mac/dmg_background.jpg" ]; then
    mkdir -p "dist/$DIST_NAME/.background"
    cp -f "Mac/dmg_background.jpg" "dist/$DIST_NAME/.background/background.jpg"
elif [ -f "rack_heavy_wear.jpg" ]; then
    mkdir -p "dist/$DIST_NAME/.background"
    cp -f "rack_heavy_wear.jpg" "dist/$DIST_NAME/.background/background.jpg"
fi

# Set DMG custom volume icon and folder icons
cp -f "Mac/OWMB.icns" "dist/$DIST_NAME/.VolumeIcon.icns"
SetFile -c icnC "dist/$DIST_NAME/.VolumeIcon.icns" 2>/dev/null || true
SetFile -a C "dist/$DIST_NAME" 2>/dev/null || true

echo "==> Creating DMG Disk Image Installer: $DIST_NAME-Installer.dmg..."
create_dmg_with_retry "OWMB Installer" "dist/$DIST_NAME" "$DIST_NAME-Installer.dmg"
cp -f "$DIST_NAME-Installer.dmg" "$DIST_NAME.dmg" 2>/dev/null || true

if [ -n "$SIGN_IDENTITY" ]; then
    echo "==> Signing DMG Installer: $DIST_NAME-Installer.dmg"
    codesign --force --sign "$SIGN_IDENTITY" --timestamp "$DIST_NAME-Installer.dmg"
    codesign --verify --verbose=2 "$DIST_NAME-Installer.dmg"
    codesign --force --sign "$SIGN_IDENTITY" --timestamp "$DIST_NAME.dmg" 2>/dev/null || true
fi

# 5. Notarization & Stapling (if enabled)
if [ "$DO_NOTARIZE" = true ]; then
    if [ -z "$APPLE_ID" ] || [ -z "$APPLE_APP_SPECIFIC_PASSWORD" ] || [ -z "$APPLE_TEAM_ID" ]; then
        echo "ERROR: Notarization requires --apple-id, --password (app-specific), and --team-id"
        exit 1
    fi

    staple_with_retry() {
        local target="$1"
        local max_attempts=8
        local delay=15
        echo "==> Stapling notarization ticket to $target..."
        for ((i=1; i<=max_attempts; i++)); do
            if xcrun stapler staple "$target"; then
                echo "==> Successfully stapled ticket to $target on attempt $i"
                return 0
            fi
            echo "Stapler attempt $i/$max_attempts failed (ticket still propagating in Apple CloudKit). Waiting ${delay}s before retry..."
            sleep $delay
        done
        echo "Warning: Could not staple ticket to $target after $max_attempts attempts."
        return 0
    }

    echo "==> Submitting $DIST_NAME-Installer.dmg to Apple Notary Service..."
    xcrun notarytool submit "$DIST_NAME-Installer.dmg" \
        --apple-id "$APPLE_ID" \
        --password "$APPLE_APP_SPECIFIC_PASSWORD" \
        --team-id "$APPLE_TEAM_ID" \
        --wait

    echo "Waiting 10s for Apple CloudKit ticket replication..."
    sleep 10

    echo "==> Stapling notarization ticket to DMG Installer..."
    staple_with_retry "$DIST_NAME-Installer.dmg"

    if [ -n "$INSTALLER_SIGN_ID" ]; then
        echo "==> Submitting $DIST_NAME-Installer.pkg to Apple Notary Service..."
        xcrun notarytool submit "$DIST_NAME-Installer.pkg" \
            --apple-id "$APPLE_ID" \
            --password "$APPLE_APP_SPECIFIC_PASSWORD" \
            --team-id "$APPLE_TEAM_ID" \
            --wait
        echo "==> Stapling notarization ticket to PKG Installer..."
        staple_with_retry "$DIST_NAME-Installer.pkg"
    fi

    echo "==> Notarization & Stapling Complete!"
fi

echo "==> Build and Packaging Complete!"
echo "    PKG Installer: $DIST_NAME-Installer.pkg"
echo "    DMG Installer: $DIST_NAME-Installer.dmg"
echo "    Contents in:   dist/$DIST_NAME"

