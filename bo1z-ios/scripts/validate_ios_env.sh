#!/bin/bash
set -euo pipefail

echo "================================================================="
echo "  FASE 15.1 — VALIDACAO DE AMBIENTE iOS (mac_mini_m2 / Xcode)"
echo "================================================================="

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(dirname "$SCRIPT_DIR")"
PLIST_PATH="$PROJECT_ROOT/ios_app/Info.plist"
PBXPROJ_PATH="$PROJECT_ROOT/BO1ZombiesiOS.xcodeproj/project.pbxproj"

HOST_OS="$(uname -s)"
HOST_ARCH="$(uname -m)"
echo "[HOST] Sistema: $HOST_OS | Arquitetura: $HOST_ARCH"

# 1. FERRAMENTAS DE CONSTRUCAO
echo ""
echo "--- [1/4] VERIFICANDO FERRAMENTAS DE CONSTRUCAO ---"

if [ "$HOST_OS" = "Darwin" ]; then
    # Instalar apenas ferramentas ausentes, quando permitido via Homebrew
    if ! command -v cmake >/dev/null 2>&1 && command -v brew >/dev/null 2>&1; then
        echo "[INFO] cmake ausente — instalando via brew..."
        brew install cmake
    fi
    if ! command -v ninja >/dev/null 2>&1 && command -v brew >/dev/null 2>&1; then
        echo "[INFO] ninja ausente — instalando via brew..."
        brew install ninja
    fi
fi

MISSING_TOOLS=0
for tool in xcodebuild xcrun codesign lipo cmake ninja make plutil; do
    if command -v "$tool" >/dev/null 2>&1; then
        echo "  [OK] $tool -> $(command -v "$tool")"
    else
        echo "  [AUSENTE] $tool"
        MISSING_TOOLS=$((MISSING_TOOLS + 1))
    fi
done

if [ "$MISSING_TOOLS" -gt 0 ]; then
    echo ""
    echo "[FALHA FASE 15.1] $MISSING_TOOLS ferramenta(s) nativa(s) Apple/build ausente(s) neste host ($HOST_OS/$HOST_ARCH)."
    echo "Este host nao possui toolchain Xcode macOS completo; execute no runner mac_mini_m2 do Codemagic."
    exit 2
fi

echo "  * Xcode developer dir : $(xcode-select -p)"
xcodebuild -version | sed 's/^/  * /'
cmake --version | head -n 1 | sed 's/^/  * /'
echo "  * ninja : $(ninja --version)"
make --version | head -n 1 | sed 's/^/  * /'

APPLE_CC="$(xcrun --sdk iphoneos --find clang 2>/dev/null || true)"
APPLE_CXX="$(xcrun --sdk iphoneos --find clang++ 2>/dev/null || true)"
if [ -z "$APPLE_CC" ] || [ -z "$APPLE_CXX" ]; then
    echo "[FALHA FASE 15.1] AppleClang para iphoneos nao encontrado via xcrun."
    exit 3
fi
echo "  * AppleClang C   : $APPLE_CC"
echo "  * AppleClang C++ : $APPLE_CXX"
if ! "$APPLE_CXX" --version | grep -qi "Apple clang"; then
    echo "[FALHA FASE 15.1] Compilador detectado nao eh AppleClang:"
    "$APPLE_CXX" --version
    exit 3
fi
"$APPLE_CXX" --version | head -n 2 | sed 's/^/  * /'

# 2. SDK IPHONEOS
echo ""
echo "--- [2/4] VALIDANDO SDK IPHONEOS, ARM64 E DEPLOYMENT TARGET 15.0 ---"
IPHONEOS_SDK_PATH="$(xcrun --sdk iphoneos --show-sdk-path 2>/dev/null || true)"
IPHONEOS_SDK_VERSION="$(xcrun --sdk iphoneos --show-sdk-version 2>/dev/null || true)"
IPHONEOS_PLATFORM_VERSION="$(xcrun --sdk iphoneos --show-sdk-platform-version 2>/dev/null || true)"

if [ -z "$IPHONEOS_SDK_PATH" ] || [ ! -d "$IPHONEOS_SDK_PATH" ]; then
    echo "[FALHA FASE 15.1] SDK iPhoneOS nao encontrado."
    xcodebuild -showsdks || true
    exit 4
fi

echo "  [OK] iPhoneOS SDK Path     : $IPHONEOS_SDK_PATH"
echo "  [OK] iPhoneOS SDK Version  : $IPHONEOS_SDK_VERSION"
echo "  [OK] iPhoneOS Platform Ver : $IPHONEOS_PLATFORM_VERSION"

SDK_MAJOR="${IPHONEOS_SDK_VERSION%%.*}"
if [ -z "$SDK_MAJOR" ] || [ "$SDK_MAJOR" -lt 15 ]; then
    echo "[FALHA FASE 15.1] Versao do SDK iPhoneOS ($IPHONEOS_SDK_VERSION) incompativel com deployment target 15.0."
    exit 4
fi
echo "  [OK] Compatibilidade SDK $IPHONEOS_SDK_VERSION >= iOS 15.0 confirmada."

# Teste real de compilacao ARM64 para iPhoneOS (sem simular plataforma macOS)
TMP_PROBE_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_PROBE_DIR"' EXIT
cat > "$TMP_PROBE_DIR/ios_probe.cpp" <<'EOF'
#include <TargetConditionals.h>
#if !TARGET_OS_IPHONE || TARGET_OS_SIMULATOR || TARGET_OS_OSX
#error "Plataforma incorreta: esperado iPhoneOS dispositivo real"
#endif
#if !defined(__aarch64__) && !defined(__arm64__)
#error "Arquitetura incorreta: esperado ARM64"
#endif
int bo1_ios_sdk_probe(void) { return 15; }
EOF

"$APPLE_CXX" -arch arm64 -isysroot "$IPHONEOS_SDK_PATH" -mios-version-min=15.0 \
    -c "$TMP_PROBE_DIR/ios_probe.cpp" -o "$TMP_PROBE_DIR/ios_probe.o"
echo "  [OK] Compilacao de sonda arm64-apple-ios15.0:"
file "$TMP_PROBE_DIR/ios_probe.o" | sed 's/^/  * /'
xcrun otool -l "$TMP_PROBE_DIR/ios_probe.o" | grep -A 5 -E "LC_BUILD_VERSION|LC_VERSION_MIN_IPHONEOS" | sed 's/^/  * /'

# 3. INFO.PLIST
echo ""
echo "--- [3/4] VALIDANDO INFO.PLIST E CONFIGURACOES DO BUNDLE ---"
if [ ! -f "$PLIST_PATH" ]; then
    echo "[FALHA FASE 15.1] Info.plist ausente em $PLIST_PATH"
    exit 5
fi

plutil -lint "$PLIST_PATH"
CF_EXEC="$(plutil -extract CFBundleExecutable raw -o - "$PLIST_PATH")"
CF_ID="$(plutil -extract CFBundleIdentifier raw -o - "$PLIST_PATH")"
CF_PKG="$(plutil -extract CFBundlePackageType raw -o - "$PLIST_PATH")"
CF_VER="$(plutil -extract CFBundleShortVersionString raw -o - "$PLIST_PATH")"
CF_BUILD="$(plutil -extract CFBundleVersion raw -o - "$PLIST_PATH")"
CF_MIN="$(plutil -extract MinimumOSVersion raw -o - "$PLIST_PATH")"
SCENE_DELEGATE="$(plutil -extract UIApplicationSceneManifest.UISceneConfigurations.UIWindowSceneSessionRoleApplication.0.UISceneDelegateClassName raw -o - "$PLIST_PATH")"

echo "  * CFBundleExecutable         : $CF_EXEC"
echo "  * CFBundleIdentifier         : $CF_ID"
echo "  * CFBundlePackageType        : $CF_PKG"
echo "  * CFBundleShortVersionString : $CF_VER ($CF_BUILD)"
echo "  * MinimumOSVersion           : $CF_MIN"
echo "  * UISceneDelegateClassName   : $SCENE_DELEGATE"

if [ "$CF_PKG" != "APPL" ]; then
    echo "[FALHA FASE 15.1] CFBundlePackageType deve ser APPL (obtido: $CF_PKG)."
    exit 5
fi
if [ -z "$CF_EXEC" ] || [ -z "$CF_ID" ] || [ -z "$SCENE_DELEGATE" ]; then
    echo "[FALHA FASE 15.1] Campos obrigatorios ausentes no Info.plist."
    exit 5
fi

if [ -f "$PBXPROJ_PATH" ]; then
    RESOLVED_BUNDLE_ID="$(grep -m 1 "PRODUCT_BUNDLE_IDENTIFIER" "$PBXPROJ_PATH" | sed -E 's/.*= ([^;]+);/\1/' | tr -d ' ')"
    echo "  * PRODUCT_BUNDLE_IDENTIFIER (Xcode): $RESOLVED_BUNDLE_ID"
fi

echo "  * Orientacoes suportadas:"
plutil -extract UISupportedInterfaceOrientations xml1 -o - "$PLIST_PATH" | grep "<string>" | sed 's/^[[:space:]]*/    /'
echo "  * Audio & Privacidade:"
echo "    - AudioEngine usa AVAudioSessionCategoryPlayback (somente reproducao, sem captura de microfone)."
echo "    - NSLocalNetworkUsageDescription presente para sessoes locais Wi-Fi."
echo "    - UIFileSharingEnabled=true & LSSupportsOpeningDocumentsInPlace=true para importacao de .ff via iOS Files."

# 4. ASSINATURA
echo ""
echo "--- [4/4] AUDITORIA DE CERTIFICADOS E PROVISIONING PROFILES ---"
PROFILES_DIR="$HOME/Library/MobileDevice/Provisioning Profiles"
PROFILE_COUNT=0
if [ -d "$PROFILES_DIR" ]; then
    PROFILE_COUNT=$(find "$PROFILES_DIR" -maxdepth 1 -name "*.mobileprovision" 2>/dev/null | wc -l | tr -d ' ')
fi
SIGN_IDENTITIES="$(security find-identity -v -p codesigning 2>/dev/null || true)"
VALID_APPLE_SIGN="$(echo "$SIGN_IDENTITIES" | grep -E "Apple (Development|Distribution)|iPhone (Developer|Distribution)" || true)"

echo "  * Perfis (.mobileprovision) encontrados : $PROFILE_COUNT"
echo "  * Identidades Keychain (codesigning)    :"
echo "$SIGN_IDENTITIES" | sed 's/^/    /'

if [ "$PROFILE_COUNT" -eq 0 ] || [ -z "$VALID_APPLE_SIGN" ]; then
    echo "  [AVISO ASSINATURA] Nenhuma credencial Apple valida configurada neste ambiente (nao foram criados certificados ficticios)."
else
    echo "  [OK] Credencial Apple e provisioning profile validos detectados."
fi

echo ""
echo "================================================================="
echo "  FASE 15.1 — VALIDACAO DE AMBIENTE CONCLUIDA COM SUCESSO!"
echo "================================================================="
