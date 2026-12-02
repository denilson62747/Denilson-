#include "bo1_zlib.h"
#include "bo1_memory.h"
#include "bo1_fastfile.h"
#include "bo1_ios_import.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void WriteCorruptFile(const char* path, const void* data, size_t len) {
    FILE* f = fopen(path, "wb");
    assert(f != nullptr);
    fwrite(data, 1, len, f);
    fclose(f);
}

int main(void) {
    printf("=== TESTE FASE 8: ZLIB, CRC32, FASTFILE V2, GRAFO DE REFS E IMPORTADOR iOS ===\n");

    // 1. Teste CRC32 e Zlib roundtrip
    const char* sample_text =
        "BO1 Zombies iOS ARM64 Zlib & CRC32 Integrity Check! "
        "BO1 Zombies iOS ARM64 Zlib & CRC32 Integrity Check! "
        "Repeated blocks should compress nicely via RFC 1950/1951.";
    size_t slen = strlen(sample_text) + 1;

    uint32_t crc1 = BO1_CRC32(sample_text, slen);
    uint32_t crc2 = BO1_CRC32(sample_text, slen);
    assert(crc1 != 0 && crc1 == crc2);

    uint8_t comp[512];
    uint8_t decomp[512];
    size_t comp_len = 0, decomp_len = 0;
    assert(BO1_ZlibCompress((const uint8_t*)sample_text, slen, comp, sizeof(comp), &comp_len) == 1);
    assert(comp_len > 6 && comp[0] == 0x78);
    assert(BO1_ZlibDecompress(comp, comp_len, decomp, sizeof(decomp), &decomp_len) == 1);
    assert(decomp_len == slen);
    assert(memcmp(decomp, sample_text, slen) == 0);

    // Corromper payload comprimido deve falhar na descompressão (Adler32 ou stream inválido)
    comp[comp_len / 2] ^= 0xFF;
    assert(BO1_ZlibDecompress(comp, comp_len, decomp, sizeof(decomp), &decomp_len) == 0);
    printf("  [OK] CRC32 + Zlib Compress/Decompress e deteccao de stream corrompido.\n");

    // 2. Inicializar Hunk & DB
    assert(Hunk_Init(32 * 1024 * 1024) == 1);
    DB_Init();

    const char* ff_valid = "/tmp/bo1_p8_valid_zlib.ff";
    assert(DB_CreateSyntheticFastFileEx(ff_valid, "zone_v2_test", 1, nullptr, 0) == 1);

    FastFileValidationResult vres;
    assert(DB_ValidateFastFileHeader(ff_valid, &vres) == 1);
    assert(vres.status == FF_VALID_OK);
    assert(vres.magic == FASTFILE_MAGIC);
    assert(vres.version == FASTFILE_VERSION);
    assert(vres.is_compressed == 1);
    assert(vres.is_synthetic == 1);
    assert(vres.computed_crc32 == vres.expected_crc32);

    FastFileStatus fstat;
    assert(DB_LoadFastFile(ff_valid, &fstat) == 1);
    assert(fstat.loaded == 1);
    assert(fstat.was_compressed == 1);
    assert(fstat.asset_count == 4);
    printf("  [OK] FastFile comprimido em Zlib carregado e verificado por CRC32.\n");

    // 3. Testes negativos do validador de cabeçalho
    assert(DB_ValidateFastFileHeader("/tmp/nao_existe_bo1_p8.ff", &vres) == 0);
    assert(vres.status == FF_ERR_NOT_FOUND);

    // Magic inválido
    FastFileHeader bad_hdr = { 0x12345678, FASTFILE_VERSION, 0, 1, 16, 16 };
    uint8_t buf_bad[64];
    memset(buf_bad, 0, sizeof(buf_bad));
    memcpy(buf_bad, &bad_hdr, sizeof(bad_hdr));
    const char* ff_bad_magic = "/tmp/bo1_p8_bad_magic.ff";
    WriteCorruptFile(ff_bad_magic, buf_bad, sizeof(buf_bad));
    assert(DB_ValidateFastFileHeader(ff_bad_magic, &vres) == 0);
    assert(vres.status == FF_ERR_BAD_MAGIC);

    // Versão incompatível
    FastFileHeader bad_ver = { FASTFILE_MAGIC, 999, 0, 1, 16, 16 };
    memcpy(buf_bad, &bad_ver, sizeof(bad_ver));
    const char* ff_bad_ver = "/tmp/bo1_p8_bad_ver.ff";
    WriteCorruptFile(ff_bad_ver, buf_bad, sizeof(buf_bad));
    assert(DB_ValidateFastFileHeader(ff_bad_ver, &vres) == 0);
    assert(vres.status == FF_ERR_UNSUPPORTED_VERSION);

    // Arquivo truncado
    FastFileHeader trunc_hdr = { FASTFILE_MAGIC, FASTFILE_VERSION, FF_FLAG_HAS_CRC32, 1, 200, 200 };
    const char* ff_trunc = "/tmp/bo1_p8_trunc.ff";
    WriteCorruptFile(ff_trunc, &trunc_hdr, sizeof(trunc_hdr));
    assert(DB_ValidateFastFileHeader(ff_trunc, &vres) == 0);
    assert(vres.status == FF_ERR_BOUNDS_OVERFLOW);

    // CRC32 adulterado em cópia do ff_valid
    FILE* f_in = fopen(ff_valid, "rb");
    assert(f_in != nullptr);
    fseek(f_in, 0, SEEK_END);
    long sz = ftell(f_in);
    rewind(f_in);
    uint8_t* raw_ff = (uint8_t*)malloc((size_t)sz);
    assert(raw_ff != nullptr);
    fread(raw_ff, 1, (size_t)sz, f_in);
    fclose(f_in);
    raw_ff[sizeof(FastFileHeader) + 2] ^= 0x55; // corromper byte no payload
    const char* ff_crc_bad = "/tmp/bo1_p8_crc_bad.ff";
    WriteCorruptFile(ff_crc_bad, raw_ff, (size_t)sz);
    assert(DB_ValidateFastFileHeader(ff_crc_bad, &vres) == 0);
    assert(vres.status == FF_ERR_CRC_MISMATCH);
    free(raw_ff);
    printf("  [OK] Validacao negativa aprovada (NOT_FOUND, BAD_MAGIC, VERSION, BOUNDS, CRC_MISMATCH).\n");

    // 4. Teste do Grafo de Referências Cruzadas (válida, ausente, ciclo)
    assert(DB_RegisterXAsset(ASSET_TYPE_XMODEL, "xmodel/test_p", "P", 2) == 1);
    assert(DB_RegisterXAsset(ASSET_TYPE_MATERIAL, "mc/test_m", "M", 2) == 1);
    assert(DB_RegisterXAsset(ASSET_TYPE_IMAGE, "images/test_i", "I", 2) == 1);
    assert(DB_AddAssetRef(ASSET_TYPE_XMODEL, "xmodel/test_p", ASSET_TYPE_MATERIAL, "mc/test_m") == 1);
    assert(DB_AddAssetRef(ASSET_TYPE_MATERIAL, "mc/test_m", ASSET_TYPE_IMAGE, "images/test_i") == 1);

    uint32_t res_cnt = 0, miss_cnt = 0, cyc_cnt = 0;
    assert(DB_ResolveDependencies(&res_cnt, &miss_cnt, &cyc_cnt) == 1);
    assert(res_cnt == 2 && miss_cnt == 0 && cyc_cnt == 0);

    XAssetRefInfo refs[4];
    assert(DB_GetAssetRefs(ASSET_TYPE_XMODEL, "xmodel/test_p", refs, 4) == 1);
    assert(refs[0].resolved == 1);

    // Inserir referência ausente e depois ciclo
    assert(DB_AddAssetRef(ASSET_TYPE_MATERIAL, "mc/test_m", ASSET_TYPE_IMAGE, "images/missing_tex") == 1);
    assert(DB_ResolveDependencies(&res_cnt, &miss_cnt, &cyc_cnt) == 0);
    assert(miss_cnt == 1);

    assert(DB_AddAssetRef(ASSET_TYPE_IMAGE, "images/test_i", ASSET_TYPE_XMODEL, "xmodel/test_p") == 1);
    assert(DB_ResolveDependencies(&res_cnt, &miss_cnt, &cyc_cnt) == 0);
    assert(cyc_cnt >= 1);
    printf("  [OK] Grafo de referencias cruzadas detectou resolucao, ausencia e ciclos.\n");

    // 5. Teste do Importador iOS Files (cópia + varredura + rejeição de inválido)
    Import_SetDocumentsDirectory("/tmp/bo1_p8_docs_test");
    BO1ImportedFileInfo imp_info;
    assert(Import_CopyLegitimateFastFile(ff_bad_magic, "invalido.ff", &imp_info) == 0);
    assert(Import_CopyLegitimateFastFile(ff_valid, "imported_zone.ff", &imp_info) == 1);
    assert(imp_info.valid_header == 1);
    assert(imp_info.is_compressed == 1);

    BO1ImportedFileInfo scanned[8];
    uint32_t found = Import_ScanZoneDirectory(scanned, 8);
    assert(found >= 1);
    printf("  [OK] Importador iOS Files validou, copiou e escaneou zona importada.\n");

    // Limpeza temporária
    remove(ff_valid);
    remove(ff_bad_magic);
    remove(ff_bad_ver);
    remove(ff_trunc);
    remove(ff_crc_bad);
    remove("/tmp/bo1_p8_docs_test/zone/imported_zone.ff");
    rmdir("/tmp/bo1_p8_docs_test/zone");
    rmdir("/tmp/bo1_p8_docs_test");

    DB_Shutdown();
    Hunk_Shutdown();
    printf("=== SUCESSO: TESTE FASTFILE V2 & INTEGRIDADE PASSOU! ===\n");
    return 0;
}
