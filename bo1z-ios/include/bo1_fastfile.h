#pragma once

#include "bo1_types.h"
#include "bo1_ptr32.h"
#include <stdint.h>
#include <stddef.h>

// ============================================================================
// BO1 Zombies iOS — FastFile (.ff) Loader, Validator & Asset Reference Graph
// Especificação baseada em formatos documentados/reconstruídos (Fase 8)
// ============================================================================

#define FASTFILE_MAGIC          0x54416666 // "TAff" (Treyarch FastFile assinado/padrão)
#define FASTFILE_MAGIC_UNSIGNED 0x54416675 // "TAffu" truncado -> "TAfu" (unsigned mod container)
#define FASTFILE_VERSION        0x01A1     // 417 (BO1 PC/Console documentado)
#define MAX_FASTFILE_ASSETS     4096
#define MAX_ASSET_REFS          2048
#define MAX_FASTFILE_PAYLOAD    (64u * 1024u * 1024u) // Limite seguro de 64 MB por zona

// Flags de FastFile
#define FF_FLAG_NONE            0u
#define FF_FLAG_SYNTHETIC       (1u << 0)
#define FF_FLAG_ZLIB_COMPRESSED (1u << 1)
#define FF_FLAG_HAS_CRC32       (1u << 2)

#ifdef __cplusplus
extern "C" {
#endif

// Categorias de Assets do Motor (XAssetType)
typedef enum {
    ASSET_TYPE_PHYSPRESET = 0,
    ASSET_TYPE_PHYS_CONSTRAINTS = 1,
    ASSET_TYPE_DESTRUCTIBLEDEF = 2,
    ASSET_TYPE_XANIMPARTS = 3,
    ASSET_TYPE_XMODEL = 4,
    ASSET_TYPE_MATERIAL = 5,
    ASSET_TYPE_TECHNIQUE_SET = 6,
    ASSET_TYPE_IMAGE = 7,
    ASSET_TYPE_SOUND = 8,
    ASSET_TYPE_SOUND_PATCH = 9,
    ASSET_TYPE_CLIPMAP_SP = 10,
    ASSET_TYPE_CLIPMAP_MP = 11,
    ASSET_TYPE_GAMEWORLD_SP = 12,
    ASSET_TYPE_GAMEWORLD_MP = 13,
    ASSET_TYPE_MAP_ENTS = 14,
    ASSET_TYPE_RAWFILE = 15,
    ASSET_TYPE_STRINGTABLE = 16,
    ASSET_TYPE_COUNT = 17
} XAssetType;

typedef enum {
    FF_VALID_OK = 0,
    FF_ERR_NOT_FOUND = 1,
    FF_ERR_IO = 2,
    FF_ERR_BAD_MAGIC = 3,
    FF_ERR_UNSUPPORTED_VERSION = 4,
    FF_ERR_BOUNDS_OVERFLOW = 5,
    FF_ERR_CRC_MISMATCH = 6,
    FF_ERR_DECOMPRESS_FAIL = 7
} FFValidationStatus;

#pragma pack(push, 4)

// Cabeçalho binário do FastFile (24 bytes)
struct FastFileHeader {
    uint32_t magic;              // "TAff" (0x54416666)
    uint32_t version;            // 417 (0x01A1)
    uint32_t flags;              // Flags e propriedades (sintético, zlib, crc32)
    uint32_t asset_count;        // Quantidade de assets contidos
    uint32_t compressed_size;    // Tamanho do payload comprimido
    uint32_t uncompressed_size;  // Tamanho descompactado na memória
};

// Entrada de Asset no Registro Global (16 bytes em ARM64 via ArenaPtr)
struct XAssetEntry {
    uint32_t type;                     // XAssetType (4 bytes)
    ArenaPtr<const char> name;         // Nome do asset (4 bytes no ARM64 com ArenaPtr)
    ArenaPtr<void> header;             // Ponteiro para o payload no Hunk (4 bytes)
    uint32_t data_size;                // Tamanho em bytes dos dados (4 bytes)
};

// Link de referência cruzada entre assets armazenado na Arena Hunk (16 bytes)
struct XAssetRefLink {
    uint32_t parent_idx;               // Índice em s_assetTable (4 bytes)
    uint32_t child_type;               // XAssetType do destino (4 bytes)
    ArenaPtr<const char> child_name;   // Nome esperado do destino (4 bytes)
    int32_t resolved_idx;              // Índice resolvido ou -1 se ausente (4 bytes)
};

#pragma pack(pop)

static_assert(sizeof(FastFileHeader) == 24, "FastFileHeader deve ter exatamente 24 bytes");
static_assert(sizeof(XAssetEntry) == 16, "XAssetEntry deve ter exatamente 16 bytes");
static_assert(sizeof(XAssetRefLink) == 16, "XAssetRefLink deve ter exatamente 16 bytes");

typedef struct {
    FFValidationStatus status;
    uint32_t magic;
    uint32_t version;
    uint32_t flags;
    uint32_t asset_count;
    uint32_t compressed_size;
    uint32_t uncompressed_size;
    uint32_t file_size;
    uint32_t computed_crc32;
    uint32_t expected_crc32;
    int is_synthetic;
    int is_compressed;
    char message[128];
} FastFileValidationResult;

typedef struct {
    int loaded;
    char fastfile_name[64];
    uint32_t asset_count;
    size_t uncompressed_bytes;
    size_t hunk_bytes_consumed;
    uint32_t crc32;
    int was_compressed;
    int is_synthetic;
    FFValidationStatus validation_status;
} FastFileStatus;

typedef struct {
    XAssetType child_type;
    char child_name[64];
    int32_t resolved;
} XAssetRefInfo;

// API Principal do FastFile & Banco de Assets
void DB_Init(void);
void DB_Shutdown(void);
int  DB_ValidateFastFileHeader(const char* filepath, FastFileValidationResult* out_result);
int  DB_LoadFastFile(const char* filepath, FastFileStatus* out_status);
void DB_UnloadFastFile(const char* fastfile_name);
int  DB_FindXAsset(XAssetType type, const char* name, XAssetEntry* out_entry);
int  DB_RegisterXAsset(XAssetType type, const char* name, const void* data, uint32_t data_size);
uint32_t DB_GetAssetCount(void);
const char* DB_AssetTypeName(XAssetType type);

// Sistema de Referências Cruzadas entre Assets (Fase 8)
int  DB_AddAssetRef(XAssetType parent_type, const char* parent_name,
                    XAssetType child_type, const char* child_name);
int  DB_ResolveDependencies(uint32_t* out_resolved, uint32_t* out_missing, uint32_t* out_cycles);
uint32_t DB_GetAssetRefs(XAssetType parent_type, const char* parent_name,
                         XAssetRefInfo* out_refs, uint32_t max_refs);
uint32_t DB_GetRefCount(void);
void     DB_TruncateRefs(uint32_t saved_count);

// Geradores de FastFiles Sintéticos Independentes (Zero violação de direitos autorais)
int  DB_CreateSyntheticFastFile(const char* output_path, const char* zone_name);
int  DB_CreateSyntheticFastFileEx(const char* output_path, const char* zone_name,
                                  int enable_zlib, const uint8_t* custom_payload, uint32_t custom_len);

#ifdef __cplusplus
}
#endif
