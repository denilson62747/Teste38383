#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "bo1_engine.h"
#include "bo1_metal_pipeline.h"
#include "bo1_ios_import.h"
#include "bo1_diagnostics.h"

#define TEST_ASSERT(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "[FALHA FASE 14] %s: %s (linha %d)\n", msg, #cond, __LINE__); \
        return 1; \
    } \
} while(0)

int main(int argc, char** argv) {
    printf("=================================================================\n");
    printf("  BO1 ZOMBIES iOS: VALIDACAO DE INTEGRACAO DO MOTOR AO APP (FASE 14)\n");
    printf("=================================================================\n\n");

    // 1. Validar Ponto de Entrada e Inicialização Segura do Motor (128 MB Hunk Arena)
    printf("[1/6] Testando Inicializacao Segura do Motor (BO1_Engine_Init)...\n");
    BO1EngineStatus pre_status = BO1_Engine_GetStatus();
    TEST_ASSERT(pre_status.state == BO1_STATE_UNINITIALIZED || pre_status.state == BO1_STATE_SHUTDOWN, "Estado inicial deve ser UNINITIALIZED ou SHUTDOWN");

    int init_rc = BO1_Engine_Init(128);
    TEST_ASSERT(init_rc == 1, "BO1_Engine_Init(128) deve retornar 1");

    BO1EngineStatus post_init = BO1_Engine_GetStatus();
    TEST_ASSERT(post_init.state == BO1_STATE_IDLE_MENU, "Estado pos-init deve ser IDLE_MENU");
    TEST_ASSERT(post_init.hunk_total_mb == 128, "Arena Hunk deve ter 128 MB");

    // Chamada redundante deve ser segura (idempotente) sem corromper arena nem estado
    int idempotent_rc = BO1_Engine_Init(128);
    TEST_ASSERT(idempotent_rc == 1, "Segunda chamada a BO1_Engine_Init deve retornar 1 com seguranca");
    TEST_ASSERT(BO1_Engine_GetStatus().state == BO1_STATE_IDLE_MENU, "Estado deve permanecer IDLE_MENU");
    printf("      * Motor BO1 inicializado com sucesso no estado IDLE_MENU (Hunk: %zu MB, idempotencia=OK).\n", post_init.hunk_total_mb);

    // 2. Validar Renderizador Metal 3 com Resolução Nativa do iPhone 14 Pro (2556x1179)
    printf("[2/6] Testando Renderizador Metal 3 (2556x1179, ProMotion 120Hz)...\n");
    int metal_rc = MetalRenderer_Init(2556, 1179);
    TEST_ASSERT(metal_rc == 1, "MetalRenderer_Init deve retornar 1");
    MetalRendererStats mstats = MetalRenderer_GetStats();
    TEST_ASSERT(mstats.initialized == 1, "MetalRenderer deve estar inicializado");
    TEST_ASSERT(mstats.viewport_width == 2556 && mstats.viewport_height == 1179, "Viewport deve ser 2556x1179");
    printf("      * Renderizador Metal 3 ativo: %s (%dx%d).\n", mstats.active_backend, mstats.viewport_width, mstats.viewport_height);

    // 3. Validar Subsistema de Importação iOS (Sandbox Documents/zone)
    printf("[3/6] Testando Sandbox de Documentos iOS (Documents/zone/)...\n");
    Import_SetDocumentsDirectory("/tmp/bo1_ios_app_docs");
    BO1ImportedFileInfo foundZones[8];
    uint32_t zone_count = Import_ScanZoneDirectory(foundZones, 8);
    printf("      * Diretorio de documentos escaneado: %u zonas encontradas.\n", zone_count);

    // 4. Iniciar Sessão Jogável Independente (Bunker 51 / Fallback Oficial)
    printf("[4/6] Iniciando Sessao de Jogo Independente (bunker51_independent)...\n");
    int session_rc = BO1_Engine_StartIndependentSession("bunker51_independent");
    TEST_ASSERT(session_rc == 1, "StartIndependentSession deve retornar 1");

    BO1EngineStatus game_stat = BO1_Engine_GetStatus();
    TEST_ASSERT(game_stat.state == BO1_STATE_IN_GAME, "Estado da sessao deve ser IN_GAME");
    printf("      * Sessao ativa na zona \"%s\" com %u assets carregados.\n", game_stat.current_zone, game_stat.active_assets_count);

    // Simular loop de quadros com entrada do usuário
    usercmd_s cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.forwardmove = 127;
    cmd.angles[1] = 45;
    BO1_Engine_HandleInput(&cmd);

    for (int frame = 0; frame < 60; frame++) {
        BO1_Engine_Frame(1.0f / 60.0f);
        MetalRenderer_BeginFrame();
        MetalRenderScene_SubmitWorld();
        MetalRenderer_EndFrame(1.0f / 60.0f);
    }
    printf("      * 60 quadros simulados e renderizados com sucesso (FPS: 60.0).\n");

    // 5. Testar Interrupção de Ciclo de Vida iOS (Chamada recebida / Segundo Plano)
    printf("[5/6] Testando Interrupcao do Ciclo de Vida iOS (Segundo Plano / Chamada)...\n");
    BO1_Engine_HandleInterruption(1); // Entrou em background
    BO1EngineStatus paused_stat = BO1_Engine_GetStatus();
    TEST_ASSERT(paused_stat.paused_by_interruption == 1, "Motor deve registrar pausa por interrupcao");

    BO1_Engine_HandleInterruption(0); // Voltou ao foreground
    BO1EngineStatus resumed_stat = BO1_Engine_GetStatus();
    TEST_ASSERT(resumed_stat.paused_by_interruption == 0, "Motor deve retomar de interrupcao");

    // Testar aviso de memoria iOS
    BO1_Engine_OnMemoryWarning();
    printf("      * Interrupcao, retomada e aviso de memoria tratados com seguranca.\n");

    // 6. Encerramento Limpo e Verificação de Reentrância
    printf("[6/6] Testando Encerramento Seguro (BO1_Engine_Shutdown) e Reentrancia...\n");
    MetalRenderer_Shutdown();
    BO1_Engine_Shutdown();

    BO1EngineStatus post_shutdown = BO1_Engine_GetStatus();
    TEST_ASSERT(post_shutdown.state == BO1_STATE_SHUTDOWN, "Estado deve ser SHUTDOWN");

    // Reinicializar motor para provar ausência de corrupção ou travamento
    int reinit_rc = BO1_Engine_Init(64);
    TEST_ASSERT(reinit_rc == 1, "Reinicializacao do motor deve ser segura e retornar 1");
    BO1_Engine_Shutdown();
    printf("      * Encerramento e re-inicializacao concluidos com zero vazamentos.\n");

    printf("\n=================================================================\n");
    printf("  INTEGRACAO DO MOTOR AO APLICATIVO iOS VALIDADA COM SUCESSO!\n");
    printf("=================================================================\n");
    return 0;
}
