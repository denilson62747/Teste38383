# FASE 15.1 — Relatório Técnico: Ferramentas de Build, SDK iPhoneOS e Validação de `Info.plist`

## 1. Status Oficial da Fase

* **Status neste ambiente (container Linux `x86_64`):** **NÃO CONCLUÍDA — BLOQUEADA POR AUSÊNCIA DO RUNNER `mac_mini_m2` E DO SDK `iPhoneOS`**.
* Conforme a regra da Fase 15.1 (*"Não declarar a fase concluída se o SDK iPhoneOS não for encontrado ou se o bundle não puder ser validado"*), esta fase **permanece pendente de execução no runner `mac_mini_m2` do Codemagic**, pois este host não possui macOS, Xcode, `AppleClang` Darwin, `iPhoneOS.sdk` nem acesso direto à API/CLI do Codemagic ou a um repositório Git remoto conectado.

---

## 2. Auditoria Real do Ambiente Atual (Linux `x86_64`)

Execução real de `./bo1z-ios/scripts/validate_ios_env.sh` neste host retornou **código de saída `2`** com o seguinte diagnóstico:

| Componente | Estado neste Host | Caminho / Versão Observada |
| :--- | :---: | :--- |
| Sistema Operacional | `Linux x86_64` | `Linux localhost 4.19.0-gvisor #1 x86_64 GNU/Linux` (sem macOS) |
| `xcodebuild` | **AUSENTE** | Não existe em Linux |
| `xcrun` | **AUSENTE** | Não existe em Linux |
| `codesign` | **AUSENTE** | Não existe em Linux |
| `lipo` | **AUSENTE** | Não existe em Linux (`llvm-lipo` não substitui `lipo`/`codesign` Darwin) |
| `plutil` | **AUSENTE** | Não existe em Linux (validado localmente via Python `plistlib`) |
| `AppleClang` (`iphoneos`) | **AUSENTE** | Presente apenas `Debian clang version 14.0.6` (`/usr/bin/clang`) para Linux |
| `SDK iPhoneOS` | **AUSENTE** | Busca por `*iPhoneOS*` no filesystem retornou vazio |
| `CMake` | **PRESENTE** | `/usr/bin/cmake` — `cmake version 3.25.1` |
| `Make` | **PRESENTE** | `/usr/bin/make` — `GNU Make 4.3` |
| `Ninja` | **AUSENTE** | Instalável apenas no `mac_mini_m2` (`brew install ninja`, se ausente) |
| CLI Codemagic (`codemagic-cli-tools`, `gh`) | **AUSENTE** | Sem repositório `.git` local e sem credenciais Codemagic para disparar build remoto |

---

## 3. Preparação Implementada para Execução Real no `mac_mini_m2`

Para garantir que a Etapa 1 do workflow `bo1z-ios-arm64-release-ipa` execute todas as verificações exigidas na Fase 15.1 sem falsos positivos:

### 3.1. Script Dedicado de Validação (`bo1z-ios/scripts/validate_ios_env.sh`)
Integrado na Etapa 1 de `codemagic.yaml` e `bo1z-ios/codemagic.yaml` (salvando log completo em `env_validation_fase15_1.log`):
1. **Ferramentas de Construção:** Instala via Homebrew apenas `cmake` ou `ninja` se estiverem ausentes em `Darwin`; exige `xcodebuild`, `xcrun`, `codesign`, `lipo`, `cmake`, `ninja`, `make` e `plutil`, registra `xcode-select -p` + `xcodebuild -version`, localiza `clang`/`clang++` via `xcrun --sdk iphoneos --find` e verifica explicitamente a assinatura `"Apple clang"`.
2. **SDK `iPhoneOS` e Plataforma Real:** Valida `xcrun --sdk iphoneos --show-sdk-path`, `xcrun --sdk iphoneos --show-sdk-version >= 15.0`, e compila um módulo de sonda C++ real com `-arch arm64 -isysroot "$IPHONEOS_SDK_PATH" -mios-version-min=15.0` verificando `#if !TARGET_OS_IPHONE || TARGET_OS_SIMULATOR || TARGET_OS_OSX` + `xcrun otool -l` (`LC_BUILD_VERSION`).
3. **`Info.plist`:** Executa `plutil -lint` e extrai `CFBundleExecutable`, `CFBundleIdentifier`, `CFBundlePackageType`, `CFBundleShortVersionString`, `CFBundleVersion`, `MinimumOSVersion`, `UISceneDelegateClassName` e `UISupportedInterfaceOrientations`.
4. **Assinatura:** Inspeciona `~/Library/MobileDevice/Provisioning Profiles/*.mobileprovision` e `security find-identity -v -p codesigning` sem criar certificados fictícios.

### 3.2. Auditoria do `bo1z-ios/ios_app/Info.plist`
Validado localmente com Python `plistlib` (`PLIST_AND_YAML_VERIFIED`):

| Chave | Valor Configurado | Resolução Xcode / Observação |
| :--- | :--- | :--- |
| `CFBundleIdentifier` | `$(PRODUCT_BUNDLE_IDENTIFIER)` | Resolve para `org.bo1port.zombies.ios` (`project.pbxproj`) |
| `CFBundleExecutable` | `$(EXECUTABLE_NAME)` | Resolve para `BO1ZombiesiOS` |
| `CFBundlePackageType` | `APPL` | Confirmado `APPL` |
| `CFBundleShortVersionString` / `CFBundleVersion` | `1.0.0` / `1` | Válido |
| `MinimumOSVersion` / `LSRequiresIPhoneOS` | `15.0` / `true` | Alinhado a `IPHONEOS_DEPLOYMENT_TARGET = 15.0` |
| `UISupportedInterfaceOrientations` | `LandscapeLeft`, `LandscapeRight` | Landscape exclusivo para HUD/controles |
| `UISupportedInterfaceOrientations~ipad` + `UIRequiresFullScreen` | `LandscapeLeft`, `LandscapeRight` + `true` | Adicionado na Fase 15.1 para coerência com `TARGETED_DEVICE_FAMILY = "1,2"` |
| `UIApplicationSceneManifest` | `SceneDelegate` (`Default Configuration`) | Compatível com iOS 15+–27+ (`UIScene` lifecycle) |
| Áudio & Privacidade | `NSLocalNetworkUsageDescription`, `UIFileSharingEnabled=true`, `LSSupportsOpeningDocumentsInPlace=true` | `BO1ViewController.mm` usa `AVAudioSessionCategoryPlayback` (apenas saída de áudio, sem captura de microfone — portanto `NSMicrophoneUsageDescription` não é necessário) |

### 3.3. Rigor na Verificação de Assinatura (`bo1z-ios/scripts/package_ipa.sh`)
* Quando há certificado e provisioning profile válidos (`USE_SIGNED_BUILD=1`), `package_ipa.sh` agora executa `codesign --verify --deep --strict --verbose=2 "$APP_BUNDLE"` (sem `|| true`), falhando o build se a assinatura estiver inválida.
* Não são gerados certificados autoassinados ou fictícios. Quando não há credenciais Apple no Codemagic (`CM_CERTIFICATE` / `APP_STORE_CONNECT_*`), o script registra explicitamente a ausência de assinatura e gera o pacote sideload sem simular assinatura válida.

---

## 4. Validações Locais Executadas Após as Alterações

| Verificação | Resultado | Observação |
| :--- | :---: | :--- |
| `./bo1z-ios/scripts/validate_ios_env.sh` | **EXIT CODE 2 (Esperado)** | Falhou exatamente pela ausência das 6 ferramentas Apple em Linux (`xcodebuild`, `xcrun`, `codesign`, `lipo`, `ninja`, `plutil`) |
| `bash -n scripts/validate_ios_env.sh scripts/package_ipa.sh` | **PASS** | Sintaxe válida |
| Validação `Info.plist` (`plistlib`) & `codemagic.yaml` (`yaml.safe_load`) | **PASS** | Estrutura e chaves obrigatórias confirmadas |
| `./bo1z-ios/build/test_ios_engine_integration` | **PASS** | Init/Shutdown idempotente, Metal3 `2556x1179`, Hunk e reentrância OK |
| Compilação do projeto Android (`compile_applet`) | **PASS** | Projeto Android preservado intacto |

---

## 5. Arquivos Modificados / Criados na Fase 15.1

* `bo1z-ios/scripts/validate_ios_env.sh` (novo script de validação de ferramentas, SDK `iPhoneOS`, `Info.plist` e assinatura para `mac_mini_m2`)
* `bo1z-ios/ios_app/Info.plist` (adição de `UISupportedInterfaceOrientations~ipad` e `UIRequiresFullScreen = true` para compatibilidade com `TARGETED_DEVICE_FAMILY = "1,2"`)
* `bo1z-ios/scripts/package_ipa.sh` (verificação estrita `codesign --verify --deep --strict --verbose=2` em builds assinados)
* `codemagic.yaml` e `bo1z-ios/codemagic.yaml` (integração de `validate_ios_env.sh` na Etapa 1 e coleta de `env_validation_fase15_1.log` e `FASE15_1_RELATORIO_TECNICO.md`)
* `bo1z-ios/FASE15_1_RELATORIO_TECNICO.md` (este relatório)

---

## 6. Bloqueios Restantes para Concluir a Fase 15.1

1. **Disparar o workflow `bo1z-ios-arm64-release-ipa` no Codemagic (`mac_mini_m2`):** necessário para obter as versões reais de Xcode, `AppleClang`, `SDK iPhoneOS` (`iphoneos`), saída da sonda `arm64-apple-ios15.0`, status real do Keychain/Provisioning Profiles, geração de `BO1ZombiesiOS.app` + `.ipa` e logs (`env_validation_fase15_1.log`, `cmake_ios_arm64.log`, `xcodebuild_release_arm64.log`, `binary_audit_iphoneos.log`).
2. **Fornecimento de credenciais Apple (opcional para build assinado):** configurar `CM_CERTIFICATE` + `CM_PROVISIONING_PROFILE` (ou `APP_STORE_CONNECT_*`) no Codemagic caso deseje gerar IPA assinado na etapa 4/5.
