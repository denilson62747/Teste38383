# FASE 15 — PASSO 3: Diagnóstico de Caminhos iOS CMake e Correção de Validação (`mac_mini_m2`)

## 1. Causa Raiz Comprovada da Falha Após 100% no `mac_mini_m2`

* **Por que o build chegou a 100% e falhou apenas na validação de caminhos:**
  1. Em `bo1z-ios/CMakeLists.txt`, não são definidos `CMAKE_ARCHIVE_OUTPUT_DIRECTORY` nem `CMAKE_RUNTIME_OUTPUT_DIRECTORY` personalizados; portanto, em builds single-config (`Unix Makefiles`), a biblioteca estática vai para `build-ios/libbo1z_engine.a` (ou `build-ios/<Config>-iphoneos/libbo1z_engine.a` se um gerador multi-config for usado).
  2. Entretanto, ao configurar o CMake com **`-DCMAKE_SYSTEM_NAME=iOS`**, o módulo oficial do CMake (`Modules/Platform/Darwin.cmake`, linhas 3–5) ativa automaticamente **`CMAKE_MACOSX_BUNDLE ON`**:
     ```cmake
     if(CMAKE_SYSTEM_NAME STREQUAL "iOS" OR CMAKE_SYSTEM_NAME STREQUAL "tvOS" OR CMAKE_SYSTEM_NAME STREQUAL "watchOS")
       if(NOT DEFINED CMAKE_MACOSX_BUNDLE)
         set(CMAKE_MACOSX_BUNDLE ON)
       endif()
     ```
  3. Por causa de `CMAKE_MACOSX_BUNDLE=ON`, o target executável `bo1z_runtime_poc` **não** é gerado como arquivo plano `build-ios/bo1z_runtime_poc`, e sim dentro de um **app bundle iOS**:
     * **`build-ios/bo1z_runtime_poc.app/bo1z_runtime_poc`** (ou `build-ios/Release-iphoneos/bo1z_runtime_poc.app/bo1z_runtime_poc` / `build-ios/Release/bo1z_runtime_poc.app/bo1z_runtime_poc` em geradores multi-config).
  4. Como a versão anterior de `bo1z-ios/scripts/build_release_ios_step3.sh` exigia estritamente `-f "$BUILD_IOS_DIR/bo1z_runtime_poc"`, ela abortava com `exit 4` mesmo com `libbo1z_engine.a` e `bo1z_runtime_poc.app/bo1z_runtime_poc` compilados a 100%.

---

## 2. Correções Aplicadas em `bo1z-ios/scripts/build_release_ios_step3.sh` (Sem Alterar o Motor)

1. **Inspeção recursiva de `build-ios/`:** registra no log a árvore gerada (`find "$BUILD_IOS_DIR" -maxdepth 4 \( -name "libbo1z_engine.a" -o -name "bo1z_runtime_poc*" \) | sort`) e suporta modo `VERIFY_ONLY=1` caso queira auditar um `build-ios/` já existente sem recompilar.
2. **Resolução dos caminhos reais sem aceitar falsos caminhos:**
   * Busca `libbo1z_engine.a` em `build-ios/libbo1z_engine.a`, `build-ios/Release-iphoneos/libbo1z_engine.a`, `build-ios/Release/libbo1z_engine.a` e fallback via `find "$BUILD_IOS_DIR" -type f -name "libbo1z_engine.a"`. Se vier de subdiretório multi-config, copia para o caminho canônico `build-ios/libbo1z_engine.a` esperado pelo `BO1ZombiesiOS.xcodeproj`.
   * Busca o executável `bo1z_runtime_poc` dentro de `bo1z_runtime_poc.app/bo1z_runtime_poc` (incluindo `Release-iphoneos/bo1z_runtime_poc.app/bo1z_runtime_poc`, `Release/bo1z_runtime_poc.app/bo1z_runtime_poc`) ou caminho plano/recursivo excluindo `CMakeFiles/`.
3. **Verificações rigorosas mantidas (sem enfraquecimento):**
   * `file`, `xcrun lipo -info` (`arm64` obrigatório) em `libbo1z_engine.a` e `RUNTIME_BIN`.
   * Extração completa (`ar x`) dos objetos `.o` de `libbo1z_engine.a` confirmando `ELF=0` e `100%` `Mach-O 64-bit object arm64`.
   * `xcrun otool -l` nos objetos de `libbo1z_engine.a` e em `RUNTIME_BIN` exigindo explicitamente `LC_BUILD_VERSION` com plataforma iOS (`platform 2` / `IOS` ou `LC_VERSION_MIN_IPHONEOS`) e rejeitando `platform 1` (`MACOS`) ou `platform 7` (`IOSSIMULATOR`).
   * `xcrun otool -L "$RUNTIME_BIN"` e verificação de ausência de harnesses desktop em `build-ios/`.

---

## 3. Verificações Executadas Localmente Pós-Correção (`2026-12-03T03:47:06-08:00`)

| Verificação | Resultado | Observação |
| :--- | :---: | :--- |
| `bash -n bo1z-ios/scripts/build_release_ios_step3.sh` | **PASS** | Sintaxe Bash válida |
| Prova CMake `Modules/Platform/Darwin.cmake` (linhas 3–5) | **CONFIRMADO** | `CMAKE_SYSTEM_NAME == "iOS"` define `CMAKE_MACOSX_BUNDLE ON` por padrão |
| Execução de `./bo1z-ios/scripts/build_release_ios_step3.sh` neste Linux | **EXIT CODE 2 (Esperado)** | Recusa simular Apple no Linux (`OS=Linux ARCH=x86_64`) |
| `./bo1z-ios/build/test_ios_engine_integration` | **PASS** | Motor e ciclo Init/Shutdown validados |
| Compilação Android (`compile_applet`) | **BUILD SUCCEEDED** | Projeto Android intacto |

---

## 4. Pendência para Validação Final (`Exit Code 0`)

* Este container Linux não possui acesso ao `mac_mini_m2` nem ao diretório `build-ios` gerado no Codemagic; portanto, o código corrigido de `bo1z-ios/scripts/build_release_ios_step3.sh` **ainda precisa ser executado no próximo run do workflow `bo1z-ios-arm64-release-ipa` no `mac_mini_m2`** para registrar os caminhos exatos no runner, confirmar `LC_BUILD_VERSION` real e obter `exit code 0`.
