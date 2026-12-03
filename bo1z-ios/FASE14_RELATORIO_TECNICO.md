# BO1 Zombies iOS — Relatório Técnico (Fase 14: Integração do Motor BO1 ao Aplicativo iOS)

## 1. Objetivo da Fase 14

Integrar de forma estrutural e segura o motor nativo **BO1Zombies** (`libbo1z_engine.a`, 24 unidades C++ incluindo Metal, áudio VFX, FastFiles IWff/TAff, entidades, zonas, armas e IA) ao aplicativo **BO1ZombiesiOS.app** no projeto Xcode (`BO1ZombiesiOS.xcodeproj`), garantindo:
- Arquitetura `arm64` e SDK `iphoneos` (`IPHONEOS_DEPLOYMENT_TARGET = 15.0`).
- Ponto de entrada nativo Mach-O (`ios_app/main.mm` -> `AppDelegate` -> `SceneDelegate` -> `BO1ViewController`).
- Vinculação formal da biblioteca estática `libbo1z_engine.a` ao target principal sem incluir nenhum executável ELF Linux no bundle `.app`.
- Inicialização idempotente e encerramento seguro do motor e do pipeline Metal no ciclo de vida iOS.
- Zero símbolos internos não resolvidos e frameworks Apple devidamente vinculados.

---

## 2. Inspeção e Integração no Projeto Xcode (`BO1ZombiesiOS.xcodeproj`)

### 2.1 Alterações no Gerador Xcode (`src/xcode_gen.cpp` & `BO1ZombiesiOS.xcodeproj/project.pbxproj`)
1. **Separação clara entre App Sources e Engine Library:**
   - O target principal `BO1ZombiesiOS` compila as fontes nativas Objective-C++ (`main.mm`, `AppDelegate.mm`, `SceneDelegate.mm`, `BO1ViewController.mm`).
   - Os 19 arquivos fonte C++ do motor e seus cabeçalhos permanecem organizados no grupo `EngineSources`, enquanto a vinculação executável consome diretamente `libbo1z_engine.a` (`LIB0001 / BLIB001`) na fase `PBXFrameworksBuildPhase`.
2. **Fase de Build Pre-Link (`PBXShellScriptBuildPhase` — `Verify & Build libbo1z_engine.a`):**
   - Caso `build-ios/libbo1z_engine.a` ainda não exista ao compilar pelo Xcode diretamente, o script invoca o CMake com `-DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_SYSROOT=$(xcrun --sdk iphoneos --show-sdk-path)` antes da ligação do executável Mach-O.
3. **Configurações de Linkagem e Arquitetura (`Debug` e `Release`):**
   - `ARCHS = arm64`
   - `SDKROOT = iphoneos`
   - `IPHONEOS_DEPLOYMENT_TARGET = 15.0`
   - `CLANG_CXX_LANGUAGE_STANDARD = "c++20"`
   - `HEADER_SEARCH_PATHS`: `$(SRCROOT)/include`, `$(SRCROOT)/ios_app`, `$(SRCROOT)/metal_angle`
   - `LIBRARY_SEARCH_PATHS`: `$(inherited)`, `$(SRCROOT)/build-ios`, `$(SRCROOT)/build_arm64`, `$(SRCROOT)/build`
   - `OTHER_LDFLAGS`: `$(inherited)`, `-ObjC`, `-lc++`, `-lbo1z_engine`

### 2.2 Frameworks Apple Vinculados no Target `BO1ZombiesiOS`
* `UIKit.framework`
* `Metal.framework`
* `MetalKit.framework`
* `QuartzCore.framework`
* `Foundation.framework`
* `GameController.framework`
* `UniformTypeIdentifiers.framework`
* `AVFoundation.framework`
* `AudioToolbox.framework` (adicionado na Fase 14 para suporte completo ao subsistema de áudio)
* `libbo1z_engine.a` + `libc++`

---

## 3. Ciclo de Vida Seguro, Ponto de Entrada e Proteção contra Falhas

1. **Ponto de Entrada Nativo (`ios_app/main.mm` -> `AppDelegate.mm` -> `SceneDelegate.mm`):**
   - Mantida a arquitetura `UIApplicationSceneManifest` compatível com iOS 15+ até iOS 27 Beta, instanciando `UIWindow` e `BO1ViewController` uma única vez por cena.
2. **Inicialização Idempotente e Proteção de Estado (`src/bo1_engine.cpp`):**
   - `BO1_Engine_Init(size_t arena_size_mb)` passou a verificar se o motor já está ativo (`state != BO1_STATE_UNINITIALIZED && state != BO1_STATE_SHUTDOWN`), retornando `1` de forma idempotente sem limpar `s_status` nem realocar `G_InitEntities()` em chamadas redundantes.
   - `BO1_Engine_ExecuteCommand`, `BO1_Engine_Pause`, `BO1_Engine_Resume`, `BO1_Engine_HandleInterruption`, `BO1_Engine_OnMemoryWarning` e `BO1_Engine_HandleInput` agora verificam explicitamente se o motor está ativo antes de operar sobre subsistemas ou memória Hunk.
3. **Proteção no ViewController (`ios_app/BO1ViewController.mm`):**
   - Em `viewDidLoad`, falhas de inicialização em `BO1_Engine_Init(128)` ou `MetalRenderer_Init(...)` pausam a `MTKView` imediatamente e exibem diagnóstico claro no HUD, evitando dereferência de arena não inicializada.
   - Em `drawInMTKView:`, o callback aborta com segurança caso `BO1_Engine_GetStatus().state` esteja em `UNINITIALIZED` ou `SHUTDOWN`.
   - Em `dealloc` (e em `AppDelegate::applicationWillTerminate:`), a `MTKView` é pausada (`paused = YES; delegate = nil;`), o `AVAudioEngine` é parado, `MetalRenderer_Shutdown()` é chamado e `BO1_Engine_Shutdown()` libera todos os subsistemas e a arena Hunk via `munmap` de forma idempotente.

---

## 4. Auditoria de Símbolos, Formatos e Empacotamento (`scripts/package_ipa.sh`)

1. **Verificação de Símbolos App <-> Motor (`libbo1z_engine.a`):**
   - Todos os **35 símbolos** da API pública do motor chamados em `ios_app/` (`BO1_Engine_*`, `MetalRenderer_*`, `MetalRenderScene_SubmitWorld`, `Import_*`, `DB_GetLastFastFileStatus`, `Telemetry_SetThermalState`) foram confirmados como definidos em `libbo1z_engine.a` (**267 símbolos exportados no total**).
   - **0 símbolos internos não resolvidos** na auditoria `llvm-nm` de `libbo1z_engine.a`.
2. **Bloqueio de Binários ELF no Bundle iOS (`scripts/package_ipa.sh`):**
   - Adicionadas verificações explícitas tanto no fluxo assinado quanto no fluxo `unsigned-sideload`:
     - `otool -L` para auditoria das bibliotecas dinâmicas Apple vinculadas.
     - `find "$APP_BUNDLE" -type f -exec file {} + | grep -qi "ELF"` retornando erro fatal caso qualquer binário ELF Linux entre no pacote `.app`.
     - `nm -gU` validando a presença dos símbolos do motor (`BO1_Engine_Init`, `BO1_Engine_Shutdown`, `DB_ValidateFastFileHeader`, `Import_InspectFastFile`) dentro do executável final Mach-O ARM64 `BO1ZombiesiOS`.

---

## 5. Resultados das Validações Executadas

| Verificação | Resultado | Observações |
| :--- | :--- | :--- |
| Novo teste de integração `test_ios_engine_integration` (CMake Desktop & ARM64 QEMU) | **PASSOU (exit 0)** | Validou init idempotente, Metal 3 (2556x1179), `Documents/zone/`, 60 quadros, interrupção iOS, `OnMemoryWarning`, `BO1_Engine_Shutdown()` e reinicialização limpa. |
| Auditoria de estabilidade e geração do `.xcodeproj` (`test_ios_stability_audit`) | **PASSOU (exit 0)** | Gerou `BO1ZombiesiOS.xcodeproj` com 4 App Sources, 19 Engine Sources, 9 Frameworks Apple e `libbo1z_engine.a`. |
| Build estático ARM64 + Executável Mach-O iPhoneOS (`./bo1z-ios/scripts/build_arm64_ios.sh`) | **PASSOU (exit 0)** | `libbo1z_engine.a` (24 unidades, incluindo `demo_world`, `gameplay_fps`, `polishing_optimization`, `metal_scene_poc`) + `bo1z_macho_ios_arm64` (`Mach-O 64-bit arm64 executable`, `Platform: ios`, `Version: 15.0`). |
| Auditoria de símbolos `llvm-nm` (`libbo1z_engine.a`) | **PASSOU (exit 0)** | 35/35 símbolos chamados por `ios_app/` resolvidos; 0 símbolos internos pendentes. |
| Suíte completa AArch64 via QEMU (`./bo1z-ios/scripts/run_arm64_tests.sh`) | **PASSOU (exit 0)** | Todos os **14 testes unitários e 3 runtimes** executados e aprovados em ARM64. |
| Validação YAML (`codemagic.yaml` e `bo1z-ios/codemagic.yaml`) | **PASSOU (exit 0)** | Sintaxe válida no parser PyYAML. |
| Projeto Android (`compile_applet`) | **PASSOU (Build succeeded)** | Projeto Android 100% preservado e compilando sem alterações. |
| Compilação de `BO1ZombiesiOS.app` / `.ipa` completo (`xcodebuild`) | **BLOQUEADA NESTE HOST LINUX** | Este container executa Linux x86_64 e não possui `xcodebuild`, compilador Objective-C++ da Apple ou `iPhoneOS.sdk`. |

---

## 6. Bloqueios e Status Real (Sem Declaração Prematura)

* **Bloqueio de Host (macOS/Xcode):** Embora `libbo1z_engine.a` (ARM64), o executável nativo freestanding `bo1z_macho_ios_arm64` (Mach-O ARM64 iPhoneOS) e todos os 14 testes + 3 runtimes de integração tenham sido compilados e aprovados localmente, a compilação do bundle gráfico final **`BO1ZombiesiOS.app`** (que liga os arquivos `.mm` UIKit/MetalKit ao `libbo1z_engine.a` via `AppleClang` + `iPhoneOS.sdk`) só pode ser executada no runner `mac_mini_m2` do Codemagic (ou em um Mac com Xcode).
* **Sem declaração prematura de funcionamento em aparelho:** A compilação e os testes de integração confirmam a integridade da vinculação e do ciclo de vida do motor, mas o funcionamento visual/interativo completo do `BO1ZombiesiOS.app` no iPhone 14 Pro depende da execução do workflow `bo1z-ios-arm64-release-ipa` no Codemagic e teste real no dispositivo.

---

## 7. Arquivos Criados / Modificados na Fase 14

1. **`bo1z-ios/src/xcode_gen.cpp`** e **`bo1z-ios/BO1ZombiesiOS.xcodeproj/project.pbxproj`**: Vinculação formal de `libbo1z_engine.a`, adição de `AudioToolbox.framework`, `LIBRARY_SEARCH_PATHS`, `OTHER_LDFLAGS` e fase pré-link CMake iOS.
2. **`bo1z-ios/src/bo1_engine.cpp`**: Inicialização idempotente (`BO1_Engine_Init`) e proteção de estado em chamadas pós-shutdown.
3. **`bo1z-ios/ios_app/BO1ViewController.mm`**: Verificação de erro no `viewDidLoad`, guarda de estado em `drawInMTKView:` e limpeza segura de `MTKView` / `AVAudioEngine` / `BO1_Engine_Shutdown` em `dealloc`.
4. **`bo1z-ios/tests/test_ios_engine_integration.cpp`** e **`bo1z-ios/CMakeLists.txt`**: Novo teste automatizado de integração do motor com o ciclo de vida iOS.
5. **`bo1z-ios/scripts/package_ipa.sh`**, **`bo1z-ios/scripts/build_arm64_ios.sh`**, **`bo1z-ios/scripts/run_arm64_tests.sh`**, **`bo1z-ios/codemagic.yaml`**, **`codemagic.yaml`**: Auditoria `otool -L`, bloqueio contra binários ELF no `.app`, sincronização de objetos da engine e inclusão do novo teste/relatório no Codemagic.
6. **`bo1z-ios/FASE14_RELATORIO_TECNICO.md`**: Este relatório técnico.
