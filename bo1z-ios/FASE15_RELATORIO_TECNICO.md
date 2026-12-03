# FASE 15 — Relatório Técnico: Build Nativo e Validação de Inicialização iOS (`BO1ZombiesiOS.app`)

## 1. Resumo Executivo e Limitação Crítica de Ambiente

* **Estado da Compilação Gráfica (`BO1ZombiesiOS.app`) neste host:** **NÃO COMPILADA LOCALMENTE — BLOQUEADA POR AUSÊNCIA DE `macOS / Xcode / iPhoneOS.sdk`**.
* **Motivo comprovado:** Este ambiente de execução é GNU/Linux (`x86_64`) sem `xcodebuild`, sem `AppleClang` com sysroot Darwin e sem `iPhoneOS.sdk` (`UIKit`, `MetalKit`, `AVFoundation`, `UniformTypeIdentifiers`). Conforme diretriz da Fase 15, a geração física de `BO1ZombiesiOS.app` e do `.ipa` **não é declarada concluída** apenas com testes Linux/QEMU ARM64 — ela exige obrigatoriamente a execução do workflow **`bo1z-ios-arm64-release-ipa`** no runner **`mac_mini_m2`** do Codemagic.
* **O que foi auditado, corrigido e validado nesta fase:** Auditoria completa do workflow Codemagic, projeto Xcode (`BO1ZombiesiOS.xcodeproj`), script de empacotamento (`scripts/package_ipa.sh`), código Objective-C++/Metal (`ios_app/BO1ViewController.mm`), headers Apple/iOS do motor C++ (`src/bo1_memory.cpp`, `src/bo1_diagnostics.cpp`), validação de sintaxe Clang C++20 com `-Wall -Wextra -Werror=return-type`, verificação Mach-O ARM64, suíte completa de 14 testes + 3 runtimes em `x86_64` e `QEMU ARM64`, além da preservação integral do projeto Android.

---

## 2. Auditoria do Workflow `bo1z-ios-arm64-release-ipa` e do Projeto Xcode

### 2.1. Problemas Reais Encontrados e Corrigidos

1. **Risco de Ligação com Biblioteca Estática Linux ELF (`build_arm64/libbo1z_engine.a`):**
   * **Problema:** `scripts/package_ipa.sh` e a fase `SHPHASE1` (`Verify & Build libbo1z_engine.a`) em `BO1ZombiesiOS.xcodeproj/project.pbxproj` aceitavam `build_arm64/libbo1z_engine.a` caso `build-ios/libbo1z_engine.a` estivesse ausente, e `LIBRARY_SEARCH_PATHS` incluía `$(SRCROOT)/build_arm64` e `$(SRCROOT)/build`. Como `build_arm64/libbo1z_engine.a` é compilada para testes ELF/QEMU em Linux, um build isolado no macOS poderia tentar vincular objetos ELF ou falhar na etapa `BLIB001`.
   * **Correção:** `src/xcode_gen.cpp`, `BO1ZombiesiOS.xcodeproj/project.pbxproj` e `scripts/package_ipa.sh` foram atualizados para exigir exclusivamente `${SRCROOT}/build-ios/libbo1z_engine.a`, validando via `xcrun lipo -info` a presença de arquitetura `arm64`, e removendo `build_arm64`/`build` de `LIBRARY_SEARCH_PATHS` e a flag duplicada `-lbo1z_engine` de `OTHER_LDFLAGS` (mantendo `BLIB001`, `-ObjC` e `-lc++`).

2. **Xcode 15+ User Script Sandboxing (`SHPHASE1`):**
   * **Problema:** Versões recentes do Xcode no runner `mac_mini_m2` ativam `ENABLE_USER_SCRIPT_SANDBOXING` por padrão, bloqueando chamadas a `cmake` e `xcrun` dentro do `PBXShellScriptBuildPhase`.
   * **Correção:** Adicionado `ENABLE_USER_SCRIPT_SANDBOXING = NO;` às configurações `Debug` e `Release` em `src/xcode_gen.cpp` / `project.pbxproj`, além de `export PATH="/opt/homebrew/bin:/usr/local/bin:$PATH"` e `set -e` em `SHPHASE1`.

3. **Validação Metal 3 Sem Textura Registrada (`BO1ViewController.mm`):**
   * **Problema:** O shader `bo1_fragment_textured` em `src/bo1_metal_pipeline.cpp` declara `texture2d<float> diffuseTex [[texture(0)]]`, mas `drawInMTKView:` em `ios_app/BO1ViewController.mm` não vinculava nenhuma `MTLTexture` no slot `0` quando `self.gpuTextures` estava vazio. No iOS Metal Driver / Metal API Validation, isso provoca falha em `validateFunctionArguments` (`missing texture binding at index 0`).
   * **Correção:** Criada a propriedade `fallbackWhiteTexture` (textura `RGBA8Unorm` 1x1 branca alocada em `buildMetalPipeline`) vinculada automaticamente em `drawInMTKView:` sempre que `[self.gpuTextures count] == 0`. Também adicionada guarda `if (!pickedURL || !pickedURL.path) return;` em `documentPicker:didPickDocumentsAtURLs:`.

4. **Compatibilidade Estrita de Headers no `iPhoneOS.sdk` (`AppleClang`):**
   * **Problema:** `src/bo1_diagnostics.cpp` incluía `<sys/sysctl.h>` no bloco `#if defined(__APPLE__)` sem utilizá-lo; `src/bo1_memory.cpp` utilizava `MAP_ANONYMOUS` diretamente.
   * **Correção:** Removido `#include <sys/sysctl.h>` de `src/bo1_diagnostics.cpp` (mantendo apenas `<mach/mach.h>` com `task_info`, `task_threads`, `thread_info`, `vm_deallocate`) e adicionado fallback `#ifndef MAP_ANONYMOUS / #define MAP_ANONYMOUS MAP_ANON` em `src/bo1_memory.cpp`.

5. **Garantia Explícita de `AppleClang` + `iPhoneOS.sdk` e Auditoria do `.app` no Codemagic:**
   * **Atualização em `codemagic.yaml`, `bo1z-ios/codemagic.yaml` e `scripts/package_ipa.sh`:**
     * Passo 1 verifica `xcrun --sdk iphoneos --show-sdk-path`, `xcrun --sdk iphoneos --find clang++`, `xcodebuild -version` e `plutil -lint bo1z-ios/ios_app/Info.plist`.
     * Passo 3 limpa `build-ios/`, passa explicitamente `CMAKE_C_COMPILER="$(xcrun --sdk iphoneos --find clang)"`, `CMAKE_CXX_COMPILER="$(xcrun --sdk iphoneos --find clang++)"`, `-DCMAKE_SYSTEM_NAME=iOS`, `-DCMAKE_OSX_ARCHITECTURES=arm64`, `-DCMAKE_OSX_DEPLOYMENT_TARGET=15.0`, `-DCMAKE_OSX_SYSROOT="$IPHONEOS_SDK"`, compila `bo1z_engine` e `bo1z_runtime_poc` e audita `LC_BUILD_VERSION` com `xcrun otool -l`.
     * Passo 5 e `package_ipa.sh` executam `audit_app_bundle()` sobre `BO1ZombiesiOS.app`: validam `Mach-O 64-bit executable arm64`, `xcrun lipo -info`, `xcrun otool -l`, `xcrun otool -L` (frameworks Apple), `xcrun nm -gU` (presença de `BO1_Engine_Init`, `BO1_Engine_Shutdown`, `MetalRenderer_Init`, `BO1ViewController`, `SceneDelegate`, `AppDelegate`), ausência de binários `ELF`, integridade de `Info.plist` (`UIApplicationSceneManifest` -> `SceneDelegate`) e exportam `BO1ZombiesiOS.app.zip` além do `.ipa` e do log `binary_audit_iphoneos.log`.

---

## 3. Verificação de `Info.plist`, Bundle ID, Assinatura e Ciclo de Vida

* **Bundle Identifier:** `org.bo1port.zombies.ios` (`Info.plist` usa `$(PRODUCT_BUNDLE_IDENTIFIER)`, alinhado a `PRODUCT_BUNDLE_IDENTIFIER` em `project.pbxproj` e `BUNDLE_ID` em `codemagic.yaml`).
* **Deployment Target:** `IPHONEOS_DEPLOYMENT_TARGET = 15.0`, `MinimumOSVersion = 15.0`, `ARCHS = arm64`, `SDKROOT = iphoneos`.
* **UIKit Scene Lifecycle:** `UIApplicationSceneManifest` configurado com `UIApplicationSupportsMultipleScenes = false`, `UISceneConfigurationName = Default Configuration`, `UISceneDelegateClassName = SceneDelegate`, correspondendo a `AppDelegate.mm` e `SceneDelegate.mm` (`s_sharedRootViewController` único, prevenção contra dupla inicialização).
* **Frameworks Apple vinculados no target `BO1ZombiesiOS`:**
  * `UIKit.framework`, `Metal.framework`, `MetalKit.framework`, `QuartzCore.framework`, `Foundation.framework`, `GameController.framework`, `UniformTypeIdentifiers.framework`, `AVFoundation.framework`, `AudioToolbox.framework` + `libbo1z_engine.a` (`-ObjC -lc++`).
* **Assinatura:** Suporte automático no Codemagic a certificado/perfil (`CM_CERTIFICATE` + `CM_PROVISIONING_PROFILE` ou `APP_STORE_CONNECT_*`) com fallback controlado para `BO1ZombiesiOS-unsigned-sideload.ipa` + `BO1ZombiesiOS.app.zip` (`ALLOW_UNSIGNED_FALLBACK=1`) para assinatura via Xcode/Sideloadly/AltStore/SideStore quando não houver credenciais Apple configuradas no CI.

---

## 4. Resultados das Verificações Executadas Localmente (Host Linux + QEMU AArch64)

| Verificação | Resultado | Escopo / Observação |
| :--- | :---: | :--- |
| Validação XML/Plist (`Info.plist` + `.xcscheme`) & YAML (`codemagic.yaml`) | **PASS** | `plistlib`, `xml.etree.ElementTree`, `yaml.safe_load` sem erros |
| Sintaxe Bash (`bash -n scripts/package_ipa.sh`) | **PASS** | Sem erros de sintaxe |
| Clang 14 `-std=c++20 -Wall -Wextra -Werror=return-type` (24 fontes do motor) | **PASS** | 0 erros e 0 avisos |
| CMake Release (`build/`) — 14 testes + 3 runtimes (inclui `test_ios_engine_integration`) | **PASS** | Init/Shutdown idempotente, reentrância, Hunk 128 MB, Metal3, IWff/TAff |
| Compilação ARM64 + Binário Mach-O `bo1z_macho_ios_arm64` (`build_arm64_ios.sh` + `audit_ios_binaries.sh`) | **PASS** | `Mach-O 64-bit executable arm64`, `Platform: ios (15.0 / SDK 16.0)` |
| Suíte completa ARM64 via `qemu-aarch64` (`run_arm64_tests.sh`) | **PASS** | 14 testes unitários + `phase7`, `phase8`, `phase9` |
| Compilação do projeto Android (`compile_applet`) | **PASS** | Projeto Android preservado intacto |

---

## 5. Arquivos Modificados / Criados na Fase 15

* `bo1z-ios/ios_app/BO1ViewController.mm` (textura Metal 1x1 de fallback `fallbackWhiteTexture` e guarda de `pickedURL.path`)
* `bo1z-ios/src/bo1_diagnostics.cpp` (remoção de `<sys/sysctl.h>` desnecessário para iPhoneOS)
* `bo1z-ios/src/bo1_memory.cpp` (guarda `MAP_ANONYMOUS` -> `MAP_ANON` para Darwin/iOS)
* `bo1z-ios/src/xcode_gen.cpp` (atualização de `SHPHASE1`, `LIBRARY_SEARCH_PATHS`, `OTHER_LDFLAGS` e `ENABLE_USER_SCRIPT_SANDBOXING = NO`)
* `bo1z-ios/BO1ZombiesiOS.xcodeproj/project.pbxproj` (regenerado via `XcodeGen_GenerateProject()`)
* `bo1z-ios/scripts/package_ipa.sh` (validação rígida de `build-ios/libbo1z_engine.a`, auditoria `otool`/`lipo`/`nm`/`file` do `.app`, exportação de `BO1ZombiesiOS.app.zip`)
* `codemagic.yaml` e `bo1z-ios/codemagic.yaml` (seleção explícita de AppleClang + `iphoneos` SDK, auditoria `LC_BUILD_VERSION`, coleta de `.app.zip`, `.ipa` e logs)
* `bo1z-ios/FASE15_RELATORIO_TECNICO.md` (este relatório)

---

## 6. Limitações e Pendências Reais para Execução no `mac_mini_m2`

1. **`BO1ZombiesiOS.app` ainda não foi compilado fisicamente aqui:** requer executar o workflow `bo1z-ios-arm64-release-ipa` no Codemagic (`mac_mini_m2`) para compilar os 4 arquivos `.mm` (`main.mm`, `AppDelegate.mm`, `BO1ViewController.mm`, `SceneDelegate.mm`) contra `UIKit`/`MetalKit`/`AVFoundation` reais e produzir `BO1ZombiesiOS.app` + IPA + `xcodebuild_release_arm64.log` + `binary_audit_iphoneos.log`.
2. **Teste físico no iPhone 14 Pro:** após o build no `mac_mini_m2`, é necessária assinatura válida (Team/Provisioning Profile ou sideload local) para instalar no aparelho e validar renderização Metal 120Hz, áudio `AVAudioEngine` e ciclo de vida UIKit em dispositivo real.
