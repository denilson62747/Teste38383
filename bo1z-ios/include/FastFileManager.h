#ifndef FastFileManager_h
#define FastFileManager_h
#include <stdint.h>
#include <stdbool.h>

#define FF_VALID_OK                 0
#define FF_ERR_INVALID_PARAMS       1
#define FF_ERR_FILE_NOT_FOUND       2
#define FF_ERR_BAD_MAGIC            3
#define FF_ERR_UNSUPPORTED_VERSION  4
#define FF_ERR_BOUNDS_OVERFLOW      5
#define FF_ERR_ALLOC_FAILED         6
#define FF_ERR_DECOMPRESS_FAIL      7

#pragma pack(push, 1)
struct T5XFileHeader {
    uint32_t size;
    uint32_t externalSize;
    uint32_t blockSize[8];
};

struct XAssetList {
    uint32_t stringCount;
    uint32_t stringsPtr;
    uint32_t assetCount;
    uint32_t assetsPtr;
};
#pragma pack(pop)

typedef struct {
    char filePath[512];
    bool isValid;
    int errorCode;
    uint32_t fileSize;
    uint32_t decompressedSize;
    uint32_t assetCount;
} FFScanResult;

#ifdef __cplusplus
extern "C" {
#endif

bool FFM_ScanDirectory(const char* folderPath, const char* outTxtPath, const char* outJsonPath);

bool BO1_ZlibDecompressAlloc(const char* inputFilePath, const char* tempOutputPath, uint32_t* outDecompressedSize);

bool ValidateT5XFileHeader(const T5XFileHeader* header, uint32_t availableBytes, int* outErrorCode);

#ifdef __cplusplus
}
#endif
#endif
