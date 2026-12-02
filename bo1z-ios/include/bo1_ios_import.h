#pragma once

#include "bo1_fastfile.h"
#include <stdint.h>
#include <stddef.h>

// ============================================================================
// BO1 Zombies iOS — Legal User FastFile Importer (iOS Files Integration)
// Permite importar arquivos .ff legalmente obtidos pelo usuário sem distribuir
// nenhum dado proprietário no pacote do aplicativo.
// ============================================================================

#ifdef __cplusplus
extern "C" {
#endif

#define MAX_IMPORTED_ZONES 16

typedef struct {
    char filename[64];
    char filepath[256];
    uint32_t file_size;
    uint32_t version;
    uint32_t asset_count;
    int valid_header;
    int is_synthetic;
    int is_compressed;
    char status_message[128];
} BO1ImportedFileInfo;

void Import_SetDocumentsDirectory(const char* docs_dir);
void Import_GetZoneDirectory(char* out_dir, size_t max_len);

int  Import_InspectFastFile(const char* filepath, BO1ImportedFileInfo* out_info);
int  Import_CopyLegitimateFastFile(const char* src_filepath, const char* target_filename, BO1ImportedFileInfo* out_info);
uint32_t Import_ScanZoneDirectory(BO1ImportedFileInfo* out_list, uint32_t max_items);

#ifdef __cplusplus
}
#endif
