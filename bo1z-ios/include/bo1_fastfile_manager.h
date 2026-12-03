#pragma once

#include "bo1_fastfile.h"
#include <stdint.h>
#include <stddef.h>

// ============================================================================
// BO1 Zombies iOS — FastFile Manager (Analise em Lote Segura, 1 Arquivo por Vez)
// ============================================================================

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char filename[128];
    char filepath[512];
    uint64_t file_size;

    // Classificacao automatica: FastFile vs IWD vs Ignorado
    int is_fastfile;
    int is_iwd;
    FastFileVariant variant;
    uint32_t magic;
    char magic_str[16];
    uint32_t version;

    // Etapas da validacao (reconhecer cabecalho NAO torna o arquivo valido)
    int header_recognized;
    int decompression_ok;
    int structure_valid;
    int overall_valid;

    // Contadores e metadados do container
    uint32_t declared_assets;
    uint32_t registered_assets;
    uint32_t script_string_count;
    uint32_t depend_count;
    uint32_t compressed_size;
    uint32_t uncompressed_size;
    uint32_t xfile_size;
    uint32_t expected_crc32;
    uint32_t computed_crc32;
    int is_compressed;
    int is_encrypted_or_signed;

    // Diagnostico tecnico de erro (codigo especifico + funcao responsavel)
    FFValidationStatus error_code;
    char header_status_label[64];
    char decompression_status_label[64];
    char structure_status_label[64];
    char error_description[256];
    char error_function[64];
} BO1FastFileAnalysisEntry;

typedef struct {
    char folder_name[256];
    uint32_t total_files;
    uint32_t processed_files;
    uint32_t fastfile_count;
    uint32_t iwd_count;
    uint32_t unrecognized_count;
    uint32_t valid_count;
    uint32_t error_count;
    BO1FastFileAnalysisEntry* entries;
    uint32_t capacity;
} BO1FastFileManagerReport;

typedef void (*FFMProgressCallback)(uint32_t processed, uint32_t total,
                                    const BO1FastFileAnalysisEntry* latest_entry,
                                    void* user_data);

void FFM_ReportInit(BO1FastFileManagerReport* report, const char* folder_name);
void FFM_ReportReset(BO1FastFileManagerReport* report, const char* folder_name);
void FFM_ReportFree(BO1FastFileManagerReport* report);
int  FFM_ReportAppendEntry(BO1FastFileManagerReport* report, const BO1FastFileAnalysisEntry* entry);

const char* FFM_ErrorCodeName(FFValidationStatus status);

// Analisa exclusivamente 1 arquivo por vez em modo somente leitura, sem modificar
// o arquivo original e liberando os buffers temporarios antes de retornar.
int  FFM_AnalyzeSingleFile(const char* filepath, const char* display_name, BO1FastFileAnalysisEntry* out_entry);

// Executa analise sequencial (1 arquivo por vez) com callback de progresso geral.
uint32_t FFM_AnalyzeFileListSequential(const char* const* filepaths,
                                       const char* const* display_names,
                                       uint32_t file_count,
                                       BO1FastFileManagerReport* out_report,
                                       FFMProgressCallback progress_cb,
                                       void* user_data);

// Exportacao de relatorio completo em TXT ou JSON
char* FFM_ExportReportTXTAlloc(const BO1FastFileManagerReport* report);
char* FFM_ExportReportJSONAlloc(const BO1FastFileManagerReport* report);
int   FFM_WriteReportTXTToFile(const BO1FastFileManagerReport* report, const char* output_path);
int   FFM_WriteReportJSONToFile(const BO1FastFileManagerReport* report, const char* output_path);
void  FFM_FreeExportedString(char* str);

#ifdef __cplusplus
}
#endif
