#!/bin/bash
set -euo pipefail

echo "================================================================="
echo "  PASSO 3 — COMPILAR MOTOR C++ RELEASE PARA arm64-apple-ios"
echo "================================================================="

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(dirname "$SCRIPT_DIR")"
cd "$PROJECT_ROOT"

HOST_OS="$(uname -s)"
HOST_ARCH="$(uname -m)"
echo "[1/5] Confirmando ambiente mac_mini_m2 (Darwin/Xcode): OS=$HOST_OS ARCH=$HOST_ARCH"
if [ "$HOST_OS" != "Darwin" ]; then
    echo "[ERRO BLOQUEANTE] Host atual eh '$HOST_OS' ($HOST_ARCH)."
    echo "Este script nao simula compilacao Apple no Linux; requer o runner mac_mini_m2 (macOS) com AppleClang e SDK iPhoneOS."
    exit 2
fi

if ! command -v xcrun >/dev/null 2>&1 || ! command -v cmake >/dev/null 2>&1; then
    echo "[ERRO BLOQUEANTE] xcrun ou cmake nao disponivel no host."
    exit 2
fi

echo "[2/5] Validando AppleClang e SDK iPhoneOS oficial..."
IPHONEOS_SDK="$(xcrun --sdk iphoneos --show-sdk-path 2>/dev/null || true)"
IPHONEOS_VER="$(xcrun --sdk iphoneos --show-sdk-version 2>/dev/null || true)"
APPLE_CC="$(xcrun --sdk iphoneos --find clang 2>/dev/null || true)"
APPLE_CXX="$(xcrun --sdk iphoneos --find clang++ 2>/dev/null || true)"

if [ -z "$IPHONEOS_SDK" ] || [ ! -d "$IPHONEOS_SDK" ] || ! echo "$IPHONEOS_SDK" | grep -q "iPhoneOS"; then
    echo "[ERRO BLOQUEANTE] SDK iPhoneOS oficial nao encontrado (obtido: '$IPHONEOS_SDK')."
    exit 3
fi

if [ -z "$APPLE_CC" ] || [ -z "$APPLE_CXX" ] || ! "$APPLE_CXX" --version | grep -qi "Apple clang"; then
    echo "[ERRO BLOQUEANTE] Compilador nao corresponde ao AppleClang para iPhoneOS ($APPLE_CXX)."
    exit 3
fi

echo "  * iPhoneOS SDK : $IPHONEOS_SDK (v$IPHONEOS_VER)"
echo "  * AppleClang C : $APPLE_CC"
echo "  * AppleClang C++: $APPLE_CXX"
"$APPLE_CXX" --version | head -n 2

echo "[3/5] Configurando CMake Release para arm64-apple-ios (Deployment Target 15.0)..."
BUILD_IOS_DIR="$PROJECT_ROOT/build-ios"
if [ "${VERIFY_ONLY:-0}" != "1" ]; then
    rm -rf "$BUILD_IOS_DIR"
    cmake -B "$BUILD_IOS_DIR" \
        -DCMAKE_SYSTEM_NAME=iOS \
        -DCMAKE_OSX_ARCHITECTURES=arm64 \
        -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 \
        -DCMAKE_OSX_SYSROOT="$IPHONEOS_SDK" \
        -DCMAKE_C_COMPILER="$APPLE_CC" \
        -DCMAKE_CXX_COMPILER="$APPLE_CXX" \
        -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_TESTS=OFF

    echo "[4/5] Compilando bo1z_engine e runtime nativo iOS (sem harnesses desktop)..."
    cmake --build "$BUILD_IOS_DIR" --target bo1z_engine bo1z_runtime_poc -j4
else
    echo "[4/5] Modo VERIFY_ONLY=1: inspecionando build-ios existente sem recompilar..."
fi

echo "--- Estrutura gerada em build-ios/ ---"
find "$BUILD_IOS_DIR" -maxdepth 4 \( -name "libbo1z_engine.a" -o -name "bo1z_runtime_poc*" \) | sort

# Localizar biblioteca estatica e executavel nativo (CMake com SYSTEM_NAME=iOS habilita CMAKE_MACOSX_BUNDLE=ON por padrao,
# gerando bo1z_runtime_poc.app/bo1z_runtime_poc ou sob subdiretorios de configuracao em geradores multi-config).
ENGINE_LIB=""
for candidate in \
    "$BUILD_IOS_DIR/libbo1z_engine.a" \
    "$BUILD_IOS_DIR/Release-iphoneos/libbo1z_engine.a" \
    "$BUILD_IOS_DIR/Release/libbo1z_engine.a"; do
    if [ -f "$candidate" ]; then
        ENGINE_LIB="$candidate"
        break
    fi
done
if [ -z "$ENGINE_LIB" ]; then
    ENGINE_LIB="$(find "$BUILD_IOS_DIR" -type f -name "libbo1z_engine.a" | head -n 1 || true)"
fi

RUNTIME_BIN=""
for candidate in \
    "$BUILD_IOS_DIR/bo1z_runtime_poc.app/bo1z_runtime_poc" \
    "$BUILD_IOS_DIR/Release-iphoneos/bo1z_runtime_poc.app/bo1z_runtime_poc" \
    "$BUILD_IOS_DIR/Release/bo1z_runtime_poc.app/bo1z_runtime_poc" \
    "$BUILD_IOS_DIR/bo1z_runtime_poc" \
    "$BUILD_IOS_DIR/Release-iphoneos/bo1z_runtime_poc" \
    "$BUILD_IOS_DIR/Release/bo1z_runtime_poc"; do
    if [ -f "$candidate" ]; then
        RUNTIME_BIN="$candidate"
        break
    fi
done
if [ -z "$RUNTIME_BIN" ]; then
    RUNTIME_BIN="$(find "$BUILD_IOS_DIR" -type f -name "bo1z_runtime_poc" ! -path "*/CMakeFiles/*" | head -n 1 || true)"
fi

if [ -z "$ENGINE_LIB" ] || [ ! -f "$ENGINE_LIB" ]; then
    echo "[ERRO] libbo1z_engine.a nao encontrado recursivamente em $BUILD_IOS_DIR"
    find "$BUILD_IOS_DIR" -maxdepth 3
    exit 4
fi
if [ -z "$RUNTIME_BIN" ] || [ ! -f "$RUNTIME_BIN" ]; then
    echo "[ERRO] Executavel bo1z_runtime_poc nao encontrado recursivamente em $BUILD_IOS_DIR (nem dentro de bo1z_runtime_poc.app)"
    find "$BUILD_IOS_DIR" -maxdepth 3
    exit 4
fi

# Garantir caminho canonico build-ios/libbo1z_engine.a para o projeto Xcode caso o gerador use subdiretorio (ex: Release-iphoneos)
if [ "$ENGINE_LIB" != "$BUILD_IOS_DIR/libbo1z_engine.a" ]; then
    cp -f "$ENGINE_LIB" "$BUILD_IOS_DIR/libbo1z_engine.a"
fi

echo "  [LOCALIZADO] ENGINE_LIB  = $ENGINE_LIB"
echo "  [LOCALIZADO] RUNTIME_BIN = $RUNTIME_BIN"

echo "[5/5] Verificando arquitetura ARM64 e plataforma iPhoneOS (file / lipo / otool)..."
file "$ENGINE_LIB"
xcrun lipo -info "$ENGINE_LIB"
if ! xcrun lipo -info "$ENGINE_LIB" | grep -q "arm64"; then
    echo "[ERRO] libbo1z_engine.a nao contem arquitetura arm64!"
    exit 5
fi

# Extrair todos os objetos de libbo1z_engine.a para confirmar Mach-O ARM64 iOS e ausencia total de ELF/macOS
TMP_AUDIT="$(mktemp -d)"
trap 'rm -rf "$TMP_AUDIT"' EXIT
(cd "$TMP_AUDIT" && ar x "$ENGINE_LIB")
OBJ_COUNT=$(find "$TMP_AUDIT" -name "*.o" | wc -l | tr -d ' ')
ELF_COUNT=$(find "$TMP_AUDIT" -name "*.o" -exec file {} + | grep -ci "ELF" || true)
MACHO_COUNT=$(find "$TMP_AUDIT" -name "*.o" -exec file {} + | grep -c "Mach-O 64-bit object arm64" || true)
echo "  * Objetos no arquivo libbo1z_engine.a: total=$OBJ_COUNT | Mach-O arm64=$MACHO_COUNT | ELF=$ELF_COUNT"
if [ "$ELF_COUNT" -ne 0 ] || [ "$OBJ_COUNT" -eq 0 ] || [ "$MACHO_COUNT" -ne "$OBJ_COUNT" ]; then
    echo "[ERRO] Conteudo de libbo1z_engine.a invalido ou contaminado por ELF/arquitetura incorreta!"
    exit 5
fi

SAMPLE_OBJ="$(find "$TMP_AUDIT" -name "*.o" | head -n 1)"
echo "  * Inspecao LC_BUILD_VERSION em objeto do motor ($(basename "$SAMPLE_OBJ")):"
OBJ_LC="$(xcrun otool -l "$SAMPLE_OBJ" | grep -A 6 -E "LC_BUILD_VERSION|LC_VERSION_MIN_IPHONEOS" || true)"
echo "$OBJ_LC"
if ! echo "$OBJ_LC" | grep -qiE "platform[[:space:]]+(2|IOS)|LC_VERSION_MIN_IPHONEOS"; then
    echo "[ERRO] Objeto do motor nao possui plataforma iOS/iPhoneOS confirmada em LC_BUILD_VERSION!"
    exit 5
fi
if echo "$OBJ_LC" | grep -qiE "platform[[:space:]]+(1|7|MACOS|IOSSIMULATOR)"; then
    echo "[ERRO] Objeto do motor compilado para macOS ou Simulador em vez de iPhoneOS!"
    exit 5
fi

echo "  * Inspecao do executavel runtime ($RUNTIME_BIN):"
file "$RUNTIME_BIN"
if ! file -b "$RUNTIME_BIN" | grep -q "Mach-O 64-bit executable arm64"; then
    echo "[ERRO] Runtime nao eh um executavel Mach-O 64-bit arm64!"
    exit 5
fi
xcrun lipo -info "$RUNTIME_BIN"
if ! xcrun lipo -info "$RUNTIME_BIN" | grep -q "arm64"; then
    echo "[ERRO] lipo -info do runtime nao confirmou arm64!"
    exit 5
fi

RUNTIME_LC="$(xcrun otool -l "$RUNTIME_BIN" | grep -A 6 -E "LC_BUILD_VERSION|LC_VERSION_MIN_IPHONEOS" || true)"
echo "$RUNTIME_LC"
if ! echo "$RUNTIME_LC" | grep -qiE "platform[[:space:]]+(2|IOS)|LC_VERSION_MIN_IPHONEOS"; then
    echo "[ERRO] Runtime nao possui plataforma iOS/iPhoneOS confirmada em LC_BUILD_VERSION!"
    exit 5
fi
if echo "$RUNTIME_LC" | grep -qiE "platform[[:space:]]+(1|7|MACOS|IOSSIMULATOR)"; then
    echo "[ERRO] Runtime compilado para macOS ou Simulador em vez de iPhoneOS!"
    exit 5
fi
xcrun otool -L "$RUNTIME_BIN"

# Garantir que harnesses exclusivos de desktop nao foram compilados neste diretorio build-ios
for dh in bo1_device_validation_harness demo_3d_independence_harness gameplay_fps_harness polishing_stress_harness bo1z_app_test_harness phase7_integrated_runtime phase8_integrated_runtime phase9_playable_demo; do
    if [ -n "$(find "$BUILD_IOS_DIR" -maxdepth 3 -name "${dh}*" ! -path "*/CMakeFiles/*" 2>/dev/null)" ]; then
        echo "[ERRO] Harness exclusivo de desktop encontrado em build-ios/: $dh"
        exit 5
    fi
done

echo ""
echo "================================================================="
echo "  PASSO 3 CONCLUIDO: libbo1z_engine.a + runtime ARM64 iPhoneOS OK!"
echo "================================================================="
