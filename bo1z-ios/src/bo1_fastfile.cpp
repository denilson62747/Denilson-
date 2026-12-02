#include "bo1_fastfile.h"
#include "bo1_memory.h"
#include "bo1_zlib.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static XAssetEntry s_assetTable[MAX_FASTFILE_ASSETS];
static uint32_t s_assetCount = 0;
static XAssetRefLink s_refTable[MAX_ASSET_REFS];
static uint32_t s_refCount = 0;
static int s_dbInitialized = 0;

const char* DB_AssetTypeName(XAssetType type) {
    switch (type) {
        case ASSET_TYPE_PHYSPRESET:       return "physpreset";
        case ASSET_TYPE_PHYS_CONSTRAINTS: return "physconstraints";
        case ASSET_TYPE_DESTRUCTIBLEDEF:  return "destructibledef";
        case ASSET_TYPE_XANIMPARTS:       return "xanim";
        case ASSET_TYPE_XMODEL:           return "xmodel";
        case ASSET_TYPE_MATERIAL:         return "material";
        case ASSET_TYPE_TECHNIQUE_SET:    return "techset";
        case ASSET_TYPE_IMAGE:            return "image";
        case ASSET_TYPE_SOUND:            return "sound";
        case ASSET_TYPE_SOUND_PATCH:      return "soundpatch";
        case ASSET_TYPE_CLIPMAP_SP:       return "clipmap_sp";
        case ASSET_TYPE_CLIPMAP_MP:       return "clipmap_mp";
        case ASSET_TYPE_GAMEWORLD_SP:     return "gameworld_sp";
        case ASSET_TYPE_GAMEWORLD_MP:     return "gameworld_mp";
        case ASSET_TYPE_MAP_ENTS:         return "map_ents";
        case ASSET_TYPE_RAWFILE:          return "rawfile";
        case ASSET_TYPE_STRINGTABLE:      return "stringtable";
        default:                          return "unknown";
    }
}

void DB_Init(void) {
    memset((void*)s_assetTable, 0, sizeof(s_assetTable));
    memset((void*)s_refTable, 0, sizeof(s_refTable));
    s_assetCount = 0;
    s_refCount = 0;
    s_dbInitialized = 1;
    printf("[BO1 FASTFILE] Asset Database (DB) inicializada (Capacidade: %d assets, %d refs).\n",
           MAX_FASTFILE_ASSETS, MAX_ASSET_REFS);
}

void DB_Shutdown(void) {
    s_assetCount = 0;
    s_refCount = 0;
    s_dbInitialized = 0;
    printf("[BO1 FASTFILE] Asset Database finalizada.\n");
}

uint32_t DB_GetAssetCount(void) {
    return s_assetCount;
}

static int FindAssetIndex(XAssetType type, const char* name) {
    if (!s_dbInitialized || !name) return -1;
    for (uint32_t i = 0; i < s_assetCount; i++) {
        if (s_assetTable[i].type == (uint32_t)type && s_assetTable[i].name != nullptr) {
            if (strcmp(s_assetTable[i].name.get(), name) == 0) {
                return (int)i;
            }
        }
    }
    return -1;
}

int DB_RegisterXAsset(XAssetType type, const char* name, const void* data, uint32_t data_size) {
    if (!s_dbInitialized || !name || s_assetCount >= MAX_FASTFILE_ASSETS) {
        return 0;
    }
    if ((uint32_t)type >= (uint32_t)ASSET_TYPE_COUNT) {
        return 0;
    }

    int existing = FindAssetIndex(type, name);
    if (existing >= 0) {
        if (data && data_size > 0 && data_size <= s_assetTable[existing].data_size && s_assetTable[existing].header != nullptr) {
            memcpy(s_assetTable[existing].header.get(), data, data_size);
        }
        return 1;
    }

    size_t name_len = strlen(name) + 1;
    char* hunk_name = (char*)Hunk_AllocLow((int)name_len, "XAssetName");
    if (!hunk_name) return 0;
    memcpy(hunk_name, name, name_len);

    void* hunk_payload = nullptr;
    if (data && data_size > 0) {
        hunk_payload = Hunk_AllocLow((int)data_size, "XAssetPayload");
        if (!hunk_payload) return 0;
        memcpy(hunk_payload, data, data_size);
    }

    XAssetEntry* entry = &s_assetTable[s_assetCount++];
    entry->type = (uint32_t)type;
    entry->name = hunk_name;
    entry->header = hunk_payload;
    entry->data_size = data_size;
    return 1;
}

int DB_FindXAsset(XAssetType type, const char* name, XAssetEntry* out_entry) {
    int idx = FindAssetIndex(type, name);
    if (idx < 0) return 0;
    if (out_entry) {
        *out_entry = s_assetTable[idx];
    }
    return 1;
}

int DB_AddAssetRef(XAssetType parent_type, const char* parent_name,
                   XAssetType child_type, const char* child_name) {
    if (!s_dbInitialized || !parent_name || !child_name || s_refCount >= MAX_ASSET_REFS) {
        return 0;
    }
    int pidx = FindAssetIndex(parent_type, parent_name);
    if (pidx < 0) return 0;

    // Evitar duplicatas exatas
    for (uint32_t i = 0; i < s_refCount; i++) {
        if (s_refTable[i].parent_idx == (uint32_t)pidx &&
            s_refTable[i].child_type == (uint32_t)child_type &&
            s_refTable[i].child_name != nullptr &&
            strcmp(s_refTable[i].child_name.get(), child_name) == 0) {
            return 1;
        }
    }

    size_t clen = strlen(child_name) + 1;
    char* hunk_cname = (char*)Hunk_AllocLow((int)clen, "XAssetRefName");
    if (!hunk_cname) return 0;
    memcpy(hunk_cname, child_name, clen);

    XAssetRefLink* ref = &s_refTable[s_refCount++];
    ref->parent_idx = (uint32_t)pidx;
    ref->child_type = (uint32_t)child_type;
    ref->child_name = hunk_cname;
    ref->resolved_idx = FindAssetIndex(child_type, child_name);
    return 1;
}

static int HasCycleDFS(uint32_t node_idx, uint8_t* color) {
    if (node_idx >= s_assetCount) return 0;
    if (color[node_idx] == 1) return 1; // Aresta de retorno = ciclo!
    if (color[node_idx] == 2) return 0;

    color[node_idx] = 1;
    for (uint32_t i = 0; i < s_refCount; i++) {
        if (s_refTable[i].parent_idx == node_idx && s_refTable[i].resolved_idx >= 0) {
            if (HasCycleDFS((uint32_t)s_refTable[i].resolved_idx, color)) {
                return 1;
            }
        }
    }
    color[node_idx] = 2;
    return 0;
}

int DB_ResolveDependencies(uint32_t* out_resolved, uint32_t* out_missing, uint32_t* out_cycles) {
    if (!s_dbInitialized) return 0;

    uint32_t resolved = 0;
    uint32_t missing = 0;
    for (uint32_t i = 0; i < s_refCount; i++) {
        const char* cname = s_refTable[i].child_name.get();
        int idx = FindAssetIndex((XAssetType)s_refTable[i].child_type, cname);
        s_refTable[i].resolved_idx = idx;
        if (idx >= 0) resolved++;
        else missing++;
    }

    uint32_t cycles = 0;
    if (s_assetCount > 0) {
        uint8_t* color = (uint8_t*)calloc(s_assetCount, sizeof(uint8_t));
        if (color) {
            for (uint32_t i = 0; i < s_assetCount; i++) {
                if (color[i] == 0 && HasCycleDFS(i, color)) {
                    cycles++;
                }
            }
            free(color);
        }
    }

    if (out_resolved) *out_resolved = resolved;
    if (out_missing) *out_missing = missing;
    if (out_cycles) *out_cycles = cycles;
    return (missing == 0 && cycles == 0) ? 1 : 0;
}

uint32_t DB_GetAssetRefs(XAssetType parent_type, const char* parent_name,
                         XAssetRefInfo* out_refs, uint32_t max_refs) {
    int pidx = FindAssetIndex(parent_type, parent_name);
    if (pidx < 0) return 0;
    uint32_t count = 0;
    for (uint32_t i = 0; i < s_refCount; i++) {
        if (s_refTable[i].parent_idx == (uint32_t)pidx) {
            if (out_refs && count < max_refs) {
                out_refs[count].child_type = (XAssetType)s_refTable[i].child_type;
                memset(out_refs[count].child_name, 0, 64);
                if (s_refTable[i].child_name != nullptr) {
                    strncpy(out_refs[count].child_name, s_refTable[i].child_name.get(), 63);
                }
                out_refs[count].resolved = (s_refTable[i].resolved_idx >= 0) ? 1 : 0;
            }
            count++;
        }
    }
    return count;
}

// ============================================================================
// Validação Rígida de Cabeçalhos, Versões e CRC32
// ============================================================================

int DB_ValidateFastFileHeader(const char* filepath, FastFileValidationResult* out_result) {
    if (!out_result) return 0;
    memset(out_result, 0, sizeof(FastFileValidationResult));

    if (!filepath || !filepath[0]) {
        out_result->status = FF_ERR_NOT_FOUND;
        snprintf(out_result->message, sizeof(out_result->message), "Caminho de FastFile vazio.");
        return 0;
    }

    FILE* fp = fopen(filepath, "rb");
    if (!fp) {
        out_result->status = FF_ERR_NOT_FOUND;
        snprintf(out_result->message, sizeof(out_result->message), "Arquivo nao encontrado.");
        return 0;
    }

    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        out_result->status = FF_ERR_IO;
        snprintf(out_result->message, sizeof(out_result->message), "Falha ao medir tamanho do arquivo.");
        return 0;
    }
    long fsize_long = ftell(fp);
    rewind(fp);

    if (fsize_long < (long)sizeof(FastFileHeader)) {
        fclose(fp);
        out_result->status = FF_ERR_IO;
        out_result->file_size = fsize_long > 0 ? (uint32_t)fsize_long : 0;
        snprintf(out_result->message, sizeof(out_result->message), "Arquivo menor que cabeçalho FastFile (24 bytes).");
        return 0;
    }

    uint32_t file_size = (uint32_t)fsize_long;
    out_result->file_size = file_size;

    FastFileHeader header;
    if (fread(&header, sizeof(header), 1, fp) != 1) {
        fclose(fp);
        out_result->status = FF_ERR_IO;
        snprintf(out_result->message, sizeof(out_result->message), "Erro ao ler cabeçalho binario.");
        return 0;
    }

    out_result->magic = header.magic;
    out_result->version = header.version;
    out_result->flags = header.flags;
    out_result->asset_count = header.asset_count;
    out_result->compressed_size = header.compressed_size;
    out_result->uncompressed_size = header.uncompressed_size;
    out_result->is_synthetic = (header.flags & FF_FLAG_SYNTHETIC) ? 1 : 0;
    out_result->is_compressed = (header.flags & FF_FLAG_ZLIB_COMPRESSED) ? 1 : 0;

    if (header.magic != FASTFILE_MAGIC && header.magic != FASTFILE_MAGIC_UNSIGNED) {
        fclose(fp);
        out_result->status = FF_ERR_BAD_MAGIC;
        snprintf(out_result->message, sizeof(out_result->message),
                 "Magic invalido: 0x%08X (esperado TAff 0x%08X)", header.magic, FASTFILE_MAGIC);
        return 0;
    }

    if (header.version != FASTFILE_VERSION) {
        fclose(fp);
        out_result->status = FF_ERR_UNSUPPORTED_VERSION;
        snprintf(out_result->message, sizeof(out_result->message),
                 "Versao incompatível: %u (esperado %u)", header.version, FASTFILE_VERSION);
        return 0;
    }

    if (header.asset_count > MAX_FASTFILE_ASSETS ||
        header.uncompressed_size == 0 ||
        header.uncompressed_size > MAX_FASTFILE_PAYLOAD ||
        header.compressed_size > MAX_FASTFILE_PAYLOAD) {
        fclose(fp);
        out_result->status = FF_ERR_BOUNDS_OVERFLOW;
        snprintf(out_result->message, sizeof(out_result->message),
                 "Limites de payload/assets excedidos (assets=%u, comp=%u, uncomp=%u).",
                 header.asset_count, header.compressed_size, header.uncompressed_size);
        return 0;
    }

    uint32_t expected_min_size = (uint32_t)sizeof(FastFileHeader) + header.compressed_size +
                                 ((header.flags & FF_FLAG_HAS_CRC32) ? 4u : 0u);
    if (file_size < expected_min_size) {
        fclose(fp);
        out_result->status = FF_ERR_BOUNDS_OVERFLOW;
        snprintf(out_result->message, sizeof(out_result->message),
                 "Arquivo truncado (%u bytes < esperado %u bytes).", file_size, expected_min_size);
        return 0;
    }

    if (header.flags & FF_FLAG_HAS_CRC32) {
        uint8_t* buf = (uint8_t*)malloc(header.compressed_size);
        if (!buf) {
            fclose(fp);
            out_result->status = FF_ERR_IO;
            return 0;
        }
        if (fread(buf, header.compressed_size, 1, fp) != 1 ||
            fread(&out_result->expected_crc32, sizeof(uint32_t), 1, fp) != 1) {
            free(buf);
            fclose(fp);
            out_result->status = FF_ERR_IO;
            snprintf(out_result->message, sizeof(out_result->message), "Falha ao ler payload/CRC32.");
            return 0;
        }
        out_result->computed_crc32 = BO1_CRC32(buf, header.compressed_size);
        free(buf);

        if (out_result->computed_crc32 != out_result->expected_crc32) {
            fclose(fp);
            out_result->status = FF_ERR_CRC_MISMATCH;
            snprintf(out_result->message, sizeof(out_result->message),
                     "CRC32 divergente: calc=0x%08X esp=0x%08X",
                     out_result->computed_crc32, out_result->expected_crc32);
            return 0;
        }
    }

    fclose(fp);
    out_result->status = FF_VALID_OK;
    snprintf(out_result->message, sizeof(out_result->message),
             "Cabecalho valido (TAff v%u, %u assets, %s).",
             header.version, header.asset_count,
             out_result->is_compressed ? "ZLIB" : "RAW");
    return 1;
}

// ============================================================================
// Geradores de FastFiles Sintéticos (Comprimidos ou Raw + CRC32)
// ============================================================================

int DB_CreateSyntheticFastFileEx(const char* output_path, const char* zone_name,
                                 int enable_zlib, const uint8_t* custom_payload, uint32_t custom_len) {
    if (!output_path || !zone_name) return 0;

    uint8_t* raw_stream = nullptr;
    uint32_t raw_size = 0;
    uint32_t asset_count = 0;

    if (custom_payload && custom_len >= sizeof(uint32_t)) {
        // custom_payload inicia com uint32_t asset_count seguido dos registros [type, name[64], psize, data]
        memcpy(&asset_count, custom_payload, sizeof(uint32_t));
        raw_size = custom_len - (uint32_t)sizeof(uint32_t);
        raw_stream = (uint8_t*)malloc(raw_size);
        if (!raw_stream) return 0;
        memcpy(raw_stream, custom_payload + sizeof(uint32_t), raw_size);
    } else {
        const char* sample_assets[][3] = {
            { "rawfile", "scripts/sp/mod_init.gsc", "main() { level.zombie_round = 1; }" },
            { "material", "mc/mtl_zombie_prototype", "techset: custom_zombie; diffuse: mtl_zombie_col.tga" },
            { "image", "images/zombie_diffuse", "DXT5_TEXTURE_RAW_PAYLOAD_SIMULATED" },
            { "stringtable", "stringtables/zombie_perks.csv", "id,name,cost\n1,Juggernog,2500\n2,SpeedCola,3000\n3,QuickRevive,1500" }
        };
        asset_count = 4;

        for (uint32_t i = 0; i < asset_count; i++) {
            raw_size += (uint32_t)sizeof(uint32_t) + 64u + (uint32_t)sizeof(uint32_t) +
                        (uint32_t)strlen(sample_assets[i][2]) + 1u;
        }
        raw_stream = (uint8_t*)malloc(raw_size);
        if (!raw_stream) return 0;

        size_t off = 0;
        for (uint32_t i = 0; i < asset_count; i++) {
            uint32_t type = ASSET_TYPE_RAWFILE;
            if (strcmp(sample_assets[i][0], "material") == 0) type = ASSET_TYPE_MATERIAL;
            else if (strcmp(sample_assets[i][0], "image") == 0) type = ASSET_TYPE_IMAGE;
            else if (strcmp(sample_assets[i][0], "stringtable") == 0) type = ASSET_TYPE_STRINGTABLE;

            memcpy(raw_stream + off, &type, sizeof(uint32_t)); off += sizeof(uint32_t);
            char name_buf[64];
            memset(name_buf, 0, sizeof(name_buf));
            strncpy(name_buf, sample_assets[i][1], 63);
            memcpy(raw_stream + off, name_buf, 64); off += 64;

            uint32_t psize = (uint32_t)strlen(sample_assets[i][2]) + 1;
            memcpy(raw_stream + off, &psize, sizeof(uint32_t)); off += sizeof(uint32_t);
            memcpy(raw_stream + off, sample_assets[i][2], psize); off += psize;
        }
    }

    uint8_t* write_buf = raw_stream;
    uint32_t write_size = raw_size;
    uint32_t flags = FF_FLAG_SYNTHETIC | FF_FLAG_HAS_CRC32;
    uint8_t* comp_buf = nullptr;

    if (enable_zlib) {
        size_t comp_cap = raw_size + (raw_size / 4) + 128;
        comp_buf = (uint8_t*)malloc(comp_cap);
        size_t comp_len = 0;
        if (comp_buf && BO1_ZlibCompress(raw_stream, raw_size, comp_buf, comp_cap, &comp_len)) {
            write_buf = comp_buf;
            write_size = (uint32_t)comp_len;
            flags |= FF_FLAG_ZLIB_COMPRESSED;
        } else {
            free(comp_buf);
            comp_buf = nullptr;
        }
    }

    FILE* fp = fopen(output_path, "wb");
    if (!fp) {
        fprintf(stderr, "[BO1 FASTFILE] Erro ao criar arquivo FastFile sintetico em \"%s\"\n", output_path);
        free(comp_buf);
        free(raw_stream);
        return 0;
    }

    FastFileHeader header;
    header.magic = FASTFILE_MAGIC;
    header.version = FASTFILE_VERSION;
    header.flags = flags;
    header.asset_count = asset_count;
    header.compressed_size = write_size;
    header.uncompressed_size = raw_size;

    uint32_t crc = BO1_CRC32(write_buf, write_size);

    fwrite(&header, sizeof(header), 1, fp);
    fwrite(write_buf, write_size, 1, fp);
    fwrite(&crc, sizeof(uint32_t), 1, fp);
    fclose(fp);

    printf("[BO1 FASTFILE] FastFile Sintetico \"%s\" gerado (%u assets, raw=%u B, disk=%u B, %s, CRC=0x%08X).\n",
           output_path, asset_count, raw_size, write_size,
           (flags & FF_FLAG_ZLIB_COMPRESSED) ? "ZLIB" : "RAW", crc);

    free(comp_buf);
    free(raw_stream);
    return 1;
}

int DB_CreateSyntheticFastFile(const char* output_path, const char* zone_name) {
    return DB_CreateSyntheticFastFileEx(output_path, zone_name, 0, nullptr, 0);
}

// ============================================================================
// Carregamento de FastFile com Descompressão Zlib e Registro no Hunk
// ============================================================================

int DB_LoadFastFile(const char* filepath, FastFileStatus* out_status) {
    if (out_status) {
        memset(out_status, 0, sizeof(FastFileStatus));
    }
    if (!filepath || !filepath[0]) return 0;

    FastFileValidationResult vres;
    if (!DB_ValidateFastFileHeader(filepath, &vres)) {
        if (out_status) {
            out_status->validation_status = vres.status;
        }
        if (vres.status == FF_ERR_NOT_FOUND) {
            printf("[BO1 FASTFILE] Arquivo FastFile \"%s\" nao encontrado no dispositivo (Aguardando arquivos do usuario).\n", filepath);
        } else {
            fprintf(stderr, "[BO1 FASTFILE] Rejeitado \"%s\": %s\n", filepath, vres.message);
        }
        return 0;
    }

    FILE* fp = fopen(filepath, "rb");
    if (!fp) return 0;

    FastFileHeader header;
    if (fread(&header, sizeof(header), 1, fp) != 1) {
        fclose(fp);
        return 0;
    }

    uint8_t* disk_buf = (uint8_t*)malloc(header.compressed_size);
    if (!disk_buf) {
        fclose(fp);
        return 0;
    }
    if (fread(disk_buf, header.compressed_size, 1, fp) != 1) {
        free(disk_buf);
        fclose(fp);
        return 0;
    }
    fclose(fp);

    uint8_t* raw_stream = disk_buf;
    uint8_t* decomp_buf = nullptr;

    if (header.flags & FF_FLAG_ZLIB_COMPRESSED) {
        decomp_buf = (uint8_t*)malloc(header.uncompressed_size);
        size_t decomp_len = 0;
        if (!decomp_buf ||
            !BO1_ZlibDecompress(disk_buf, header.compressed_size, decomp_buf, header.uncompressed_size, &decomp_len) ||
            decomp_len != header.uncompressed_size) {
            fprintf(stderr, "[BO1 FASTFILE] Falha na descompressao zlib de \"%s\".\n", filepath);
            free(decomp_buf);
            free(disk_buf);
            if (out_status) out_status->validation_status = FF_ERR_DECOMPRESS_FAIL;
            return 0;
        }
        raw_stream = decomp_buf;
    }

    printf("[BO1 FASTFILE] Carregando FastFile: \"%s\" (Versao: %u, Assets: %u, Raw: %u B, %s)...\n",
           filepath, header.version, header.asset_count, header.uncompressed_size,
           (header.flags & FF_FLAG_ZLIB_COMPRESSED) ? "ZLIB" : "RAW");

    hunkUsed_t stats_before, stats_after;
    size_t total_mem = 0;
    Hunk_GetStats(&stats_before, &total_mem);

    uint32_t loaded_count = 0;
    size_t off = 0;
    for (uint32_t i = 0; i < header.asset_count; i++) {
        if (off + sizeof(uint32_t) + 64u + sizeof(uint32_t) > header.uncompressed_size) break;

        uint32_t type = 0;
        memcpy(&type, raw_stream + off, sizeof(uint32_t));
        off += sizeof(uint32_t);

        char name_buf[64];
        memcpy(name_buf, raw_stream + off, 64);
        name_buf[63] = '\0';
        off += 64;

        uint32_t psize = 0;
        memcpy(&psize, raw_stream + off, sizeof(uint32_t));
        off += sizeof(uint32_t);

        if (psize > header.uncompressed_size - off) break;

        if (DB_RegisterXAsset((XAssetType)type, name_buf, raw_stream + off, psize)) {
            loaded_count++;
        }
        off += psize;
    }

    free(decomp_buf);
    free(disk_buf);

    Hunk_GetStats(&stats_after, &total_mem);

    if (out_status) {
        out_status->loaded = 1;
        strncpy(out_status->fastfile_name, filepath, 63);
        out_status->asset_count = loaded_count;
        out_status->uncompressed_bytes = header.uncompressed_size;
        out_status->hunk_bytes_consumed = (size_t)(stats_after.permanent - stats_before.permanent);
        out_status->crc32 = vres.computed_crc32;
        out_status->was_compressed = vres.is_compressed;
        out_status->is_synthetic = vres.is_synthetic;
        out_status->validation_status = FF_VALID_OK;
    }

    printf("[BO1 FASTFILE] FastFile carregado com sucesso: %u assets integrados ao Hunk (%zu bytes).\n",
           loaded_count, (size_t)(stats_after.permanent - stats_before.permanent));
    return 1;
}

void DB_UnloadFastFile(const char* fastfile_name) {
    (void)fastfile_name;
    memset((void*)s_assetTable, 0, sizeof(s_assetTable));
    memset((void*)s_refTable, 0, sizeof(s_refTable));
    s_assetCount = 0;
    s_refCount = 0;
}

uint32_t DB_GetRefCount(void) {
    return s_refCount;
}

void DB_TruncateRefs(uint32_t saved_count) {
    if (saved_count < s_refCount) {
        for (uint32_t i = saved_count; i < s_refCount; i++) {
            memset((void*)&s_refTable[i], 0, sizeof(XAssetRefLink));
        }
        s_refCount = saved_count;
    }
}
