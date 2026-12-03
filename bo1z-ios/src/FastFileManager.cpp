#include "FastFileManager.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <time.h>
#include <strings.h>

#define CHUNK_SIZE (256 * 1024)

static bool EndsWithFF(const char* str) {
    if (!str) return false;
    size_t len = strlen(str);
    return (len >= 3 && strcasecmp(str + len - 3, ".ff") == 0);
}

bool BO1_ZlibDecompressAlloc(const char* inputFilePath, const char* tempOutputPath, uint32_t* outDecompressedSize) {
    FILE* inFile = fopen(inputFilePath, "rb");
    if (!inFile) return false;

    fseek(inFile, 12, SEEK_SET);

    FILE* outFile = fopen(tempOutputPath, "wb");
    if (!outFile) {
        fclose(inFile);
        return false;
    }

    z_stream strm;
    memset(&strm, 0, sizeof(strm));
    strm.zalloc = Z_NULL;
    strm.zfree = Z_NULL;
    strm.opaque = Z_NULL;
    strm.avail_in = 0;
    strm.next_in = Z_NULL;

    if (inflateInit(&strm) != Z_OK) {
        fclose(inFile);
        fclose(outFile);
        return false;
    }

    unsigned char* inBuffer = (unsigned char*)malloc(CHUNK_SIZE);
    unsigned char* outBuffer = (unsigned char*)malloc(CHUNK_SIZE);
    if (!inBuffer || !outBuffer) {
        free(inBuffer);
        free(outBuffer);
        inflateEnd(&strm);
        fclose(inFile);
        fclose(outFile);
        return false;
    }

    uint32_t totalOut = 0;
    int ret = Z_OK;

    do {
        strm.avail_in = (uInt)fread(inBuffer, 1, CHUNK_SIZE, inFile);
        if (ferror(inFile)) {
            ret = Z_ERRNO;
            break;
        }
        if (strm.avail_in == 0) break;
        strm.next_in = inBuffer;

        do {
            strm.avail_out = CHUNK_SIZE;
            strm.next_out = outBuffer;
            ret = inflate(&strm, Z_NO_FLUSH);
            if (ret != Z_OK && ret != Z_STREAM_END && ret != Z_BUF_ERROR) {
                break;
            }
            unsigned have = CHUNK_SIZE - strm.avail_out;
            if (fwrite(outBuffer, 1, have, outFile) != have || ferror(outFile)) {
                ret = Z_ERRNO;
                break;
            }
            totalOut += have;
        } while (strm.avail_out == 0);

    } while (ret != Z_STREAM_END);

    free(inBuffer);
    free(outBuffer);
    inflateEnd(&strm);
    fclose(inFile);
    fclose(outFile);

    if (ret == Z_STREAM_END) {
        if (outDecompressedSize) *outDecompressedSize = totalOut;
        return true;
    } else {
        unlink(tempOutputPath);
        return false;
    }
}

bool ValidateT5XFileHeader(const T5XFileHeader* header, uint32_t availableBytes, int* outErrorCode) {
    if (!header) {
        if (outErrorCode) *outErrorCode = FF_ERR_INVALID_PARAMS;
        return false;
    }

    if (availableBytes < sizeof(T5XFileHeader)) {
        if (outErrorCode) *outErrorCode = FF_ERR_BOUNDS_OVERFLOW;
        return false;
    }

    uint32_t soma_blocos = 0;
    for (int i = 0; i < 8; i++) {
        soma_blocos += header->blockSize[i];
    }

    if (header->size > availableBytes) {
        if (outErrorCode) *outErrorCode = FF_ERR_BOUNDS_OVERFLOW;
        return false;
    }

    if (outErrorCode) *outErrorCode = FF_VALID_OK;
    return true;
}

bool FFM_ScanDirectory(const char* folderPath, const char* outTxtPath, const char* outJsonPath) {
    DIR* dir = opendir(folderPath);
    if (!dir) return false;

    FILE* txtReport = fopen(outTxtPath, "w");
    FILE* jsonReport = fopen(outJsonPath, "w");
    if (!txtReport || !jsonReport) {
        if (dir) closedir(dir);
        if (txtReport) fclose(txtReport);
        if (jsonReport) fclose(jsonReport);
        return false;
    }

    fprintf(txtReport, "RELATORIO FASTFILE MANAGER — BO1 ZOMBIES IOS\n====================================\n");
    fprintf(jsonReport, "{\n  \"processed_files\": 0,\n  \"files\": [\n");

    struct dirent* entry;
    bool firstEntry = true;

    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;

        char fullPath[1024];
        snprintf(fullPath, sizeof(fullPath), "%s/%s", folderPath, entry->d_name);

        struct stat st;
        if (stat(fullPath, &st) != 0 || S_ISDIR(st.st_mode)) continue;

        if (!EndsWithFF(fullPath)) {
            continue;
        }

        char tempPath[1024];
        const char* tmpdir = getenv("TMPDIR");
        if (!tmpdir) tmpdir = "/tmp";
        snprintf(tempPath, sizeof(tempPath), "%s/temp_decomp_%lu.bin", tmpdir, (unsigned long)time(NULL));

        uint32_t decompSize = 0;
        int errCode = FF_VALID_OK;

        if (!BO1_ZlibDecompressAlloc(fullPath, tempPath, &decompSize)) {
            errCode = FF_ERR_DECOMPRESS_FAIL;
        } else {
            int fd = open(tempPath, O_RDONLY);
            if (fd >= 0) {
                void* mappedData = mmap(NULL, decompSize, PROT_READ, MAP_PRIVATE, fd, 0);
                close(fd);
                unlink(tempPath);

                if (mappedData == MAP_FAILED) {
                    errCode = FF_ERR_ALLOC_FAILED;
                } else {
                    if (decompSize >= sizeof(T5XFileHeader)) {
                        T5XFileHeader* header = (T5XFileHeader*)mappedData;
                        uint32_t available = decompSize - sizeof(T5XFileHeader);
                        ValidateT5XFileHeader(header, available, &errCode);
                    } else {
                        errCode = FF_ERR_BOUNDS_OVERFLOW;
                    }
                    munmap(mappedData, decompSize);
                }
            } else {
                errCode = FF_ERR_ALLOC_FAILED;
            }
        }

        fprintf(txtReport, "Arquivo: %s | Status Erro: %d\n", entry->d_name, errCode);
        
        if (!firstEntry) fprintf(jsonReport, ",\n");
        fprintf(jsonReport, "    {\n      \"name\": \"%s\",\n      \"error_code\": %d\n    }", entry->d_name, errCode);
        firstEntry = false;
    }

    fprintf(txtReport, "====================================\nFIM DO RELATORIO\n");
    fprintf(jsonReport, "\n  ]\n}\n");

    fclose(txtReport);
    fclose(jsonReport);
    closedir(dir);
    return true;
}
