#include "bo1_fastfile_manager.h"
#include "bo1_zlib.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static void SafeCopyStr(char* dst, size_t dst_cap, const char* src) {
    if (!dst || dst_cap == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t n = strnlen(src, dst_cap - 1u);
    if (n > 0) {
        memcpy(dst, src, n);
    }
    dst[n] = '\0';
}

static void SetEntryLabels(BO1FastFileAnalysisEntry* e,
                           const char* hdr_lbl,
                           const char* dec_lbl,
                           const char* str_lbl) {
    if (!e) return;
    SafeCopyStr(e->header_status_label, sizeof(e->header_status_label), hdr_lbl);
    SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), dec_lbl);
    SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), str_lbl);
}

static void SetError(BO1FastFileAnalysisEntry* e,
                     FFValidationStatus code,
                     const char* fn_name,
                     const char* fmt, ...) {
    if (!e) return;
    e->error_code = code;
    SafeCopyStr(e->error_function, sizeof(e->error_function), fn_name ? fn_name : "desconhecida");
    va_list args;
    va_start(args, fmt);
    vsnprintf(e->error_description, sizeof(e->error_description), fmt, args);
    va_end(args);
}

static int IsSupportedT5VersionFFM(uint32_t ver) {
    return (ver == FASTFILE_IWFF_VER_T5_RETAIL ||
            ver == FASTFILE_IWFF_VER_T5_BETA ||
            ver == FASTFILE_IWFF_VER_T5_ALT);
}

static int IsBigEndianT5VersionFFM(uint32_t ver) {
    return (ver == 0xD9010000u || ver == 0xC5010000u || ver == 0xC6010000u);
}

static int IsAsciiPrintableByte(uint8_t b) {
    return (b >= 32u && b <= 126u);
}

const char* FFM_ErrorCodeName(FFValidationStatus status) {
    switch (status) {
        case FF_VALID_OK:                return "FF_VALID_OK";
        case FF_ERR_NOT_FOUND:           return "FF_ERR_NOT_FOUND";
        case FF_ERR_IO:                  return "FF_ERR_IO";
        case FF_ERR_BAD_MAGIC:           return "FF_ERR_BAD_MAGIC";
        case FF_ERR_UNSUPPORTED_VERSION: return "FF_ERR_UNSUPPORTED_VERSION";
        case FF_ERR_BOUNDS_OVERFLOW:     return "FF_ERR_BOUNDS_OVERFLOW";
        case FF_ERR_CRC_MISMATCH:        return "FF_ERR_CRC_MISMATCH";
        case FF_ERR_DECOMPRESS_FAIL:     return "FF_ERR_DECOMPRESS_FAIL";
        case FF_ERR_ENCRYPTED_OR_SIGNED: return "FF_ERR_ENCRYPTED_OR_SIGNED";
        case FF_ERR_UNSUPPORTED_ENDIAN:  return "FF_ERR_UNSUPPORTED_ENDIAN";
        case FF_ERR_NO_SUPPORTED_ASSETS: return "FF_ERR_NO_SUPPORTED_ASSETS";
        default:                         return "FF_ERR_UNKNOWN";
    }
}

void FFM_ReportInit(BO1FastFileManagerReport* report, const char* folder_name) {
    if (!report) return;
    memset(report, 0, sizeof(BO1FastFileManagerReport));
    SafeCopyStr(report->folder_name, sizeof(report->folder_name),
                (folder_name && folder_name[0]) ? folder_name : "(pasta nao selecionada)");
}

void FFM_ReportFree(BO1FastFileManagerReport* report) {
    if (!report) return;
    free(report->entries);
    memset(report, 0, sizeof(BO1FastFileManagerReport));
}

void FFM_ReportReset(BO1FastFileManagerReport* report, const char* folder_name) {
    if (!report) return;
    FFM_ReportFree(report);
    FFM_ReportInit(report, folder_name);
}

int FFM_ReportAppendEntry(BO1FastFileManagerReport* report, const BO1FastFileAnalysisEntry* entry) {
    if (!report || !entry) return 0;
    if (report->processed_files >= report->capacity) {
        uint32_t new_cap = report->capacity == 0 ? 16u : (report->capacity * 2u);
        if (new_cap < report->capacity) return 0;
        BO1FastFileAnalysisEntry* next = (BO1FastFileAnalysisEntry*)realloc(
            report->entries, (size_t)new_cap * sizeof(BO1FastFileAnalysisEntry));
        if (!next) return 0;
        report->entries = next;
        report->capacity = new_cap;
    }

    report->entries[report->processed_files] = *entry;
    report->processed_files++;
    if (report->total_files < report->processed_files) {
        report->total_files = report->processed_files;
    }
    if (entry->is_fastfile) {
        report->fastfile_count++;
    } else if (entry->is_iwd) {
        report->iwd_count++;
    } else {
        report->unrecognized_count++;
    }
    if (entry->overall_valid) {
        report->valid_count++;
    } else {
        if (!entry->is_iwd && entry->error_code != FF_VALID_OK) {
            report->error_count++;
        }
    }
    return 1;
}

static int InspectT5StructureDetailed(const uint8_t* raw, size_t raw_len, BO1FastFileAnalysisEntry* e) {
    if (!raw || raw_len < sizeof(T5XFileHeader) + sizeof(T5XAssetListHeader)) {
        e->structure_valid = 0;
        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (XFile truncado)");
        SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ValidateT5XFileHeader",
                 "Buffer T5 descompactado menor que o minimo XFile+XAssetList (%zu < 64 bytes).",
                 raw_len);
        return 0;
    }

    T5XFileHeader xf;
    memcpy(&xf, raw, sizeof(xf));

    size_t body_avail = raw_len - sizeof(T5XFileHeader);
    uint64_t block_sum = 0;
    for (uint32_t b = 0; b < T5_XFILE_BLOCK_COUNT; b++) {
        block_sum += xf.blockSize[b];
    }
    if (xf.size == 0 || (size_t)xf.size > body_avail || block_sum > (uint64_t)xf.size) {
        e->structure_valid = 0;
        e->xfile_size = xf.size;
        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (Limites XFile)");
        SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ValidateT5XFileHeader",
                 "Cabecalho T5XFileHeader invalido (size=%u, disponivel=%zu, soma_blocos=%llu).",
                 xf.size, body_avail, (unsigned long long)block_sum);
        return 0;
    }
    e->xfile_size = xf.size;

    size_t off = sizeof(T5XFileHeader);
    T5XAssetListHeader al;
    memcpy(&al, raw + off, sizeof(al));
    off += sizeof(al);

    if (al.stringCount > 65536u || al.dependCount > 4096u || al.assetCount > 65536u) {
        e->structure_valid = 0;
        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (Contadores XAssetList)");
        SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ValidateT5XAssetList",
                 "Contadores XAssetList fora do limite seguro (strings=%u, deps=%u, assets=%u).",
                 al.stringCount, al.dependCount, al.assetCount);
        return 0;
    }

    e->script_string_count = al.stringCount;
    e->depend_count = al.dependCount;
    e->declared_assets = al.assetCount;

    // 1. Script strings
    if (al.stringCount > 0 && al.stringsPtr == 0xFFFFFFFFu) {
        size_t ptr_bytes = (size_t)al.stringCount * sizeof(uint32_t);
        if (ptr_bytes > raw_len - off) {
            e->structure_valid = 0;
            SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (Tabela strings)");
            SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ParseT5ScriptStrings",
                     "Tabela de ponteiros de ScriptStrings (%zu B) ultrapassa payload T5 (%zu B).",
                     ptr_bytes, raw_len - off);
            return 0;
        }
        size_t ptrs_off = off;
        off += ptr_bytes;

        for (uint32_t i = 0; i < al.stringCount; i++) {
            uint32_t sptr = 0;
            memcpy(&sptr, raw + ptrs_off + i * sizeof(uint32_t), sizeof(uint32_t));
            if (sptr == 0xFFFFFFFFu) {
                size_t end = off;
                while (end < raw_len && raw[end] != '\0') end++;
                if (end >= raw_len) {
                    e->structure_valid = 0;
                    SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (String sem NUL)");
                    SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ParseT5ScriptStrings",
                             "ScriptString #%u sem terminador NUL antes do fim do buffer T5.", i);
                    return 0;
                }
                off = end + 1u;
            }
        }
    }

    // 2. Dependencies
    if (al.dependCount > 0 && al.dependsPtr == 0xFFFFFFFFu) {
        size_t ptr_bytes = (size_t)al.dependCount * sizeof(uint32_t);
        if (ptr_bytes > raw_len - off) {
            e->structure_valid = 0;
            SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (Tabela deps)");
            SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ParseT5DependList",
                     "Tabela de ponteiros de dependencias (%zu B) ultrapassa payload T5 (%zu B).",
                     ptr_bytes, raw_len - off);
            return 0;
        }
        size_t dptrs_off = off;
        off += ptr_bytes;

        for (uint32_t i = 0; i < al.dependCount; i++) {
            uint32_t dptr = 0;
            memcpy(&dptr, raw + dptrs_off + i * sizeof(uint32_t), sizeof(uint32_t));
            if (dptr == 0xFFFFFFFFu) {
                size_t end = off;
                while (end < raw_len && raw[end] != '\0') end++;
                if (end >= raw_len) {
                    e->structure_valid = 0;
                    SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (Dep sem NUL)");
                    SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ParseT5DependList",
                             "Dependencia #%u sem terminador NUL dentro do buffer T5.", i);
                    return 0;
                }
                off = end + 1u;
            }
        }
    }

    // 3. Asset Table
    size_t asset_table_off = off;
    if (al.assetCount > 0 && al.assetsPtr == 0xFFFFFFFFu) {
        size_t entry_bytes = (size_t)al.assetCount * 8u;
        if (entry_bytes > raw_len - off) {
            e->structure_valid = 0;
            SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (Tabela XAssets)");
            SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ParseT5AssetTable",
                     "Tabela de XAssets (%u entradas = %zu B) excede payload disponivel (%zu B).",
                     al.assetCount, entry_bytes, raw_len - off);
            return 0;
        }
        off += entry_bytes;
    }

    // 4. Dry-run de contagem de assets decodificaveis inline sem poluir Hunk global do jogo ativo
    uint32_t reg_count = 0;
    if (al.assetCount > 0 && al.assetsPtr == 0xFFFFFFFFu) {
        for (uint32_t i = 0; i < al.assetCount; i++) {
            uint32_t t5_type = 0;
            uint32_t hdr_ptr = 0;
            memcpy(&t5_type, raw + asset_table_off + i * 8u, sizeof(uint32_t));
            memcpy(&hdr_ptr, raw + asset_table_off + i * 8u + 4u, sizeof(uint32_t));

            if (t5_type != T5_ASSET_TYPE_RAWFILE || hdr_ptr != 0xFFFFFFFFu) {
                // Pools T5 complexos (ex.: XModel/Image) param com seguranca sem inventar registros falsos
                break;
            }

            if (off + 16u > raw_len) {
                e->structure_valid = 0;
                SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (RawFile truncado)");
                SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ParseT5RawFileHeader",
                         "Cabecalho de RawFile #%u (16 B) ultrapassa fim do buffer T5.", i);
                return 0;
            }

            uint32_t rf_name_ptr = 0;
            int32_t rf_comp_len = 0;
            int32_t rf_len = 0;
            uint32_t rf_buf_ptr = 0;
            memcpy(&rf_name_ptr, raw + off, 4u);
            memcpy(&rf_comp_len, raw + off + 4u, 4u);
            memcpy(&rf_len, raw + off + 8u, 4u);
            memcpy(&rf_buf_ptr, raw + off + 12u, 4u);
            off += 16u;

            if (rf_name_ptr != 0xFFFFFFFFu) {
                e->structure_valid = 0;
                SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (Ponteiro nome RawFile)");
                SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ParseT5RawFileHeader",
                         "Ponteiro de nome do RawFile #%u invalido (0x%08X != 0xFFFFFFFF).", i, rf_name_ptr);
                return 0;
            }

            size_t name_end = off;
            while (name_end < raw_len && raw[name_end] != '\0') name_end++;
            if (name_end >= raw_len) {
                e->structure_valid = 0;
                SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (Nome RawFile sem NUL)");
                SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ParseT5RawFileHeader",
                         "Nome do RawFile #%u sem terminador NUL.", i);
                return 0;
            }
            off = name_end + 1u;

            if (rf_buf_ptr == 0xFFFFFFFFu) {
                if (rf_comp_len > 0 && rf_len > 0) {
                    if (off + 8u > raw_len) {
                        e->structure_valid = 0;
                        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (Zlib RawFile truncado)");
                        SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ParseT5RawFilePayload",
                                 "Cabecalho comprimido de RawFile #%u excede buffer T5.", i);
                        return 0;
                    }
                    int32_t def_sz = 0, cmp_sz = 0;
                    memcpy(&def_sz, raw + off, 4u);
                    memcpy(&cmp_sz, raw + off + 4u, 4u);
                    if (def_sz <= 0 || def_sz > (int32_t)MAX_IWFF_PAYLOAD ||
                        cmp_sz <= 0 || (size_t)cmp_sz > raw_len - (off + 8u)) {
                        e->structure_valid = 0;
                        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (Bounds RawFile Zlib)");
                        SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ParseT5RawFilePayload",
                                 "Tamanho invalido em RawFile comprimido #%u (def=%d, cmp=%d).", i, def_sz, cmp_sz);
                        return 0;
                    }
                    if (!BO1_ZlibHasValidHeader(raw + off + 8u, (size_t)cmp_sz)) {
                        e->structure_valid = 0;
                        e->decompression_ok = 0;
                        SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "FALHA (Zlib RawFile)");
                        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (Zlib RawFile)");
                        SetError(e, FF_ERR_DECOMPRESS_FAIL, "BO1_ZlibHasValidHeader",
                                 "Substream zlib de RawFile #%u sem cabecalho RFC 1950 valido.", i);
                        return 0;
                    }
                    uint8_t* tmp_out = (uint8_t*)malloc((size_t)def_sz + 1u);
                    size_t tmp_out_len = 0;
                    int ok_sub = (tmp_out != nullptr) && BO1_ZlibDecompress(raw + off + 8u, (size_t)cmp_sz,
                                                                            tmp_out, (size_t)def_sz, &tmp_out_len);
                    free(tmp_out);
                    if (!ok_sub) {
                        e->structure_valid = 0;
                        e->decompression_ok = 0;
                        SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "FALHA (Zlib RawFile)");
                        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (Zlib RawFile)");
                        SetError(e, FF_ERR_DECOMPRESS_FAIL, "BO1_ZlibDecompress",
                                 "Falha ao descompactar substream zlib do RawFile #%u.", i);
                        return 0;
                    }
                    off += 8u + (size_t)cmp_sz;
                    reg_count++;
                } else if (rf_comp_len == 0 && rf_len > 0) {
                    if ((size_t)rf_len > raw_len - off) {
                        e->structure_valid = 0;
                        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (Payload RawFile)");
                        SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ParseT5RawFilePayload",
                                 "Payload inline de RawFile #%u (%d B) ultrapassa buffer (%zu B).",
                                 i, rf_len, raw_len - off);
                        return 0;
                    }
                    off += (size_t)rf_len;
                    reg_count++;
                } else if (rf_comp_len == 0 && rf_len == 0) {
                    reg_count++;
                } else {
                    e->structure_valid = 0;
                    SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (Tamanho RawFile negativo)");
                    SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ParseT5RawFilePayload",
                             "Tamanhos negativos invalidos em RawFile #%u (comp=%d, len=%d).", i, rf_comp_len, rf_len);
                    return 0;
                }
            }
        }
    }

    e->structure_valid = 1;
    e->registered_assets = reg_count;
    SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "INTEGRA (T5 XFile)");
    return 1;
}

static int AnalyzeIWffSingleFile(FILE* fp,
                                 uint64_t fsize,
                                 const uint8_t prefix[24],
                                 BO1FastFileAnalysisEntry* e) {
    uint32_t first_u32_le = 0;
    uint32_t second_u32_le = 0;
    uint32_t iwff_ver_le = 0;
    memcpy(&first_u32_le, prefix, 4u);
    memcpy(&second_u32_le, prefix + 4u, 4u);
    memcpy(&iwff_ver_le, prefix + 8u, 4u);

    e->is_fastfile = 1;
    e->magic = first_u32_le;
    e->version = iwff_ver_le;

    if (fsize < FASTFILE_IWFF_HEADER_SIZE) {
        SafeCopyStr(e->magic_str, sizeof(e->magic_str), "IWff");
        SetEntryLabels(e, "REJEITADO (Truncado)", "NAO EXECUTADA", "FALHA");
        SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ValidateIWffHeaderBounds",
                 "Cabecalho IWff truncado (%llu bytes < minimo 12 bytes).",
                 (unsigned long long)fsize);
        return 0;
    }

    memcpy(e->magic_str, prefix, 8u);
    e->magic_str[8] = '\0';

    if (second_u32_le == FASTFILE_IWFF_SUFFIX_SIGNED) {
        e->variant = FF_VARIANT_IWFF_SIGNED;
    } else if (second_u32_le == FASTFILE_IWFF_SUFFIX_UNSIGNED) {
        e->variant = FF_VARIANT_IWFF_UNSIGNED;
    } else {
        SetEntryLabels(e, "REJEITADO (Subtipo)", "NAO EXECUTADA", "NAO EXECUTADA");
        SetError(e, FF_ERR_BAD_MAGIC, "IdentifyIWffHeader",
                 "Subtipo IWff desconhecido: \"%s\" (0x%08X 0x%08X).",
                 e->magic_str, first_u32_le, second_u32_le);
        return 0;
    }

    if (IsBigEndianT5VersionFFM(iwff_ver_le)) {
        SetEntryLabels(e, "REJEITADO (Big-Endian)", "NAO EXECUTADA", "NAO EXECUTADA");
        SetError(e, FF_ERR_UNSUPPORTED_ENDIAN, "IdentifyIWffEndian",
                 "Versao Big-Endian de console nao suportada neste port ARM64 (%s, raw=0x%08X).",
                 e->magic_str, iwff_ver_le);
        return 0;
    }

    if (!IsSupportedT5VersionFFM(iwff_ver_le)) {
        SetEntryLabels(e, "REJEITADO (Versao)", "NAO EXECUTADA", "NAO EXECUTADA");
        SetError(e, FF_ERR_UNSUPPORTED_VERSION, "IdentifyIWffVersion",
                 "Versao %s incompativel: %u (esperado BO1 T5: 473, 453 ou 454).",
                 e->magic_str, iwff_ver_le);
        return 0;
    }

    e->header_recognized = 1;
    SafeCopyStr(e->header_status_label, sizeof(e->header_status_label), "RECONHECIDO (IWff T5)");

    uint64_t payload_len64 = fsize - FASTFILE_IWFF_HEADER_SIZE;
    if (payload_len64 < 6u || payload_len64 > MAX_IWFF_PAYLOAD) {
        SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "BLOQUEADA (Limites)");
        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "NAO EXECUTADA");
        SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ValidateIWffPayloadBounds",
                 "Payload %s fora do limite seguro (%llu B; minimo=6 B, maximo=%u B).",
                 e->magic_str, (unsigned long long)payload_len64, MAX_IWFF_PAYLOAD);
        return 0;
    }

    uint32_t payload_len = (uint32_t)payload_len64;
    e->compressed_size = payload_len;
    e->is_compressed = 1;

    if (fseeko(fp, FASTFILE_IWFF_HEADER_SIZE, SEEK_SET) != 0) {
        SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "ERRO I/O");
        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "NAO EXECUTADA");
        SetError(e, FF_ERR_IO, "FFM_ReadPayload",
                 "Falha ao posicionar leitura em 0x0C no arquivo %s.", e->filename);
        return 0;
    }

    uint8_t peek[16];
    size_t peek_len = payload_len < sizeof(peek) ? (size_t)payload_len : sizeof(peek);
    if (fread(peek, 1, peek_len, fp) != peek_len) {
        SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "ERRO I/O");
        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "NAO EXECUTADA");
        SetError(e, FF_ERR_IO, "FFM_ReadPayload",
                 "Erro de leitura ao inspecionar cabecalho zlib em 0x0C.");
        return 0;
    }

    if (!BO1_ZlibHasValidHeader(peek, peek_len)) {
        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "NAO EXECUTADA");
        if (e->variant == FF_VARIANT_IWFF_SIGNED) {
            e->is_encrypted_or_signed = 1;
            SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "BLOQUEADA (Cifrado/Assinado)");
            SetError(e, FF_ERR_ENCRYPTED_OR_SIGNED, "BO1_ZlibHasValidHeader",
                     "%s v%u assinado/cifrado em 0x0C ([%02X %02X %02X %02X]): sem stream zlib plano.",
                     e->magic_str, e->version,
                     peek_len > 0 ? peek[0] : 0, peek_len > 1 ? peek[1] : 0,
                     peek_len > 2 ? peek[2] : 0, peek_len > 3 ? peek[3] : 0);
        } else {
            SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "FALHA (Zlib invalido)");
            SetError(e, FF_ERR_DECOMPRESS_FAIL, "BO1_ZlibHasValidHeader",
                     "%s v%u sem cabecalho zlib RFC 1950 valido em 0x0C ([%02X %02X]).",
                     e->magic_str, e->version,
                     peek_len > 0 ? peek[0] : 0, peek_len > 1 ? peek[1] : 0);
        }
        return 0;
    }

    if (fseeko(fp, FASTFILE_IWFF_HEADER_SIZE, SEEK_SET) != 0) {
        SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "ERRO I/O");
        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "NAO EXECUTADA");
        SetError(e, FF_ERR_IO, "FFM_ReadPayload",
                 "Falha ao reposicionar leitura para descompressao IWff.");
        return 0;
    }

    uint8_t* comp_buf = (uint8_t*)malloc(payload_len);
    if (!comp_buf) {
        SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "ERRO MEMORIA");
        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "NAO EXECUTADA");
        SetError(e, FF_ERR_IO, "FFM_ReadPayload",
                 "Memoria insuficiente para ler %u bytes do payload comprimido.", payload_len);
        return 0;
    }
    if (fread(comp_buf, 1, payload_len, fp) != payload_len) {
        free(comp_buf);
        SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "ERRO I/O");
        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "NAO EXECUTADA");
        SetError(e, FF_ERR_IO, "FFM_ReadPayload",
                 "Leitura incompleta do fluxo zlib (%u bytes esperados).", payload_len);
        return 0;
    }

    e->computed_crc32 = BO1_CRC32(comp_buf, payload_len);

    uint8_t* decomp_buf = nullptr;
    size_t decomp_len = 0;
    int dec_ok = BO1_ZlibDecompressAlloc(comp_buf, payload_len, MAX_IWFF_PAYLOAD, &decomp_buf, &decomp_len);
    free(comp_buf);

    if (!dec_ok || !decomp_buf) {
        free(decomp_buf);
        SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "FALHA (Deflate/Adler32)");
        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "NAO EXECUTADA");
        SetError(e, FF_ERR_DECOMPRESS_FAIL, "BO1_ZlibDecompressAlloc",
                 "Falha na descompressao zlib de %s v%u (stream corrompido, Adler32 divergente ou > %u B).",
                 e->magic_str, e->version, MAX_IWFF_PAYLOAD);
        return 0;
    }

    e->decompression_ok = 1;
    e->uncompressed_size = (uint32_t)decomp_len;
    snprintf(e->decompression_status_label, sizeof(e->decompression_status_label),
             "OK (ZLIB %u -> %u B)", e->compressed_size, e->uncompressed_size);

    int struct_ok = InspectT5StructureDetailed(decomp_buf, decomp_len, e);
    free(decomp_buf);
    if (!struct_ok) {
        return 0;
    }

    if (e->declared_assets == 0 || e->registered_assets == 0) {
        e->overall_valid = 0;
        SetError(e, FF_ERR_NO_SUPPORTED_ASSETS, "FFM_VerifyRegisteredAssets",
                 "Cabecalho e zlib validos (%u declarados), porem 0 assets decodificaveis para registro.",
                 e->declared_assets);
        return 0;
    }

    e->overall_valid = 1;
    e->error_code = FF_VALID_OK;
    SafeCopyStr(e->error_function, sizeof(e->error_function), "nenhuma");
    snprintf(e->error_description, sizeof(e->error_description),
             "FastFile %s v%u integro: %u/%u assets validados e prontos para registro.",
             e->magic_str, e->version, e->registered_assets, e->declared_assets);
    return 1;
}

static int InspectTAffStructureDetailed(const uint8_t* raw,
                                        size_t raw_len,
                                        uint32_t asset_count,
                                        BO1FastFileAnalysisEntry* e) {
    if (asset_count == 0) {
        e->structure_valid = 1;
        e->registered_assets = 0;
        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "VAZIA (0 assets)");
        SetError(e, FF_ERR_NO_SUPPORTED_ASSETS, "ValidateTAffAssetTable",
                 "FastFile TAff declara 0 assets: nenhum asset pode ser registrado.");
        return 0;
    }

    size_t off = 0;
    uint32_t valid_count = 0;
    for (uint32_t i = 0; i < asset_count; i++) {
        size_t entry_hdr_sz = sizeof(uint32_t) + 64u + sizeof(uint32_t);
        if (entry_hdr_sz > raw_len - off) {
            e->structure_valid = 0;
            SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (Tabela truncada)");
            SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ValidateTAffAssetTable",
                     "Registro de asset #%u ultrapassa payload TAff (off=%zu, total=%zu B).",
                     i, off, raw_len);
            return 0;
        }

        uint32_t type = 0;
        memcpy(&type, raw + off, sizeof(uint32_t));
        off += sizeof(uint32_t);

        char name_buf[64];
        memcpy(name_buf, raw + off, 64u);
        size_t name_len = strnlen(name_buf, 64u);
        if (name_len == 64u || name_len == 0u) {
            e->structure_valid = 0;
            SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (Nome de asset)");
            SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ValidateTAffAssetTable",
                     "Nome do asset #%u vazio ou sem terminador NUL em bloco de 64 bytes.", i);
            return 0;
        }
        off += 64u;

        uint32_t psize = 0;
        memcpy(&psize, raw + off, sizeof(uint32_t));
        off += sizeof(uint32_t);

        if (psize > raw_len - off) {
            e->structure_valid = 0;
            SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (Payload asset)");
            SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ValidateTAffAssetPayloadBounds",
                     "Payload do asset \"%s\" (%u B) ultrapassa fim do buffer (%zu B disponiveis).",
                     name_buf, psize, raw_len - off);
            return 0;
        }

        if (type >= (uint32_t)ASSET_TYPE_COUNT) {
            e->structure_valid = 0;
            SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "FALHA (Tipo XAsset)");
            SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ValidateTAffAssetTable",
                     "Tipo de XAsset invalido (%u >= %u) no asset \"%s\".",
                     type, (uint32_t)ASSET_TYPE_COUNT, name_buf);
            return 0;
        }

        off += psize;
        valid_count++;
    }

    e->structure_valid = 1;
    e->registered_assets = valid_count;
    SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "INTEGRA (TAff)");
    return 1;
}

static int AnalyzeTAffSingleFile(FILE* fp,
                                 uint64_t fsize,
                                 const uint8_t prefix[24],
                                 BO1FastFileAnalysisEntry* e) {
    uint32_t first_u32_le = 0;
    memcpy(&first_u32_le, prefix, 4u);

    e->is_fastfile = 1;
    e->variant = FF_VARIANT_TAFF_SYNTHETIC;
    e->magic = first_u32_le;
    SafeCopyStr(e->magic_str, sizeof(e->magic_str),
                (first_u32_le == FASTFILE_MAGIC_UNSIGNED) ? "TAfu" : "TAff");

    if (fsize < sizeof(FastFileHeader)) {
        SetEntryLabels(e, "REJEITADO (Truncado)", "NAO EXECUTADA", "FALHA");
        SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ValidateTAffHeaderBounds",
                 "Cabecalho TAff menor que 24 bytes (%llu bytes encontrados).",
                 (unsigned long long)fsize);
        return 0;
    }

    FastFileHeader header;
    memcpy(&header, prefix, sizeof(header));
    e->version = header.version;
    e->declared_assets = header.asset_count;
    e->compressed_size = header.compressed_size;
    e->uncompressed_size = header.uncompressed_size;
    e->is_compressed = (header.flags & FF_FLAG_ZLIB_COMPRESSED) ? 1 : 0;

    if (header.version != FASTFILE_VERSION) {
        SetEntryLabels(e, "REJEITADO (Versao)", "NAO EXECUTADA", "NAO EXECUTADA");
        SetError(e, FF_ERR_UNSUPPORTED_VERSION, "IdentifyTAffVersion",
                 "Versao TAff incompativel: %u (esperado %u).", header.version, FASTFILE_VERSION);
        return 0;
    }

    e->header_recognized = 1;
    SafeCopyStr(e->header_status_label, sizeof(e->header_status_label), "RECONHECIDO (TAff)");

    if (header.asset_count > MAX_FASTFILE_ASSETS ||
        header.uncompressed_size == 0 ||
        header.uncompressed_size > MAX_FASTFILE_PAYLOAD ||
        header.compressed_size > MAX_FASTFILE_PAYLOAD) {
        SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "BLOQUEADA (Limites)");
        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "NAO EXECUTADA");
        SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ValidateTAffHeaderBounds",
                 "Limites de payload/assets TAff excedidos (assets=%u, comp=%u B, raw=%u B, max=%u B).",
                 header.asset_count, header.compressed_size, header.uncompressed_size, MAX_FASTFILE_PAYLOAD);
        return 0;
    }

    uint64_t crc_bytes = (header.flags & FF_FLAG_HAS_CRC32) ? 4ull : 0ull;
    uint64_t expected_min = (uint64_t)sizeof(FastFileHeader) + (uint64_t)header.compressed_size + crc_bytes;
    if (fsize < expected_min) {
        SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "BLOQUEADA (Truncado)");
        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "NAO EXECUTADA");
        SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ValidateTAffHeaderBounds",
                 "Arquivo TAff truncado (%llu bytes encontrados < %llu bytes esperados).",
                 (unsigned long long)fsize, (unsigned long long)expected_min);
        return 0;
    }

    if (!e->is_compressed && header.compressed_size != header.uncompressed_size) {
        SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "FALHA (Tamanho RAW)");
        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "NAO EXECUTADA");
        SetError(e, FF_ERR_BOUNDS_OVERFLOW, "ValidateTAffHeaderBounds",
                 "Payload RAW inconsistente (compressed_size=%u != uncompressed_size=%u).",
                 header.compressed_size, header.uncompressed_size);
        return 0;
    }

    if (fseeko(fp, sizeof(FastFileHeader), SEEK_SET) != 0) {
        SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "ERRO I/O");
        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "NAO EXECUTADA");
        SetError(e, FF_ERR_IO, "FFM_ReadPayload", "Erro ao posicionar leitura apos cabecalho TAff.");
        return 0;
    }

    uint8_t* disk_buf = header.compressed_size > 0 ? (uint8_t*)malloc(header.compressed_size) : nullptr;
    if (header.compressed_size > 0 && !disk_buf) {
        SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "ERRO MEMORIA");
        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "NAO EXECUTADA");
        SetError(e, FF_ERR_IO, "FFM_ReadPayload",
                 "Falha ao alocar %u bytes para payload TAff.", header.compressed_size);
        return 0;
    }
    if (header.compressed_size > 0 && fread(disk_buf, 1, header.compressed_size, fp) != header.compressed_size) {
        free(disk_buf);
        SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "ERRO I/O");
        SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "NAO EXECUTADA");
        SetError(e, FF_ERR_IO, "FFM_ReadPayload", "Leitura incompleta do payload TAff.");
        return 0;
    }

    e->computed_crc32 = disk_buf ? BO1_CRC32(disk_buf, header.compressed_size) : 0u;
    if (header.flags & FF_FLAG_HAS_CRC32) {
        uint32_t expected_crc = 0;
        if (fread(&expected_crc, sizeof(uint32_t), 1, fp) != 1) {
            free(disk_buf);
            SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "ERRO I/O");
            SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "NAO EXECUTADA");
            SetError(e, FF_ERR_IO, "FFM_ReadPayload", "Falha ao ler rodape CRC32 do arquivo TAff.");
            return 0;
        }
        e->expected_crc32 = expected_crc;
        if (e->computed_crc32 != e->expected_crc32) {
            free(disk_buf);
            SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "BLOQUEADA (CRC32)");
            SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "NAO EXECUTADA");
            SetError(e, FF_ERR_CRC_MISMATCH, "BO1_CRC32",
                     "CRC32 divergente: calculado=0x%08X != esperado=0x%08X (payload corrompido).",
                     e->computed_crc32, e->expected_crc32);
            return 0;
        }
    }

    const uint8_t* raw_stream = disk_buf;
    uint8_t* decomp_buf = nullptr;

    if (e->is_compressed) {
        if (!disk_buf || !BO1_ZlibHasValidHeader(disk_buf, header.compressed_size)) {
            free(disk_buf);
            SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "FALHA (Header Zlib)");
            SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "NAO EXECUTADA");
            SetError(e, FF_ERR_DECOMPRESS_FAIL, "BO1_ZlibHasValidHeader",
                     "Cabecalho zlib RFC 1950 invalido no payload TAff comprimido.");
            return 0;
        }
        decomp_buf = (uint8_t*)malloc(header.uncompressed_size);
        size_t decomp_len = 0;
        if (!decomp_buf ||
            !BO1_ZlibDecompress(disk_buf, header.compressed_size,
                                decomp_buf, header.uncompressed_size, &decomp_len) ||
            decomp_len != header.uncompressed_size) {
            free(decomp_buf);
            free(disk_buf);
            SafeCopyStr(e->decompression_status_label, sizeof(e->decompression_status_label), "FALHA (Zlib)");
            SafeCopyStr(e->structure_status_label, sizeof(e->structure_status_label), "NAO EXECUTADA");
            SetError(e, FF_ERR_DECOMPRESS_FAIL, "BO1_ZlibDecompress",
                     "Descompressao zlib falhou ou tamanho obtido (%zu) difere do declarado (%u).",
                     decomp_len, header.uncompressed_size);
            return 0;
        }
        raw_stream = decomp_buf;
        e->decompression_ok = 1;
        snprintf(e->decompression_status_label, sizeof(e->decompression_status_label),
                 "OK (ZLIB %u -> %u B)", header.compressed_size, header.uncompressed_size);
    } else {
        e->decompression_ok = 1;
        snprintf(e->decompression_status_label, sizeof(e->decompression_status_label),
                 "OK (RAW %u B)", header.uncompressed_size);
    }

    int struct_ok = InspectTAffStructureDetailed(raw_stream, header.uncompressed_size, header.asset_count, e);
    free(decomp_buf);
    free(disk_buf);

    if (!struct_ok) {
        return 0;
    }

    if (e->registered_assets == 0) {
        e->overall_valid = 0;
        SetError(e, FF_ERR_NO_SUPPORTED_ASSETS, "FFM_VerifyRegisteredAssets",
                 "Estrutura TAff sem nenhum asset valido para registro (%u declarados).",
                 e->declared_assets);
        return 0;
    }

    e->overall_valid = 1;
    e->error_code = FF_VALID_OK;
    SafeCopyStr(e->error_function, sizeof(e->error_function), "nenhuma");
    snprintf(e->error_description, sizeof(e->error_description),
             "FastFile %s v%u integro: %u/%u assets validados e prontos para registro.",
             e->magic_str, e->version, e->registered_assets, e->declared_assets);
    return 1;
}

int FFM_AnalyzeSingleFile(const char* filepath, const char* display_name, BO1FastFileAnalysisEntry* out_entry) {
    if (!out_entry) return 0;
    memset(out_entry, 0, sizeof(BO1FastFileAnalysisEntry));

    if (!filepath || !filepath[0]) {
        SetEntryLabels(out_entry, "ERRO", "NAO EXECUTADA", "NAO EXECUTADA");
        SetError(out_entry, FF_ERR_NOT_FOUND, "FFM_AnalyzeSingleFile",
                 "Caminho de arquivo vazio ou nulo.");
        return 0;
    }

    SafeCopyStr(out_entry->filepath, sizeof(out_entry->filepath), filepath);
    if (display_name && display_name[0]) {
        SafeCopyStr(out_entry->filename, sizeof(out_entry->filename), display_name);
    } else {
        const char* slash = strrchr(filepath, '/');
        SafeCopyStr(out_entry->filename, sizeof(out_entry->filename), slash ? (slash + 1) : filepath);
    }

    const char* ext = strrchr(out_entry->filename, '.');
    int is_ff = ext && (strcasecmp(ext, ".ff") == 0);
    int is_iwd = ext && (strcasecmp(ext, ".iwd") == 0);

    if (!is_ff && !is_iwd) {
        out_entry->is_fastfile = 0;
        out_entry->is_iwd = 0;
        out_entry->overall_valid = 1;
        out_entry->error_code = FF_VALID_OK;
        SafeCopyStr(out_entry->header_status_label, sizeof(out_entry->header_status_label), "IGNORADO (Auxiliar)");
        SafeCopyStr(out_entry->decompression_status_label, sizeof(out_entry->decompression_status_label), "NAO EXECUTADA");
        SafeCopyStr(out_entry->structure_status_label, sizeof(out_entry->structure_status_label), "NAO EXECUTADA");
        snprintf(out_entry->error_description, sizeof(out_entry->error_description),
                 "Arquivo auxiliar ignorado pela varredura restrita de FastFiles.");
        return 1;
    }

    struct stat st;
    if (stat(filepath, &st) == 0) {
        if (S_ISDIR(st.st_mode)) {
            SetEntryLabels(out_entry, "IGNORADO (Diretorio)", "NAO EXECUTADA", "NAO EXECUTADA");
            SetError(out_entry, FF_ERR_IO, "FFM_OpenReadOnly",
                     "Item informado eh um diretorio e nao um arquivo regular.");
            return 0;
        }
        out_entry->file_size = (uint64_t)st.st_size;
    }

    if (is_iwd) {
        out_entry->is_fastfile = 0;
        out_entry->is_iwd = 1;
        out_entry->overall_valid = 1;
        out_entry->error_code = FF_VALID_OK;
        SafeCopyStr(out_entry->header_status_label, sizeof(out_entry->header_status_label), "VALIDO (IWD Pacote ZIP)");
        SafeCopyStr(out_entry->decompression_status_label, sizeof(out_entry->decompression_status_label), "IGNORADA (ZIP)");
        SafeCopyStr(out_entry->structure_status_label, sizeof(out_entry->structure_status_label), "VALIDO (IWD)");
        snprintf(out_entry->error_description, sizeof(out_entry->error_description),
                 "Arquivo de pacote IWD (ZIP) de texturas/audio catalogado com sucesso.");
        return 1;
    }

    FILE* fp = fopen(filepath, "rb");
    if (!fp) {
        SetEntryLabels(out_entry, "NAO ENCONTRADO", "NAO EXECUTADA", "NAO EXECUTADA");
        SetError(out_entry, FF_ERR_NOT_FOUND, "FFM_OpenReadOnly",
                 "Nao foi possivel abrir o arquivo em modo somente leitura.");
        return 0;
    }

    if (out_entry->file_size == 0) {
        if (fseeko(fp, 0, SEEK_END) != 0) {
            fclose(fp);
            SetEntryLabels(out_entry, "ERRO I/O", "NAO EXECUTADA", "NAO EXECUTADA");
            SetError(out_entry, FF_ERR_IO, "FFM_OpenReadOnly",
                     "Falha ao medir tamanho do arquivo.");
            return 0;
        }
        off_t end_off = ftello(fp);
        if (end_off < 0) {
            fclose(fp);
            SetEntryLabels(out_entry, "ERRO I/O", "NAO EXECUTADA", "NAO EXECUTADA");
            SetError(out_entry, FF_ERR_IO, "FFM_OpenReadOnly",
                     "Tamanho de arquivo invalido retornado por ftello.");
            return 0;
        }
        out_entry->file_size = (uint64_t)end_off;
        rewind(fp);
    }

    uint64_t fsize = out_entry->file_size;
    if (fsize < 4u) {
        fclose(fp);
        out_entry->is_fastfile = 0;
        SafeCopyStr(out_entry->magic_str, sizeof(out_entry->magic_str), "N/A");
        SetEntryLabels(out_entry, "NAO RECONHECIDO", "NAO EXECUTADA", "NAO EXECUTADA");
        SetError(out_entry, FF_ERR_BAD_MAGIC, "FFM_IdentifyContainerMagic",
                 "Arquivo nao eh FastFile (tamanho %llu B < 4 bytes de assinatura).",
                 (unsigned long long)fsize);
        return 0;
    }

    uint8_t prefix[32];
    memset(prefix, 0, sizeof(prefix));
    size_t to_read = fsize < sizeof(prefix) ? (size_t)fsize : sizeof(prefix);
    if (fread(prefix, 1, to_read, fp) != to_read) {
        fclose(fp);
        SetEntryLabels(out_entry, "ERRO I/O", "NAO EXECUTADA", "NAO EXECUTADA");
        SetError(out_entry, FF_ERR_IO, "FFM_IdentifyContainerMagic",
                 "Falha ao ler bytes iniciais do arquivo.");
        return 0;
    }

    uint32_t first_u32_le = 0;
    memcpy(&first_u32_le, prefix, 4u);

    int ok = 0;
    if (first_u32_le == FASTFILE_IWFF_PREFIX_LE) {
        ok = AnalyzeIWffSingleFile(fp, fsize, prefix, out_entry);
    } else if (first_u32_le == FASTFILE_MAGIC || first_u32_le == FASTFILE_MAGIC_UNSIGNED) {
        ok = AnalyzeTAffSingleFile(fp, fsize, prefix, out_entry);
    } else {
        out_entry->is_fastfile = 0;
        out_entry->magic = first_u32_le;
        if (IsAsciiPrintableByte(prefix[0]) && IsAsciiPrintableByte(prefix[1]) &&
            IsAsciiPrintableByte(prefix[2]) && IsAsciiPrintableByte(prefix[3])) {
            snprintf(out_entry->magic_str, sizeof(out_entry->magic_str),
                     "%c%c%c%c", prefix[0], prefix[1], prefix[2], prefix[3]);
        } else {
            snprintf(out_entry->magic_str, sizeof(out_entry->magic_str), "0x%08X", first_u32_le);
        }
        
        char hex_dump[96] = {0};
        for (size_t i = 0; i < to_read && i < 32; i++) {
            char hex[8];
            snprintf(hex, sizeof(hex), "%02X ", prefix[i]);
            strncat(hex_dump, hex, sizeof(hex_dump) - strlen(hex_dump) - 1);
        }

        SetEntryLabels(out_entry, "NAO RECONHECIDO", "NAO EXECUTADA", "NAO EXECUTADA");
        SetError(out_entry, FF_ERR_BAD_MAGIC, "FFM_IdentifyContainerMagic",
                 "FastFile BO1 invalido (magic=\"%s\", hex=[%s]); esperado IWff ou TAff.",
                 out_entry->magic_str, hex_dump);
        ok = 0;
    }

    fclose(fp);
    return ok;
}

uint32_t FFM_AnalyzeFileListSequential(const char* const* filepaths,
                                       const char* const* display_names,
                                       uint32_t file_count,
                                       BO1FastFileManagerReport* out_report,
                                       FFMProgressCallback progress_cb,
                                       void* user_data) {
    if (!out_report) return 0;
    out_report->total_files = file_count;

    if (!filepaths || file_count == 0) {
        return 0;
    }

    for (uint32_t i = 0; i < file_count; i++) {
        BO1FastFileAnalysisEntry entry;
        const char* fp = filepaths[i];
        const char* dn = display_names ? display_names[i] : nullptr;
        FFM_AnalyzeSingleFile(fp, dn, &entry);
        FFM_ReportAppendEntry(out_report, &entry);
        if (progress_cb) {
            progress_cb(i + 1u, file_count, &entry, user_data);
        }
    }
    return out_report->processed_files;
}

// ============================================================================
// Buffer Dinamico e Exportacao de Relatorio em TXT e JSON
// ============================================================================

typedef struct {
    char* data;
    size_t len;
    size_t cap;
} FFMStringBuilder;

static int SB_Ensure(FFMStringBuilder* sb, size_t extra) {
    if (sb->len + extra + 1u <= sb->cap) return 1;
    size_t new_cap = sb->cap == 0 ? 4096u : sb->cap;
    while (new_cap < sb->len + extra + 1u) {
        if (new_cap > (size_t)64u * 1024u * 1024u) return 0;
        new_cap *= 2u;
    }
    char* next = (char*)realloc(sb->data, new_cap);
    if (!next) return 0;
    sb->data = next;
    sb->cap = new_cap;
    return 1;
}

static int SB_AppendFmt(FFMStringBuilder* sb, const char* fmt, ...) {
    va_list args, args_copy;
    va_start(args, fmt);
    va_copy(args_copy, args);
    int needed = vsnprintf(nullptr, 0, fmt, args_copy);
    va_end(args_copy);
    if (needed < 0) {
        va_end(args);
        return 0;
    }
    if (!SB_Ensure(sb, (size_t)needed)) {
        va_end(args);
        return 0;
    }
    vsnprintf(sb->data + sb->len, sb->cap - sb->len, fmt, args);
    sb->len += (size_t)needed;
    va_end(args);
    return 1;
}

static int SB_AppendJsonStr(FFMStringBuilder* sb, const char* s) {
    if (!SB_AppendFmt(sb, "\"")) return 0;
    if (s) {
        for (const unsigned char* p = (const unsigned char*)s; *p; p++) {
            unsigned char c = *p;
            if (c == '\"') {
                if (!SB_AppendFmt(sb, "\\\"")) return 0;
            } else if (c == '\\') {
                if (!SB_AppendFmt(sb, "\\\\")) return 0;
            } else if (c == '\b') {
                if (!SB_AppendFmt(sb, "\\b")) return 0;
            } else if (c == '\f') {
                if (!SB_AppendFmt(sb, "\\f")) return 0;
            } else if (c == '\n') {
                if (!SB_AppendFmt(sb, "\\n")) return 0;
            } else if (c == '\r') {
                if (!SB_AppendFmt(sb, "\\r")) return 0;
            } else if (c == '\t') {
                if (!SB_AppendFmt(sb, "\\t")) return 0;
            } else if (c < 0x20u) {
                if (!SB_AppendFmt(sb, "\\u%04x", (unsigned int)c)) return 0;
            } else {
                if (!SB_AppendFmt(sb, "%c", (char)c)) return 0;
            }
        }
    }
    return SB_AppendFmt(sb, "\"");
}

char* FFM_ExportReportTXTAlloc(const BO1FastFileManagerReport* report) {
    if (!report) return nullptr;
    FFMStringBuilder sb = { nullptr, 0, 0 };

    if (!SB_AppendFmt(&sb,
                      "====================================================================\n"
                      "BO1 ZOMBIES iOS — RELATORIO FASTFILE MANAGER\n"
                      "====================================================================\n"
                      "Pasta selecionada     : %s\n"
                      "Arquivos processados  : %u / %u\n"
                      "FastFiles detectados  : %u\n"
                      "Nao reconhecidos      : %u\n"
                      "FastFiles validos     : %u\n"
                      "Com erro / rejeitados : %u\n"
                      "====================================================================\n\n",
                      report->folder_name,
                      report->processed_files,
                      report->total_files,
                      report->fastfile_count,
                      report->unrecognized_count,
                      report->valid_count,
                      report->error_count)) {
        free(sb.data);
        return nullptr;
    }

    for (uint32_t i = 0; i < report->processed_files; i++) {
        const BO1FastFileAnalysisEntry* e = &report->entries[i];
        if (!SB_AppendFmt(&sb,
                          "[%u/%u] %s\n"
                          "  Classificacao       : %s\n"
                          "  Tamanho             : %llu bytes\n"
                          "  Magic / Versao      : %s (0x%08X) | Versao: %u\n"
                          "  Cabecalho           : %s (%s)\n"
                          "  Descompressao       : %s (%s)\n"
                          "  Estrutura interna   : %s (%s)\n"
                          "  Assets declarados   : %u\n"
                          "  Assets registrados  : %u\n"
                          "  Codigo do erro      : %d (%s)\n"
                          "  Funcao responsavel  : %s\n"
                          "  Descricao tecnica   : %s\n"
                          "  Caminho             : %s\n"
                          "--------------------------------------------------------------------\n",
                          i + 1u,
                          report->processed_files,
                          e->filename,
                          e->is_fastfile ? "FastFile" : "Nao reconhecido",
                          (unsigned long long)e->file_size,
                          e->magic_str[0] ? e->magic_str : "N/A",
                          e->magic,
                          e->version,
                          e->header_recognized ? "SIM" : "NAO",
                          e->header_status_label,
                          e->decompression_ok ? "SIM" : "NAO",
                          e->decompression_status_label,
                          e->structure_valid ? "SIM" : "NAO",
                          e->structure_status_label,
                          e->declared_assets,
                          e->registered_assets,
                          (int)e->error_code,
                          FFM_ErrorCodeName(e->error_code),
                          e->error_function[0] ? e->error_function : "-",
                          e->error_description[0] ? e->error_description : "-",
                          e->filepath)) {
            free(sb.data);
            return nullptr;
        }
    }

    return sb.data;
}

char* FFM_ExportReportJSONAlloc(const BO1FastFileManagerReport* report) {
    if (!report) return nullptr;
    FFMStringBuilder sb = { nullptr, 0, 0 };

    if (!SB_AppendFmt(&sb, "{\n  \"folder\": ")) { free(sb.data); return nullptr; }
    if (!SB_AppendJsonStr(&sb, report->folder_name)) { free(sb.data); return nullptr; }
    if (!SB_AppendFmt(&sb,
                      ",\n"
                      "  \"total_files\": %u,\n"
                      "  \"processed_files\": %u,\n"
                      "  \"fastfile_count\": %u,\n"
                      "  \"unrecognized_count\": %u,\n"
                      "  \"valid_count\": %u,\n"
                      "  \"error_count\": %u,\n"
                      "  \"files\": [\n",
                      report->total_files,
                      report->processed_files,
                      report->fastfile_count,
                      report->unrecognized_count,
                      report->valid_count,
                      report->error_count)) {
        free(sb.data);
        return nullptr;
    }

    for (uint32_t i = 0; i < report->processed_files; i++) {
        const BO1FastFileAnalysisEntry* e = &report->entries[i];
        if (!SB_AppendFmt(&sb, "    {\n      \"name\": ")) { free(sb.data); return nullptr; }
        if (!SB_AppendJsonStr(&sb, e->filename)) { free(sb.data); return nullptr; }
        if (!SB_AppendFmt(&sb, ",\n      \"path\": ")) { free(sb.data); return nullptr; }
        if (!SB_AppendJsonStr(&sb, e->filepath)) { free(sb.data); return nullptr; }
        if (!SB_AppendFmt(&sb, ",\n      \"size_bytes\": %llu,\n", (unsigned long long)e->file_size)) {
            free(sb.data);
            return nullptr;
        }
        if (!SB_AppendFmt(&sb, "      \"is_fastfile\": %s,\n      \"magic\": ",
                          e->is_fastfile ? "true" : "false")) {
            free(sb.data);
            return nullptr;
        }
        if (!SB_AppendJsonStr(&sb, e->magic_str)) { free(sb.data); return nullptr; }
        if (!SB_AppendFmt(&sb,
                          ",\n"
                          "      \"magic_hex\": \"0x%08X\",\n"
                          "      \"version\": %u,\n"
                          "      \"header_recognized\": %s,\n"
                          "      \"decompression_ok\": %s,\n"
                          "      \"structure_valid\": %s,\n"
                          "      \"overall_valid\": %s,\n"
                          "      \"declared_assets\": %u,\n"
                          "      \"registered_assets\": %u,\n"
                          "      \"error_code\": %d,\n"
                          "      \"error_name\": ",
                          e->magic,
                          e->version,
                          e->header_recognized ? "true" : "false",
                          e->decompression_ok ? "true" : "false",
                          e->structure_valid ? "true" : "false",
                          e->overall_valid ? "true" : "false",
                          e->declared_assets,
                          e->registered_assets,
                          (int)e->error_code)) {
            free(sb.data);
            return nullptr;
        }
        if (!SB_AppendJsonStr(&sb, FFM_ErrorCodeName(e->error_code))) { free(sb.data); return nullptr; }
        if (!SB_AppendFmt(&sb, ",\n      \"error_function\": ")) { free(sb.data); return nullptr; }
        if (!SB_AppendJsonStr(&sb, e->error_function)) { free(sb.data); return nullptr; }
        if (!SB_AppendFmt(&sb, ",\n      \"error_description\": ")) { free(sb.data); return nullptr; }
        if (!SB_AppendJsonStr(&sb, e->error_description)) { free(sb.data); return nullptr; }
        if (!SB_AppendFmt(&sb, "\n    }%s\n", (i + 1u < report->processed_files) ? "," : "")) {
            free(sb.data);
            return nullptr;
        }
    }

    if (!SB_AppendFmt(&sb, "  ]\n}\n")) {
        free(sb.data);
        return nullptr;
    }
    return sb.data;
}

static int WriteAllocStringToFile(char* content, const char* output_path) {
    if (!content || !output_path || !output_path[0]) {
        free(content);
        return 0;
    }
    FILE* fp = fopen(output_path, "wb");
    if (!fp) {
        free(content);
        return 0;
    }
    size_t len = strlen(content);
    size_t written = fwrite(content, 1, len, fp);
    fclose(fp);
    free(content);
    return (written == len) ? 1 : 0;
}

int FFM_WriteReportTXTToFile(const BO1FastFileManagerReport* report, const char* output_path) {
    return WriteAllocStringToFile(FFM_ExportReportTXTAlloc(report), output_path);
}

int FFM_WriteReportJSONToFile(const BO1FastFileManagerReport* report, const char* output_path) {
    return WriteAllocStringToFile(FFM_ExportReportJSONAlloc(report), output_path);
}

void FFM_FreeExportedString(char* str) {
    free(str);
}
