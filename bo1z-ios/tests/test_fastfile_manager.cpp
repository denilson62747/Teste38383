#include "bo1_fastfile_manager.h"
#include "bo1_fastfile.h"
#include "bo1_zlib.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void WriteBytes(const char* path, const void* data, size_t len) {
    FILE* f = fopen(path, "wb");
    assert(f != nullptr);
    if (len > 0) {
        assert(fwrite(data, 1, len, f) == len);
    }
    fclose(f);
}

static uint32_t ComputeFileBytesCRC32(const char* path) {
    FILE* f = fopen(path, "rb");
    assert(f != nullptr);
    assert(fseek(f, 0, SEEK_END) == 0);
    long sz = ftell(f);
    assert(sz >= 0);
    rewind(f);
    uint8_t* buf = sz > 0 ? (uint8_t*)malloc((size_t)sz) : nullptr;
    if (sz > 0) {
        assert(buf != nullptr);
        assert(fread(buf, 1, (size_t)sz, f) == (size_t)sz);
    }
    fclose(f);
    uint32_t crc = buf ? BO1_CRC32(buf, (size_t)sz) : 0u;
    free(buf);
    return crc;
}

typedef struct {
    uint32_t calls;
    uint32_t last_processed;
    uint32_t last_total;
} ProgressTracker;

static void OnProgress(uint32_t processed, uint32_t total,
                       const BO1FastFileAnalysisEntry* latest_entry,
                       void* user_data) {
    ProgressTracker* tr = (ProgressTracker*)user_data;
    assert(tr != nullptr);
    assert(latest_entry != nullptr);
    assert(processed == tr->calls + 1u);
    assert(processed <= total);
    tr->calls++;
    tr->last_processed = processed;
    tr->last_total = total;
}

int main(void) {
    printf("=== TESTE FASTFILE MANAGER (ANALISE SEQUENCIAL, ERROS 5/6/7 E EXPORTACAO) ===\n");

    const char* p_unrec         = "/tmp/ffm_test_notes.txt";
    const char* p_err5_trunc    = "/tmp/ffm_test_err5_taff_trunc.ff";
    const char* p_err5_payload  = "/tmp/ffm_test_err5_taff_payload_ovf.ff";
    const char* p_err5_iwff_xf  = "/tmp/ffm_test_err5_iwff_xfile_ovf.ff";
    const char* p_err5_iwff_tbl = "/tmp/ffm_test_err5_iwff_table_ovf.ff";
    const char* p_err6_crc      = "/tmp/ffm_test_err6_taff_crc.ff";
    const char* p_err7_taff_zl  = "/tmp/ffm_test_err7_taff_zlib.ff";
    const char* p_err7_iwff_zl  = "/tmp/ffm_test_err7_iwff_zlib.ff";
    const char* p_err10_pool    = "/tmp/ffm_test_err10_zero_reg.ff";
    const char* p_ok_taff       = "/tmp/ffm_test_ok_taff.ff";
    const char* p_ok_iwff       = "/tmp/ffm_test_ok_iwff.ff";

    const char* txt_out_path    = "/tmp/ffm_report_test.txt";
    const char* json_out_path   = "/tmp/ffm_report_test.json";

    // 1. Arquivo nao reconhecido (nao FastFile)
    const char* text_blob = "Readme / Arquivo texto comum que nao eh FastFile BO1.";
    WriteBytes(p_unrec, text_blob, strlen(text_blob));

    // 2. Erro 5 (TAff truncado no header)
    {
        FastFileHeader hdr = { FASTFILE_MAGIC, FASTFILE_VERSION, FF_FLAG_HAS_CRC32, 4, 1024, 2048 };
        WriteBytes(p_err5_trunc, &hdr, sizeof(hdr));
    }

    // 3. Erro 5 (TAff payload interno com psize estourando uncompressed_size)
    {
        uint8_t custom[4 + 4 + 64 + 4 + 8];
        memset(custom, 0, sizeof(custom));
        uint32_t cnt = 1;
        uint32_t atype = ASSET_TYPE_RAWFILE;
        uint32_t bad_psize = 99999u; // maior que o buffer descompactado real!
        memcpy(custom, &cnt, 4);
        memcpy(custom + 4, &atype, 4);
        memcpy(custom + 8, "scripts/overflow.gsc", 21);
        memcpy(custom + 72, &bad_psize, 4);
        memcpy(custom + 76, "DATA", 4);
        assert(DB_CreateSyntheticFastFileEx(p_err5_payload, "err5_payload", 1, custom, sizeof(custom)) == 1);
    }

    // 4. Erro 5 (IWffu100 com T5XFileHeader.size maior que o buffer descompactado)
    {
        uint8_t raw[96];
        memset(raw, 0, sizeof(raw));
        T5XFileHeader xf;
        memset(&xf, 0, sizeof(xf));
        xf.size = 50000u; // estouro proposital > raw_len - 40
        memcpy(raw, &xf, sizeof(xf));

        uint8_t comp[256];
        size_t comp_len = 0;
        assert(BO1_ZlibCompress(raw, sizeof(raw), comp, sizeof(comp), &comp_len) == 1);

        FILE* fp = fopen(p_err5_iwff_xf, "wb");
        assert(fp != nullptr);
        IWffFileHeader hdr;
        memcpy(hdr.magic, "IWffu100", 8u);
        hdr.version = FASTFILE_IWFF_VER_T5_RETAIL;
        fwrite(&hdr, sizeof(hdr), 1, fp);
        fwrite(comp, comp_len, 1, fp);
        fclose(fp);
    }

    // 5. Erro 5 (IWffu100 com XAssetList.assetCount estourando tabela de XAssets)
    {
        uint8_t raw[80];
        memset(raw, 0, sizeof(raw));
        T5XFileHeader xf;
        memset(&xf, 0, sizeof(xf));
        xf.size = (uint32_t)(sizeof(raw) - sizeof(T5XFileHeader));
        xf.blockSize[5] = xf.size;
        memcpy(raw, &xf, sizeof(xf));

        T5XAssetListHeader al;
        memset(&al, 0, sizeof(al));
        al.assetCount = 1000u; // 1000 * 8 = 8000 B > buffer disponivel
        al.assetsPtr = 0xFFFFFFFFu;
        memcpy(raw + sizeof(T5XFileHeader), &al, sizeof(al));

        uint8_t comp[256];
        size_t comp_len = 0;
        assert(BO1_ZlibCompress(raw, sizeof(raw), comp, sizeof(comp), &comp_len) == 1);

        FILE* fp = fopen(p_err5_iwff_tbl, "wb");
        assert(fp != nullptr);
        IWffFileHeader hdr;
        memcpy(hdr.magic, "IWffu100", 8u);
        hdr.version = FASTFILE_IWFF_VER_T5_RETAIL;
        fwrite(&hdr, sizeof(hdr), 1, fp);
        fwrite(comp, comp_len, 1, fp);
        fclose(fp);
    }

    // 6. FastFile TAff valido & IWffu100 valido
    assert(DB_CreateSyntheticFastFileEx(p_ok_taff, "zone_ok_taff", 1, nullptr, 0) == 1);
    assert(DB_CreateSyntheticIWffFastFile(p_ok_iwff, "zone_ok_iwff", 0, FASTFILE_IWFF_VER_T5_RETAIL) == 1);

    // 7. Erro 6 (TAff com CRC32 divergente apos adulteracao de byte)
    {
        FILE* f = fopen(p_ok_taff, "rb");
        assert(f != nullptr);
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        rewind(f);
        uint8_t* buf = (uint8_t*)malloc((size_t)sz);
        assert(buf != nullptr);
        assert(fread(buf, 1, (size_t)sz, f) == (size_t)sz);
        fclose(f);
        buf[sizeof(FastFileHeader) + 3] ^= 0xAA;
        WriteBytes(p_err6_crc, buf, (size_t)sz);
        free(buf);
    }

    // 8. Erro 7 (TAff com CRC32 valido sobre fluxo zlib propositalmente corrompido)
    {
        const uint8_t sample_raw[64] = { 1, 2, 3, 4, 5, 6, 7, 8 };
        uint8_t comp_buf[256];
        size_t comp_len = 0;
        assert(BO1_ZlibCompress(sample_raw, sizeof(sample_raw), comp_buf, sizeof(comp_buf), &comp_len) == 1);
        // Preserva header 0x78 0x9C mas corrompe dados deflate e recalcula CRC32 do container
        comp_buf[comp_len / 2] ^= 0xFF;
        comp_buf[comp_len - 1] ^= 0xFF;

        FastFileHeader hdr;
        hdr.magic = FASTFILE_MAGIC;
        hdr.version = FASTFILE_VERSION;
        hdr.flags = FF_FLAG_SYNTHETIC | FF_FLAG_HAS_CRC32 | FF_FLAG_ZLIB_COMPRESSED;
        hdr.asset_count = 1;
        hdr.compressed_size = (uint32_t)comp_len;
        hdr.uncompressed_size = sizeof(sample_raw);

        uint32_t crc = BO1_CRC32(comp_buf, comp_len);
        FILE* fp = fopen(p_err7_taff_zl, "wb");
        assert(fp != nullptr);
        fwrite(&hdr, sizeof(hdr), 1, fp);
        fwrite(comp_buf, comp_len, 1, fp);
        fwrite(&crc, sizeof(crc), 1, fp);
        fclose(fp);
    }

    // 9. Erro 7 (IWffu100 com cabecalho zlib 0x78 0x9C seguido de fluxo deflate invalido)
    {
        FILE* fp = fopen(p_err7_iwff_zl, "wb");
        assert(fp != nullptr);
        IWffFileHeader hdr;
        memcpy(hdr.magic, "IWffu100", 8u);
        hdr.version = FASTFILE_IWFF_VER_T5_RETAIL;
        const uint8_t broken_zlib[] = { 0x78, 0x9C, 0xFF, 0xFF, 0x00, 0x11, 0x22, 0x33, 0x44, 0x55 };
        fwrite(&hdr, sizeof(hdr), 1, fp);
        fwrite(broken_zlib, sizeof(broken_zlib), 1, fp);
        fclose(fp);
    }

    // 10. Erro 10 (IWffu100 com cabecalho/zlib/estrutura ok, mas 0 assets decodificaveis -> NAO marcado valido)
    {
        uint8_t raw_zone[160];
        memset(raw_zone, 0, sizeof(raw_zone));
        T5XFileHeader xf;
        memset(&xf, 0, sizeof(xf));
        T5XAssetListHeader al;
        memset(&al, 0, sizeof(al));
        al.assetCount = 2;
        al.assetsPtr = 0xFFFFFFFFu;
        size_t off = sizeof(T5XFileHeader);
        memcpy(raw_zone + off, &al, sizeof(al)); off += sizeof(al);
        uint32_t xmodel_type = 0x04u;
        uint32_t ptr_inline = 0xFFFFFFFFu;
        for (int k = 0; k < 2; k++) {
            memcpy(raw_zone + off, &xmodel_type, 4u); off += 4u;
            memcpy(raw_zone + off, &ptr_inline, 4u); off += 4u;
        }
        xf.size = (uint32_t)(off - sizeof(T5XFileHeader));
        xf.blockSize[5] = xf.size;
        memcpy(raw_zone, &xf, sizeof(xf));

        uint8_t comp[256];
        size_t comp_len = 0;
        assert(BO1_ZlibCompress(raw_zone, off, comp, sizeof(comp), &comp_len) == 1);

        FILE* fp = fopen(p_err10_pool, "wb");
        assert(fp != nullptr);
        IWffFileHeader hdr;
        memcpy(hdr.magic, "IWffu100", 8u);
        hdr.version = FASTFILE_IWFF_VER_T5_RETAIL;
        fwrite(&hdr, sizeof(hdr), 1, fp);
        fwrite(comp, comp_len, 1, fp);
        fclose(fp);
    }

    // Capturar CRC dos arquivos originais para provar que nao serao modificados
    const char* paths[] = {
        p_unrec,
        p_err5_trunc,
        p_err5_payload,
        p_err5_iwff_xf,
        p_err5_iwff_tbl,
        p_err6_crc,
        p_err7_taff_zl,
        p_err7_iwff_zl,
        p_err10_pool,
        p_ok_taff,
        p_ok_iwff
    };
    const char* names[] = {
        "notes.txt",
        "err5_taff_trunc.ff",
        "err5_taff_payload_ovf.ff",
        "err5_iwff_xfile_ovf.ff",
        "err5_iwff_table_ovf.ff",
        "err6_taff_crc.ff",
        "err7_taff_zlib.ff",
        "err7_iwff_zlib.ff",
        "err10_zero_reg.ff",
        "ok_taff.ff",
        "ok_iwff.ff"
    };
    const uint32_t nfiles = (uint32_t)(sizeof(paths) / sizeof(paths[0]));
    uint32_t before_crcs[16];
    for (uint32_t i = 0; i < nfiles; i++) {
        before_crcs[i] = ComputeFileBytesCRC32(paths[i]);
    }

    BO1FastFileManagerReport report;
    FFM_ReportInit(&report, "TestGameFolder");
    ProgressTracker tracker = { 0, 0, 0 };

    uint32_t processed = FFM_AnalyzeFileListSequential(paths, names, nfiles, &report, OnProgress, &tracker);
    assert(processed == nfiles);
    assert(tracker.calls == nfiles);
    assert(tracker.last_processed == nfiles);
    assert(tracker.last_total == nfiles);

    // Garantir que nenhum arquivo original foi alterado
    for (uint32_t i = 0; i < nfiles; i++) {
        assert(ComputeFileBytesCRC32(paths[i]) == before_crcs[i]);
    }
    printf("  [OK] Processamento sequencial (1 por vez) executou %u/%u arquivos sem alterar originais.\n",
           processed, nfiles);

    // Verificar classificacao geral
    assert(report.total_files == nfiles);
    assert(report.processed_files == nfiles);
    assert(report.unrecognized_count == 1u);
    assert(report.fastfile_count == nfiles - 1u);
    assert(report.valid_count == 2u);
    assert(report.error_count == nfiles - 2u);

    // Validar cada diagnostico individualmente
    // 0: nao reconhecido
    {
        const BO1FastFileAnalysisEntry& e = report.entries[0];
        assert(e.is_fastfile == 0);
        assert(e.header_recognized == 0);
        assert(e.overall_valid == 0);
        assert(e.error_code == FF_ERR_BAD_MAGIC);
        assert(strcmp(e.error_function, "FFM_IdentifyContainerMagic") == 0);
    }
    // 1: Erro 5 (TAff truncado)
    {
        const BO1FastFileAnalysisEntry& e = report.entries[1];
        assert(e.is_fastfile == 1);
        assert(e.header_recognized == 1);
        assert(e.decompression_ok == 0);
        assert(e.overall_valid == 0);
        assert(e.error_code == FF_ERR_BOUNDS_OVERFLOW);
        assert((int)e.error_code == 5);
        assert(strcmp(e.error_function, "ValidateTAffHeaderBounds") == 0);
        assert(strstr(e.error_description, "truncado") != nullptr);
    }
    // 2: Erro 5 (TAff asset payload overflow)
    {
        const BO1FastFileAnalysisEntry& e = report.entries[2];
        assert(e.is_fastfile == 1);
        assert(e.header_recognized == 1);
        assert(e.decompression_ok == 1);
        assert(e.structure_valid == 0);
        assert(e.overall_valid == 0);
        assert(e.error_code == FF_ERR_BOUNDS_OVERFLOW);
        assert((int)e.error_code == 5);
        assert(strcmp(e.error_function, "ValidateTAffAssetPayloadBounds") == 0);
    }
    // 3: Erro 5 (IWff T5XFileHeader overflow)
    {
        const BO1FastFileAnalysisEntry& e = report.entries[3];
        assert(e.is_fastfile == 1);
        assert(e.header_recognized == 1);
        assert(e.decompression_ok == 1);
        assert(e.structure_valid == 0);
        assert(e.overall_valid == 0);
        assert(e.error_code == FF_ERR_BOUNDS_OVERFLOW);
        assert((int)e.error_code == 5);
        assert(strcmp(e.error_function, "ValidateT5XFileHeader") == 0);
    }
    // 4: Erro 5 (IWff XAsset table overflow)
    {
        const BO1FastFileAnalysisEntry& e = report.entries[4];
        assert(e.is_fastfile == 1);
        assert(e.header_recognized == 1);
        assert(e.decompression_ok == 1);
        assert(e.structure_valid == 0);
        assert(e.overall_valid == 0);
        assert(e.error_code == FF_ERR_BOUNDS_OVERFLOW);
        assert((int)e.error_code == 5);
        assert(strcmp(e.error_function, "ParseT5AssetTable") == 0);
    }
    // 5: Erro 6 (CRC32 mismatch)
    {
        const BO1FastFileAnalysisEntry& e = report.entries[5];
        assert(e.is_fastfile == 1);
        assert(e.header_recognized == 1);
        assert(e.decompression_ok == 0);
        assert(e.overall_valid == 0);
        assert(e.error_code == FF_ERR_CRC_MISMATCH);
        assert((int)e.error_code == 6);
        assert(strcmp(e.error_function, "BO1_CRC32") == 0);
        assert(e.computed_crc32 != e.expected_crc32);
    }
    // 6: Erro 7 (TAff Zlib decompress fail)
    {
        const BO1FastFileAnalysisEntry& e = report.entries[6];
        assert(e.is_fastfile == 1);
        assert(e.header_recognized == 1);
        assert(e.decompression_ok == 0);
        assert(e.overall_valid == 0);
        assert(e.error_code == FF_ERR_DECOMPRESS_FAIL);
        assert((int)e.error_code == 7);
        assert(strcmp(e.error_function, "BO1_ZlibDecompress") == 0);
    }
    // 7: Erro 7 (IWff Zlib decompress fail)
    {
        const BO1FastFileAnalysisEntry& e = report.entries[7];
        assert(e.is_fastfile == 1);
        assert(e.header_recognized == 1);
        assert(e.decompression_ok == 0);
        assert(e.overall_valid == 0);
        assert(e.error_code == FF_ERR_DECOMPRESS_FAIL);
        assert((int)e.error_code == 7);
        assert(strcmp(e.error_function, "BO1_ZlibDecompressAlloc") == 0);
    }
    // 8: Erro 10 (Header + Zlib + Estrutura OK, mas 0 registrados -> NAO valido)
    {
        const BO1FastFileAnalysisEntry& e = report.entries[8];
        assert(e.is_fastfile == 1);
        assert(e.header_recognized == 1);
        assert(e.decompression_ok == 1);
        assert(e.structure_valid == 1);
        assert(e.declared_assets == 2u);
        assert(e.registered_assets == 0u);
        assert(e.overall_valid == 0);
        assert(e.error_code == FF_ERR_NO_SUPPORTED_ASSETS);
        assert((int)e.error_code == 10);
        assert(strcmp(e.error_function, "FFM_VerifyRegisteredAssets") == 0);
    }
    // 9: TAff valido (4/4 assets)
    {
        const BO1FastFileAnalysisEntry& e = report.entries[9];
        assert(e.is_fastfile == 1);
        assert(e.header_recognized == 1);
        assert(e.decompression_ok == 1);
        assert(e.structure_valid == 1);
        assert(e.overall_valid == 1);
        assert(e.declared_assets == 4u);
        assert(e.registered_assets == 4u);
        assert(e.error_code == FF_VALID_OK);
        assert(strcmp(e.magic_str, "TAff") == 0);
    }
    // 10: IWffu100 valido (2/2 assets)
    {
        const BO1FastFileAnalysisEntry& e = report.entries[10];
        assert(e.is_fastfile == 1);
        assert(e.header_recognized == 1);
        assert(e.decompression_ok == 1);
        assert(e.structure_valid == 1);
        assert(e.overall_valid == 1);
        assert(e.declared_assets == 2u);
        assert(e.registered_assets == 2u);
        assert(e.error_code == FF_VALID_OK);
        assert(strcmp(e.magic_str, "IWffu100") == 0);
    }
    printf("  [OK] Todos os codigos de erro (5, 6, 7, 10, 3) e validacoes validas confirmados com funcoes reais.\n");

    // Exportar TXT e JSON e validar conteudo
    assert(FFM_WriteReportTXTToFile(&report, txt_out_path) == 1);
    assert(FFM_WriteReportJSONToFile(&report, json_out_path) == 1);

    char* txt_mem = FFM_ExportReportTXTAlloc(&report);
    char* json_mem = FFM_ExportReportJSONAlloc(&report);
    assert(txt_mem != nullptr && json_mem != nullptr);

    assert(strstr(txt_mem, "TestGameFolder") != nullptr);
    assert(strstr(txt_mem, "FF_ERR_BOUNDS_OVERFLOW") != nullptr);
    assert(strstr(txt_mem, "FF_ERR_CRC_MISMATCH") != nullptr);
    assert(strstr(txt_mem, "FF_ERR_DECOMPRESS_FAIL") != nullptr);
    assert(strstr(txt_mem, "ValidateT5XFileHeader") != nullptr);
    assert(strstr(txt_mem, "BO1_CRC32") != nullptr);
    assert(strstr(txt_mem, "BO1_ZlibDecompressAlloc") != nullptr);
    assert(strstr(txt_mem, "notes.txt") != nullptr);

    assert(strstr(json_mem, "\"folder\": \"TestGameFolder\"") != nullptr);
    assert(strstr(json_mem, "\"error_code\": 5") != nullptr);
    assert(strstr(json_mem, "\"error_code\": 6") != nullptr);
    assert(strstr(json_mem, "\"error_code\": 7") != nullptr);
    assert(strstr(json_mem, "\"error_function\": \"BO1_CRC32\"") != nullptr);
    assert(strstr(json_mem, "\"error_function\": \"ValidateT5XFileHeader\"") != nullptr);
    assert(strstr(json_mem, "\"error_function\": \"BO1_ZlibDecompress\"") != nullptr);
    assert(strstr(json_mem, "\"is_fastfile\": false") != nullptr);
    assert(strstr(json_mem, "\"overall_valid\": true") != nullptr);
    printf("  [OK] Exportacao TXT (%zu B) e JSON (%zu B) gerada e validada.\n",
           strlen(txt_mem), strlen(json_mem));

    FFM_FreeExportedString(txt_mem);
    FFM_FreeExportedString(json_mem);
    FFM_ReportFree(&report);

    for (uint32_t i = 0; i < nfiles; i++) {
        remove(paths[i]);
    }
    remove(txt_out_path);
    remove(json_out_path);

    printf("=== SUCESSO: SUITE FASTFILE MANAGER 100%% VALIDADA! ===\n");
    return 0;
}
