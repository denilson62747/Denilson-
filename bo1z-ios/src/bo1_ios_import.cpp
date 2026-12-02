#include "bo1_ios_import.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#include <errno.h>

static char s_docsDir[256] = "";

static int EnsureDirectoryExists(const char* path) {
    if (!path || !path[0]) return 0;
    if (mkdir(path, 0755) == 0 || errno == EEXIST) return 1;
    return 0;
}

void Import_SetDocumentsDirectory(const char* docs_dir) {
    if (!docs_dir) {
        s_docsDir[0] = '\0';
        return;
    }
    strncpy(s_docsDir, docs_dir, sizeof(s_docsDir) - 1);
    s_docsDir[sizeof(s_docsDir) - 1] = '\0';
}

void Import_GetZoneDirectory(char* out_dir, size_t max_len) {
    if (!out_dir || max_len == 0) return;
    if (s_docsDir[0]) {
        snprintf(out_dir, max_len, "%s/zone", s_docsDir);
    } else {
        snprintf(out_dir, max_len, "zone");
    }
}

int Import_InspectFastFile(const char* filepath, BO1ImportedFileInfo* out_info) {
    if (!out_info) return 0;
    memset(out_info, 0, sizeof(BO1ImportedFileInfo));
    if (!filepath || !filepath[0]) return 0;

    strncpy(out_info->filepath, filepath, sizeof(out_info->filepath) - 1);
    const char* slash = strrchr(filepath, '/');
    strncpy(out_info->filename, slash ? (slash + 1) : filepath, sizeof(out_info->filename) - 1);

    FastFileValidationResult vres;
    int valid = DB_ValidateFastFileHeader(filepath, &vres);
    out_info->file_size = vres.file_size;
    out_info->version = vres.version;
    out_info->asset_count = vres.asset_count;
    out_info->valid_header = valid;
    out_info->is_synthetic = vres.is_synthetic;
    out_info->is_compressed = vres.is_compressed;
    strncpy(out_info->status_message, vres.message, sizeof(out_info->status_message) - 1);
    return valid;
}

int Import_CopyLegitimateFastFile(const char* src_filepath, const char* target_filename, BO1ImportedFileInfo* out_info) {
    BO1ImportedFileInfo check;
    if (!Import_InspectFastFile(src_filepath, &check)) {
        if (out_info) *out_info = check;
        fprintf(stderr, "[BO1 IMPORT] Importacao recusada para \"%s\": %s\n",
                src_filepath ? src_filepath : "(null)", check.status_message);
        return 0;
    }

    if (s_docsDir[0]) {
        EnsureDirectoryExists(s_docsDir);
    }
    char zone_dir[320];
    Import_GetZoneDirectory(zone_dir, sizeof(zone_dir));
    if (!EnsureDirectoryExists(zone_dir)) {
        return 0;
    }

    const char* name = (target_filename && target_filename[0]) ? target_filename : check.filename;
    char dst_path[512];
    snprintf(dst_path, sizeof(dst_path), "%s/%s", zone_dir, name);

    FILE* in = fopen(src_filepath, "rb");
    if (!in) return 0;
    FILE* out = fopen(dst_path, "wb");
    if (!out) {
        fclose(in);
        return 0;
    }

    uint8_t buf[16384];
    size_t n = 0;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) {
            fclose(in);
            fclose(out);
            return 0;
        }
    }
    fclose(in);
    fclose(out);

    printf("[BO1 IMPORT] FastFile validado copiado para \"%s\" (%u bytes).\n", dst_path, check.file_size);
    return Import_InspectFastFile(dst_path, out_info ? out_info : &check);
}

uint32_t Import_ScanZoneDirectory(BO1ImportedFileInfo* out_list, uint32_t max_items) {
    char zone_dir[320];
    Import_GetZoneDirectory(zone_dir, sizeof(zone_dir));

    DIR* dir = opendir(zone_dir);
    if (!dir) return 0;

    uint32_t found = 0;
    struct dirent* ent = nullptr;
    while ((ent = readdir(dir)) != nullptr) {
        size_t len = strlen(ent->d_name);
        if (len > 3 && strcmp(ent->d_name + len - 3, ".ff") == 0) {
            char full[512];
            snprintf(full, sizeof(full), "%s/%s", zone_dir, ent->d_name);
            BO1ImportedFileInfo info;
            Import_InspectFastFile(full, &info);
            if (out_list && found < max_items) {
                out_list[found] = info;
            }
            found++;
        }
    }
    closedir(dir);
    return found;
}
