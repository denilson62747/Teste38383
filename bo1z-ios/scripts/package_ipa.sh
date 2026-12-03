#!/bin/bash
set -euo pipefail

echo "================================================================="
echo "  BO1 ZOMBIES iOS: Build Release ARM64 (.app + .ipa) iPhoneOS"
echo "================================================================="

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(dirname "$SCRIPT_DIR")"
cd "$PROJECT_ROOT"

if [ ! -f "$PROJECT_ROOT/BO1ZombiesiOS.xcodeproj/project.pbxproj" ] || [ ! -f "$PROJECT_ROOT/ios_app/Info.plist" ]; then
    echo "[ERRO] BO1ZombiesiOS.xcodeproj ou ios_app/Info.plist ausente."
    exit 1
fi

if ! command -v xcodebuild >/dev/null 2>&1; then
    echo "[ERRO] xcodebuild nao disponivel neste host ($(uname -s)/$(uname -m))."
    echo "A compilacao de BO1ZombiesiOS.app e geracao do IPA exigem o runner mac_mini_m2 do Codemagic (AppleClang + iPhoneOS SDK)."
    exit 1
fi

CONFIG="${CONFIGURATION:-Release}"
BUNDLE_ID="${BUNDLE_ID:-org.bo1port.zombies.ios}"
EXPORT_METHOD="${EXPORT_METHOD:-development}"
APPLE_TEAM_ID="${CM_APPLE_TEAM_ID:-${APPLE_TEAM_ID:-}}"
ALLOW_UNSIGNED_FALLBACK="${ALLOW_UNSIGNED_FALLBACK:-1}"
FORCE_UNSIGNED_IPA="${FORCE_UNSIGNED_IPA:-0}"

OUT_DIR="$PROJECT_ROOT/build-ipa"
ARCHIVE_PATH="$OUT_DIR/BO1ZombiesiOS.xcarchive"
EXPORT_DIR="$OUT_DIR/export"
EXPORT_PLIST="$OUT_DIR/ExportOptions.plist"
DECODED_PROFILE="$OUT_DIR/decoded_profile.plist"
PAYLOAD_DIR="$OUT_DIR/Payload"
BUILD_LOG="$OUT_DIR/xcodebuild_release_arm64.log"
AUDIT_LOG="$OUT_DIR/binary_audit_iphoneos.log"

rm -rf "$OUT_DIR"
rm -f "$PROJECT_ROOT"/BO1ZombiesiOS*.ipa
mkdir -p "$OUT_DIR" "$EXPORT_DIR"
: > "$BUILD_LOG"
: > "$AUDIT_LOG"

IPHONEOS_SDK_PATH="$(xcrun --sdk iphoneos --show-sdk-path)"
APPLE_CC="$(xcrun --sdk iphoneos --find clang)"
APPLE_CXX="$(xcrun --sdk iphoneos --find clang++)"

echo "[1/5] Validando Info.plist e garantindo libbo1z_engine.a Mach-O ARM64 ($BUNDLE_ID)..."
plutil -lint "$PROJECT_ROOT/ios_app/Info.plist"

ENGINE_LIB="$PROJECT_ROOT/build-ios/libbo1z_engine.a"
NEED_ENGINE_BUILD=0
if [ ! -f "$ENGINE_LIB" ]; then
    NEED_ENGINE_BUILD=1
elif ! xcrun lipo -info "$ENGINE_LIB" 2>/dev/null | grep -q "arm64"; then
    echo "[AVISO] $ENGINE_LIB nao eh um arquivo estatico Mach-O arm64 valido. Recompilando..."
    rm -rf "$PROJECT_ROOT/build-ios"
    NEED_ENGINE_BUILD=1
fi

if [ "$NEED_ENGINE_BUILD" -eq 1 ]; then
    echo "Compilando motor C++ com AppleClang + iPhoneOS SDK ($IPHONEOS_SDK_PATH)..."
    cmake -B "$PROJECT_ROOT/build-ios" \
        -DCMAKE_SYSTEM_NAME=iOS \
        -DCMAKE_OSX_ARCHITECTURES=arm64 \
        -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 \
        -DCMAKE_OSX_SYSROOT="$IPHONEOS_SDK_PATH" \
        -DCMAKE_C_COMPILER="$APPLE_CC" \
        -DCMAKE_CXX_COMPILER="$APPLE_CXX" \
        -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_TESTS=OFF
    cmake --build "$PROJECT_ROOT/build-ios" --target bo1z_engine -j4
fi

xcrun lipo -info "$ENGINE_LIB" | tee -a "$AUDIT_LOG"
echo "[OK] libbo1z_engine.a validado para ligacao ao target BO1ZombiesiOS."

audit_app_bundle() {
    local APP_BUNDLE="$1"
    local EXEC_PATH="$APP_BUNDLE/BO1ZombiesiOS"
    local INFO_OUT="$APP_BUNDLE/Info.plist"

    if [ ! -d "$APP_BUNDLE" ] || [ ! -f "$EXEC_PATH" ]; then
        echo "[ERRO] Bundle .app ou executavel principal ausente em $APP_BUNDLE"
        exit 1
    fi

    local NM_EXPORTED_OUT="$OUT_DIR/nm_exported_symbols.txt"
    local NM_RAW_OUT="$OUT_DIR/nm_raw_symbols.txt"
    local NM_DEMANGLED_OUT="$OUT_DIR/nm_demangled_symbols.txt"
    local NM_DEFINED_OUT="$OUT_DIR/nm_defined_symbols.txt"

    xcrun nm -gU "$EXEC_PATH" > "$NM_EXPORTED_OUT"
    xcrun nm "$EXEC_PATH" > "$NM_RAW_OUT"
    if xcrun nm -C "$EXEC_PATH" > "$NM_DEMANGLED_OUT" 2>/dev/null; then
        grep -h -vE "^[[:space:]]*(0+[[:space:]]+)?[Uu][[:space:]]+" "$NM_RAW_OUT" "$NM_DEMANGLED_OUT" > "$NM_DEFINED_OUT" || true
    else
        grep -vE "^[[:space:]]*(0+[[:space:]]+)?[Uu][[:space:]]+" "$NM_RAW_OUT" > "$NM_DEFINED_OUT" || true
    fi

    {
        echo "=== AUDITORIA EXECUTAVEL NATIVO BO1ZombiesiOS.app ==="
        file "$EXEC_PATH"
        xcrun lipo -info "$EXEC_PATH"
        echo "--- Load Commands (Plataforma iOS / SDK) ---"
        xcrun otool -l "$EXEC_PATH" | grep -A 6 -E "LC_BUILD_VERSION|LC_VERSION_MIN_IPHONEOS" || true
        echo "--- Frameworks Apple e Bibliotecas Vinculadas ---"
        xcrun otool -L "$EXEC_PATH"
        echo "--- Simbolos Nativos Exportados ---"
        grep -E "SceneDelegate|AppDelegate|BO1ViewController|BO1FastFileManagerViewController|BO1FastFileDetailViewController|BO1_Engine_Init|BO1_Engine_Shutdown|MetalRenderer_Init|DB_ValidateFastFileHeader|Import_InspectFastFile|FFM_" "$NM_EXPORTED_OUT" || true
        echo "--- Simbolos FastFile Manager (Objective-C e C++ Definidos) ---"
        grep -E "(_?OBJC_(CLASS|METACLASS)_?\\\$_BO1FastFile(Manager|Detail)ViewController|[-+]\\[BO1FastFile(Manager|Detail)ViewController[[:space:]]|BO1FastFileManagerViewController|BO1FastFileDetailViewController|FFM_AnalyzeSingleFile|FFM_WriteReportTXTToFile|FFM_WriteReportJSONToFile)" "$NM_DEFINED_OUT" | sort -u || true
        echo "--- Info.plist Bundle & Scene Manifest ---"
        plutil -lint "$INFO_OUT"
        plutil -extract CFBundleIdentifier raw -o - "$INFO_OUT"
        plutil -extract UIApplicationSceneManifest.UISceneConfigurations.UIWindowSceneSessionRoleApplication.0.UISceneDelegateClassName raw -o - "$INFO_OUT"
    } | tee -a "$AUDIT_LOG"

    local FILE_DESC
    FILE_DESC="$(file -b "$EXEC_PATH")"
    if [[ "$FILE_DESC" != *"Mach-O 64-bit executable arm64"* ]]; then
        echo "[ERRO] Executavel principal nao eh Mach-O 64-bit ARM64!"
        exit 1
    fi

    local LIPO_DESC
    LIPO_DESC="$(xcrun lipo -info "$EXEC_PATH")"
    if [[ "$LIPO_DESC" != *"arm64"* ]]; then
        echo "[ERRO] lipo -info nao confirmou arquitetura arm64!"
        exit 1
    fi

    local FFM_OBJC_CLASS_REGEX="(_?OBJC_CLASS_?\\\$_BO1FastFileManagerViewController|_?OBJC_METACLASS_?\\\$_BO1FastFileManagerViewController)"
    local FFM_OBJC_METHOD_REGEX="[-+]\\[BO1FastFileManagerViewController[[:space:]]"
    if ! grep -qE "$FFM_OBJC_CLASS_REGEX" "$NM_DEFINED_OUT"; then
        echo "[ERRO] BO1FastFileManagerViewController nao foi vinculado ao executavel BO1ZombiesiOS (OBJC_CLASS/METACLASS ausente)!"
        exit 1
    fi
    if ! grep -qE "$FFM_OBJC_METHOD_REGEX" "$NM_DEFINED_OUT"; then
        echo "[AVISO] Metodos Objective-C de BO1FastFileManagerViewController nao listados na tabela de simbolos (possivel strip local), classe ObjC confirmada."
    fi

    if ! grep -qE "(^|[[:space:]]|_)FFM_AnalyzeSingleFile([[:space:]]|\\(|$)" "$NM_DEFINED_OUT"; then
        echo "[ERRO] Simbolos C++ do FastFile Manager (FFM_AnalyzeSingleFile) ausentes no executavel BO1ZombiesiOS!"
        exit 1
    fi

    local ELF_HITS
    ELF_HITS="$(find "$APP_BUNDLE" -type f -exec file {} + | grep -i "ELF" || true)"
    if [ -n "$ELF_HITS" ]; then
        echo "[ERRO] Binario ELF Linux detectado dentro do bundle iOS!"
        echo "$ELF_HITS"
        exit 1
    fi
}

PROFILES_DIR="$HOME/Library/MobileDevice/Provisioning Profiles"
PROFILE_COUNT=0
if [ -d "$PROFILES_DIR" ]; then
    PROFILE_COUNT=$(find "$PROFILES_DIR" -maxdepth 1 -name "*.mobileprovision" 2>/dev/null | wc -l | tr -d ' ')
fi
SIGN_LINE=$(security find-identity -v -p codesigning 2>/dev/null | grep -E "Apple (Development|Distribution)|iPhone (Developer|Distribution)" | head -n 1 || true)

USE_SIGNED_BUILD=0
if [ "$FORCE_UNSIGNED_IPA" != "1" ] && [ "$PROFILE_COUNT" -gt 0 ] && [ -n "$SIGN_LINE" ]; then
    USE_SIGNED_BUILD=1
fi

if [ "$USE_SIGNED_BUILD" -eq 1 ]; then
    echo "[2/5] Credenciais Apple detectadas: executando build Release ASSINADO..."
    SIGN_IDENTITY=$(echo "$SIGN_LINE" | sed -E 's/.*"([^"]+)".*/\1/')
    FIRST_PROFILE=$(find "$PROFILES_DIR" -maxdepth 1 -name "*.mobileprovision" | head -n 1)
    security cms -D -i "$FIRST_PROFILE" > "$DECODED_PROFILE"

    PROFILE_UUID=$(/usr/libexec/PlistBuddy -c "Print :UUID" "$DECODED_PROFILE" 2>/dev/null || plutil -extract UUID raw -o - "$DECODED_PROFILE" 2>/dev/null || true)
    if [ -z "$APPLE_TEAM_ID" ]; then
        APPLE_TEAM_ID=$(/usr/libexec/PlistBuddy -c "Print :TeamIdentifier:0" "$DECODED_PROFILE" 2>/dev/null || plutil -extract TeamIdentifier.0 raw -o - "$DECODED_PROFILE" 2>/dev/null || true)
    fi

    if [ -z "$PROFILE_UUID" ] || [ -z "$APPLE_TEAM_ID" ]; then
        echo "[ERRO] Nao foi possivel extrair UUID ou TeamIdentifier do provisioning profile ($FIRST_PROFILE)."
        exit 1
    fi

    cat > "$EXPORT_PLIST" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>method</key>
    <string>${EXPORT_METHOD}</string>
    <key>teamID</key>
    <string>${APPLE_TEAM_ID}</string>
    <key>signingStyle</key>
    <string>manual</string>
    <key>signingCertificate</key>
    <string>${SIGN_IDENTITY}</string>
    <key>provisioningProfiles</key>
    <dict>
        <key>${BUNDLE_ID}</key>
        <string>${PROFILE_UUID}</string>
    </dict>
    <key>compileBitcode</key>
    <false/>
    <key>stripSwiftSymbols</key>
    <true/>
</dict>
</plist>
EOF

    echo "[3/5] Compilando Archive Release ARM64 (BO1ZombiesiOS.xcarchive)..."
    xcodebuild \
        -project BO1ZombiesiOS.xcodeproj \
        -scheme BO1ZombiesiOS \
        -sdk iphoneos \
        -destination "generic/platform=iOS" \
        -configuration "$CONFIG" \
        ARCHS=arm64 \
        ONLY_ACTIVE_ARCH=NO \
        PRODUCT_BUNDLE_IDENTIFIER="$BUNDLE_ID" \
        DEVELOPMENT_TEAM="$APPLE_TEAM_ID" \
        CODE_SIGN_STYLE=Manual \
        CODE_SIGN_IDENTITY="$SIGN_IDENTITY" \
        PROVISIONING_PROFILE_SPECIFIER="$PROFILE_UUID" \
        archive \
        -archivePath "$ARCHIVE_PATH" 2>&1 | tee -a "$BUILD_LOG"

    echo "[4/5] Exportando IPA assinado via xcodebuild -exportArchive..."
    xcodebuild -exportArchive \
        -archivePath "$ARCHIVE_PATH" \
        -exportPath "$EXPORT_DIR" \
        -exportOptionsPlist "$EXPORT_PLIST" 2>&1 | tee -a "$BUILD_LOG"

    GENERATED_IPA=$(find "$EXPORT_DIR" -maxdepth 1 -name "*.ipa" | head -n 1)
    if [ -z "$GENERATED_IPA" ] || [ ! -f "$GENERATED_IPA" ]; then
        echo "[ERRO] xcodebuild -exportArchive nao produziu nenhum arquivo .ipa em $EXPORT_DIR."
        exit 1
    fi

    FINAL_IPA="$PROJECT_ROOT/BO1ZombiesiOS.ipa"
    cp "$GENERATED_IPA" "$FINAL_IPA"

    echo "[5/5] Auditando BO1ZombiesiOS.app e assinatura do IPA gerado..."
    VERIFY_DIR="$OUT_DIR/verify"
    mkdir -p "$VERIFY_DIR"
    unzip -q "$FINAL_IPA" -d "$VERIFY_DIR"
    APP_BUNDLE=$(find "$VERIFY_DIR/Payload" -maxdepth 1 -name "*.app" | head -n 1)
    audit_app_bundle "$APP_BUNDLE"
    codesign --verify --deep --strict --verbose=2 "$APP_BUNDLE" 2>&1 | tee -a "$AUDIT_LOG"
    codesign -dvv "$APP_BUNDLE" 2>&1 | grep -E "Authority|TeamIdentifier|Identifier|Format" | tee -a "$AUDIT_LOG"
    (cd "$VERIFY_DIR/Payload" && zip -qry "$OUT_DIR/BO1ZombiesiOS.app.zip" "$(basename "$APP_BUNDLE")")
    rm -rf "$VERIFY_DIR"

    ls -lh "$FINAL_IPA" "$OUT_DIR/BO1ZombiesiOS.app.zip"
    echo "[OK] IPA Release ARM64 ASSINADO gerado: $FINAL_IPA"
else
    if [ "$ALLOW_UNSIGNED_FALLBACK" != "1" ]; then
        echo "[ERRO] Certificado ou provisioning profile ausente (identidade='$SIGN_LINE', perfis=$PROFILE_COUNT)."
        exit 1
    fi

    echo "[2/5] Nenhum certificado Apple disponivel: compilando BO1ZombiesiOS.app + IPA sideload..."
    echo "[3/5] Compilando target BO1ZombiesiOS ($CONFIG) com AppleClang + iphoneos arm64..."
    xcodebuild \
        -project BO1ZombiesiOS.xcodeproj \
        -scheme BO1ZombiesiOS \
        -sdk iphoneos \
        -arch arm64 \
        -configuration "$CONFIG" \
        ONLY_ACTIVE_ARCH=NO \
        SYMROOT="$OUT_DIR/Derived" \
        PRODUCT_BUNDLE_IDENTIFIER="$BUNDLE_ID" \
        CODE_SIGN_IDENTITY="" \
        CODE_SIGNING_REQUIRED=NO \
        CODE_SIGNING_ALLOWED=NO \
        build 2>&1 | tee -a "$BUILD_LOG"

    APP_PATH="$OUT_DIR/Derived/${CONFIG}-iphoneos/BO1ZombiesiOS.app"
    if [ ! -d "$APP_PATH" ] || [ ! -f "$APP_PATH/BO1ZombiesiOS" ]; then
        echo "[ERRO] Bundle .app ou binario ARM64 ausente em $APP_PATH"
        exit 1
    fi

    echo "[4/5] Preparando BO1ZombiesiOS.app e Payload/ para assinatura (Sideloadly / AltStore / SideStore)..."
    mkdir -p "$PAYLOAD_DIR"
    cp -R "$APP_PATH" "$PAYLOAD_DIR/"
    rm -rf "$PAYLOAD_DIR/BO1ZombiesiOS.app/_CodeSignature"
    rm -f "$PAYLOAD_DIR/BO1ZombiesiOS.app/embedded.mobileprovision"

    audit_app_bundle "$PAYLOAD_DIR/BO1ZombiesiOS.app"

    (cd "$PAYLOAD_DIR" && zip -qry "$OUT_DIR/BO1ZombiesiOS.app.zip" "BO1ZombiesiOS.app")
    FINAL_IPA="$PROJECT_ROOT/BO1ZombiesiOS-unsigned-sideload.ipa"
    (cd "$OUT_DIR" && zip -qry "$FINAL_IPA" Payload)

    echo "[5/5] Auditando integridade do pacote IPA e .app.zip..."
    unzip -tq "$FINAL_IPA"
    unzip -tq "$OUT_DIR/BO1ZombiesiOS.app.zip"
    ls -lh "$FINAL_IPA" "$OUT_DIR/BO1ZombiesiOS.app.zip"
    echo "[OK] BO1ZombiesiOS.app + IPA Release ARM64 gerados (sideload): $FINAL_IPA"
    echo "[NOTA] Este IPA nao possui assinatura Apple; assine via Sideloadly, AltStore, SideStore ou Xcode para instalar no iPhone 14 Pro."
fi
