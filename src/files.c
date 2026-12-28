#define _GNU_SOURCE
#include "cdrive.h"

static void print_json_field_str(const char *label, json_object *obj, const char *key) {
    json_object *val = NULL;
    if (json_object_object_get_ex(obj, key, &val)) {
        const char *s = json_object_get_string(val);
        if (s && s[0]) {
            printf("  %s%-14s%s %s\n", cdrive_color(COLOR_BOLD), label, cdrive_color(COLOR_RESET), s);
        }
    }
}

int cdrive_info(const char *ref) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }

    char file_id[256];
    if (cdrive_resolve_ref(ref, file_id, sizeof(file_id), NULL) != 0) return -1;

    json_object *meta = NULL;
    const char *fields = "id,name,mimeType,size,createdTime,modifiedTime,parents,trashed,shared,starred,md5Checksum,webViewLink,webContentLink,owners(displayName,emailAddress)";
    if (cdrive_api_get_file_meta(file_id, fields, &meta) != 0) return -1;

    if (g_json_mode) {
        printf("%s\n", json_object_to_json_string(meta));
        json_object_put(meta);
        return 0;
    }

    printf("\n");
    print_json_field_str("Name:", meta, "name");
    print_json_field_str("ID:", meta, "id");
    print_json_field_str("MIME Type:", meta, "mimeType");

    json_object *size_o = NULL;
    if (json_object_object_get_ex(meta, "size", &size_o)) {
        const char *s = json_object_get_string(size_o);
        if (s) {
            double bytes = strtod(s, NULL);
            char hbuf[32];
            cdrive_format_bytes(hbuf, sizeof(hbuf), bytes);
            printf("  %s%-14s%s %s (%s bytes)\n", cdrive_color(COLOR_BOLD), "Size:", cdrive_color(COLOR_RESET), hbuf, s);
        }
    }

    print_json_field_str("Created:", meta, "createdTime");
    print_json_field_str("Modified:", meta, "modifiedTime");
    print_json_field_str("MD5:", meta, "md5Checksum");

    json_object *trashed_o = NULL;
    if (json_object_object_get_ex(meta, "trashed", &trashed_o)) {
        printf("  %s%-14s%s %s\n", cdrive_color(COLOR_BOLD), "Trashed:", cdrive_color(COLOR_RESET),
               json_object_get_boolean(trashed_o) ? "yes" : "no");
    }
    json_object *shared_o = NULL;
    if (json_object_object_get_ex(meta, "shared", &shared_o)) {
        printf("  %s%-14s%s %s\n", cdrive_color(COLOR_BOLD), "Shared:", cdrive_color(COLOR_RESET),
               json_object_get_boolean(shared_o) ? "yes" : "no");
    }
    json_object *parents_o = NULL;
    if (json_object_object_get_ex(meta, "parents", &parents_o) &&
        json_object_get_type(parents_o) == json_type_array &&
        json_object_array_length(parents_o) > 0) {
        printf("  %s%-14s%s ", cdrive_color(COLOR_BOLD), "Parents:", cdrive_color(COLOR_RESET));
        int np = json_object_array_length(parents_o);
        for (int i = 0; i < np; i++) {
            printf("%s%s", i ? ", " : "", json_object_get_string(json_object_array_get_idx(parents_o, i)));
        }
        printf("\n");
    }
    print_json_field_str("Web Link:", meta, "webViewLink");
    print_json_field_str("Download:", meta, "webContentLink");
    printf("\n");

    json_object_put(meta);
    return 0;
}

int cdrive_mv(const char *ref, const char *new_name, const char *new_parent_ref) {
    if (!new_name && !new_parent_ref) {
        print_error("Specify --name <new_name> and/or --to <folder_id>");
        return -1;
    }
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }

    char file_id[256];
    if (cdrive_resolve_ref(ref, file_id, sizeof(file_id), NULL) != 0) return -1;

    char add_parent[256] = {0};
    char remove_parents[1024] = {0};

    if (new_parent_ref) {
        if (cdrive_resolve_ref(new_parent_ref, add_parent, sizeof(add_parent), NULL) != 0) return -1;

        json_object *meta = NULL;
        if (cdrive_api_get_file_meta(file_id, "parents", &meta) != 0) return -1;
        json_object *parents_arr = NULL;
        if (json_object_object_get_ex(meta, "parents", &parents_arr) &&
            json_object_get_type(parents_arr) == json_type_array) {
            int np = json_object_array_length(parents_arr);
            for (int i = 0; i < np; i++) {
                const char *pid = json_object_get_string(json_object_array_get_idx(parents_arr, i));
                if (!pid) continue;
                size_t cur = strlen(remove_parents);
                snprintf(remove_parents + cur, sizeof(remove_parents) - cur, "%s%s", cur ? "," : "", pid);
            }
        }
        json_object_put(meta);
    }

    char *enc_id = url_encode(file_id);
    if (!enc_id) return -1;

    char url[2048];
    if (add_parent[0]) {
        char *enc_add = url_encode(add_parent);
        char *enc_rem = remove_parents[0] ? url_encode(remove_parents) : strdup("");
        if (!enc_add || !enc_rem) {
            free(enc_id);
            free(enc_add);
            free(enc_rem);
            return -1;
        }
        if (enc_rem[0]) {
            snprintf(url, sizeof(url),
                     "%s/%s?addParents=%s&removeParents=%s&fields=id,name,parents&supportsAllDrives=true",
                     DRIVE_API_URL, enc_id, enc_add, enc_rem);
        } else {
            snprintf(url, sizeof(url),
                     "%s/%s?addParents=%s&fields=id,name,parents&supportsAllDrives=true",
                     DRIVE_API_URL, enc_id, enc_add);
        }
        free(enc_add);
        free(enc_rem);
    } else {
        snprintf(url, sizeof(url), "%s/%s?fields=id,name,parents&supportsAllDrives=true", DRIVE_API_URL, enc_id);
    }
    free(enc_id);

    json_object *body = json_object_new_object();
    if (new_name) {
        json_object_object_add(body, "name", json_object_new_string(new_name));
    }
    const char *body_str = json_object_to_json_string(body);

    APIResponse resp = {0};
    long http_code = 0;
    int rc = cdrive_api_request("PATCH", url, body_str, &resp, &http_code);
    json_object_put(body);

    if (rc != 0) {
        cdrive_print_api_error("Failed to move/rename item", http_code, &resp);
        free(resp.data);
        return -1;
    }

    json_object *root = resp.data ? json_tokener_parse(resp.data) : NULL;
    free(resp.data);

    if (g_json_mode) {
        if (root) {
            json_object_object_add(root, "status", json_object_new_string("success"));
            printf("%s\n", json_object_to_json_string(root));
        } else {
            printf("{\"status\":\"success\"}\n");
        }
    } else if (!g_quiet) {
        print_success("Item updated successfully!");
        if (root) {
            print_json_field_str("Name:", root, "name");
            print_json_field_str("ID:", root, "id");
        }
    }
    if (root) json_object_put(root);
    return 0;
}

int cdrive_cp(const char *ref, const char *new_name, const char *dest_folder_ref) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }

    char file_id[256];
    if (cdrive_resolve_ref(ref, file_id, sizeof(file_id), NULL) != 0) return -1;

    char dest_id[256] = {0};
    if (dest_folder_ref) {
        if (cdrive_resolve_ref(dest_folder_ref, dest_id, sizeof(dest_id), NULL) != 0) return -1;
    }

    char *enc_id = url_encode(file_id);
    if (!enc_id) return -1;
    char url[1024];
    snprintf(url, sizeof(url), "%s/%s/copy?fields=id,name,parents,webViewLink&supportsAllDrives=true",
             DRIVE_API_URL, enc_id);
    free(enc_id);

    json_object *body = json_object_new_object();
    if (new_name && new_name[0]) {
        json_object_object_add(body, "name", json_object_new_string(new_name));
    }
    if (dest_id[0]) {
        json_object *parents = json_object_new_array();
        json_object_array_add(parents, json_object_new_string(dest_id));
        json_object_object_add(body, "parents", parents);
    }

    APIResponse resp = {0};
    long http_code = 0;
    int rc = cdrive_api_request("POST", url, json_object_to_json_string(body), &resp, &http_code);
    json_object_put(body);

    if (rc != 0) {
        cdrive_print_api_error("Failed to copy file", http_code, &resp);
        free(resp.data);
        return -1;
    }

    json_object *root = resp.data ? json_tokener_parse(resp.data) : NULL;
    free(resp.data);

    if (g_json_mode) {
        if (root) {
            json_object_object_add(root, "status", json_object_new_string("success"));
            printf("%s\n", json_object_to_json_string(root));
        } else {
            printf("{\"status\":\"success\"}\n");
        }
    } else if (!g_quiet) {
        print_success("File copied successfully!");
        if (root) {
            print_json_field_str("Name:", root, "name");
            print_json_field_str("ID:", root, "id");
            print_json_field_str("Web Link:", root, "webViewLink");
        }
    }
    if (root) json_object_put(root);
    return 0;
}

int cdrive_rm(const char *ref, int permanent, int assume_yes) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }

    char file_id[256];
    if (cdrive_resolve_ref(ref, file_id, sizeof(file_id), NULL) != 0) return -1;

    if (permanent) {
        char prompt[512];
        snprintf(prompt, sizeof(prompt), "Permanently delete '%s'? This cannot be undone", file_id);
        if (!cdrive_confirm(prompt, assume_yes)) {
            print_error("Aborted.");
            return -1;
        }

        char *enc_id = url_encode(file_id);
        if (!enc_id) return -1;
        char url[1024];
        snprintf(url, sizeof(url), "%s/%s?supportsAllDrives=true", DRIVE_API_URL, enc_id);
        free(enc_id);

        APIResponse resp = {0};
        long http_code = 0;
        int rc = cdrive_api_request("DELETE", url, NULL, &resp, &http_code);
        if (rc != 0) {
            cdrive_print_api_error("Failed to permanently delete item", http_code, &resp);
            free(resp.data);
            return -1;
        }
        free(resp.data);

        if (g_json_mode) {
            json_object *out = json_object_new_object();
            json_object_object_add(out, "status", json_object_new_string("success"));
            json_object_object_add(out, "id", json_object_new_string(file_id));
            json_object_object_add(out, "permanent", json_object_new_boolean(1));
            printf("%s\n", json_object_to_json_string(out));
            json_object_put(out);
        } else if (!g_quiet) {
            print_success("Item permanently deleted.");
        }
        return 0;
    }

    // Default: move to trash
    char *enc_id = url_encode(file_id);
    if (!enc_id) return -1;
    char url[1024];
    snprintf(url, sizeof(url), "%s/%s?fields=id,name,trashed&supportsAllDrives=true", DRIVE_API_URL, enc_id);
    free(enc_id);

    APIResponse resp = {0};
    long http_code = 0;
    int rc = cdrive_api_request("PATCH", url, "{\"trashed\":true}", &resp, &http_code);
    if (rc != 0) {
        cdrive_print_api_error("Failed to move item to trash", http_code, &resp);
        free(resp.data);
        return -1;
    }
    free(resp.data);

    if (g_json_mode) {
        json_object *out = json_object_new_object();
        json_object_object_add(out, "status", json_object_new_string("success"));
        json_object_object_add(out, "id", json_object_new_string(file_id));
        json_object_object_add(out, "trashed", json_object_new_boolean(1));
        printf("%s\n", json_object_to_json_string(out));
        json_object_put(out);
    } else if (!g_quiet) {
        print_success("Item moved to trash.");
    }
    return 0;
}

int cdrive_restore(const char *ref) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }

    char file_id[256];
    if (cdrive_resolve_ref(ref, file_id, sizeof(file_id), NULL) != 0) return -1;

    char *enc_id = url_encode(file_id);
    if (!enc_id) return -1;
    char url[1024];
    snprintf(url, sizeof(url), "%s/%s?fields=id,name,trashed&supportsAllDrives=true", DRIVE_API_URL, enc_id);
    free(enc_id);

    APIResponse resp = {0};
    long http_code = 0;
    int rc = cdrive_api_request("PATCH", url, "{\"trashed\":false}", &resp, &http_code);
    if (rc != 0) {
        cdrive_print_api_error("Failed to restore item", http_code, &resp);
        free(resp.data);
        return -1;
    }
    free(resp.data);

    if (g_json_mode) {
        json_object *out = json_object_new_object();
        json_object_object_add(out, "status", json_object_new_string("success"));
        json_object_object_add(out, "id", json_object_new_string(file_id));
        json_object_object_add(out, "trashed", json_object_new_boolean(0));
        printf("%s\n", json_object_to_json_string(out));
        json_object_put(out);
    } else if (!g_quiet) {
        print_success("Item restored from trash.");
    }
    return 0;
}

int cdrive_empty_trash(int assume_yes) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }
    if (!cdrive_confirm("Permanently delete ALL files in trash? This cannot be undone", assume_yes)) {
        print_error("Aborted.");
        return -1;
    }

    char url[256];
    snprintf(url, sizeof(url), "%s/trash", DRIVE_API_URL);
    APIResponse resp = {0};
    long http_code = 0;
    int rc = cdrive_api_request("DELETE", url, NULL, &resp, &http_code);
    if (rc != 0) {
        cdrive_print_api_error("Failed to empty trash", http_code, &resp);
        free(resp.data);
        return -1;
    }
    free(resp.data);

    if (g_json_mode) {
        printf("{\"status\":\"success\",\"trash_emptied\":true}\n");
    } else if (!g_quiet) {
        print_success("Trash emptied.");
    }
    return 0;
}

int cdrive_about(void) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }

    APIResponse resp = {0};
    long http_code = 0;
    const char *url = "https://www.googleapis.com/drive/v3/about?fields=user(displayName,emailAddress),storageQuota";
    if (cdrive_api_request("GET", url, NULL, &resp, &http_code) != 0) {
        cdrive_print_api_error("Failed to fetch account info", http_code, &resp);
        free(resp.data);
        return -1;
    }

    json_object *root = resp.data ? json_tokener_parse(resp.data) : NULL;
    free(resp.data);
    if (!root) return -1;

    if (g_json_mode) {
        printf("%s\n", json_object_to_json_string(root));
        json_object_put(root);
        return 0;
    }

    json_object *user_o = NULL, *quota_o = NULL;
    printf("\n");
    if (json_object_object_get_ex(root, "user", &user_o)) {
        print_json_field_str("User:", user_o, "displayName");
        print_json_field_str("Email:", user_o, "emailAddress");
    }
    if (json_object_object_get_ex(root, "storageQuota", &quota_o)) {
        json_object *usage_o = NULL, *limit_o = NULL, *trash_o = NULL;
        double usage = 0, limit = -1, trash = 0;
        if (json_object_object_get_ex(quota_o, "usage", &usage_o)) {
            usage = strtod(json_object_get_string(usage_o), NULL);
        }
        if (json_object_object_get_ex(quota_o, "limit", &limit_o)) {
            limit = strtod(json_object_get_string(limit_o), NULL);
        }
        if (json_object_object_get_ex(quota_o, "usageInDriveTrash", &trash_o)) {
            trash = strtod(json_object_get_string(trash_o), NULL);
        }
        char ub[32], lb[32], tb[32];
        cdrive_format_bytes(ub, sizeof(ub), usage);
        cdrive_format_bytes(tb, sizeof(tb), trash);
        if (limit > 0) {
            cdrive_format_bytes(lb, sizeof(lb), limit);
            printf("  %s%-14s%s %s / %s (%.1f%%)\n",
                   cdrive_color(COLOR_BOLD), "Storage:", cdrive_color(COLOR_RESET),
                   ub, lb, (usage / limit) * 100.0);
        } else {
            printf("  %s%-14s%s %s (unlimited)\n",
                   cdrive_color(COLOR_BOLD), "Storage:", cdrive_color(COLOR_RESET), ub);
        }
        printf("  %s%-14s%s %s\n", cdrive_color(COLOR_BOLD), "In Trash:", cdrive_color(COLOR_RESET), tb);
    }
    printf("\n");

    json_object_put(root);
    return 0;
}

static void print_files_table(json_object *files_arr, int long_fmt) {
    int n = json_object_array_length(files_arr);
    if (n == 0) {
        if (!g_quiet) print_info("No files found.");
        return;
    }

    printf("\n");
    if (long_fmt) {
        printf("%s%-6s  %10s  %-20s  %-36s  %s%s\n",
               cdrive_color(COLOR_BOLD), "TYPE", "SIZE", "MODIFIED", "NAME", "ID", cdrive_color(COLOR_RESET));
        printf("%s------  ----------  --------------------  ------------------------------------  --%s\n",
               cdrive_color(COLOR_BOLD), cdrive_color(COLOR_RESET));
    } else {
        printf("%sTYPE\tNAME\t\t\t\t\tID%s\n", cdrive_color(COLOR_BOLD), cdrive_color(COLOR_RESET));
        printf("%s----\t----\t\t\t\t\t--%s\n", cdrive_color(COLOR_BOLD), cdrive_color(COLOR_RESET));
    }

    for (int i = 0; i < n; i++) {
        json_object *f = json_object_array_get_idx(files_arr, i);
        json_object *id_o = NULL, *name_o = NULL, *mime_o = NULL, *size_o = NULL, *mod_o = NULL;
        json_object_object_get_ex(f, "id", &id_o);
        json_object_object_get_ex(f, "name", &name_o);
        json_object_object_get_ex(f, "mimeType", &mime_o);
        json_object_object_get_ex(f, "size", &size_o);
        json_object_object_get_ex(f, "modifiedTime", &mod_o);

        const char *id_s = id_o ? json_object_get_string(id_o) : "";
        const char *name_s = name_o ? json_object_get_string(name_o) : "";
        const char *mime_s = mime_o ? json_object_get_string(mime_o) : "";
        int is_dir = cdrive_is_folder_mime(mime_s);

        char disp[64];
        size_t nlen = strlen(name_s);
        size_t maxw = long_fmt ? 36 : 40;
        if (nlen <= maxw) {
            snprintf(disp, sizeof(disp), "%s", name_s);
        } else {
            snprintf(disp, sizeof(disp), "%.*s...", (int)(maxw - 3), name_s);
        }

        if (long_fmt) {
            char sz[16] = "-";
            if (!is_dir && size_o && json_object_get_string(size_o)) {
                cdrive_format_bytes(sz, sizeof(sz), strtod(json_object_get_string(size_o), NULL));
            }
            const char *mod = mod_o ? json_object_get_string(mod_o) : "-";
            char mod_short[21];
            snprintf(mod_short, sizeof(mod_short), "%.19s", mod ? mod : "-");
            if (mod_short[10] == 'T') mod_short[10] = ' ';
            printf("%s%-6s%s  %10s  %-20s  %-36s  %s%s%s\n",
                   cdrive_color(is_dir ? COLOR_CYAN : COLOR_WHITE),
                   is_dir ? "[DIR]" : "[FILE]",
                   cdrive_color(COLOR_RESET),
                   sz, mod_short, disp,
                   cdrive_color(COLOR_YELLOW), id_s, cdrive_color(COLOR_RESET));
        } else {
            printf("%s%-6s%s\t%-40.40s\t%s%s%s\n",
                   cdrive_color(is_dir ? COLOR_CYAN : COLOR_WHITE),
                   is_dir ? "[DIR]" : "[FILE]",
                   cdrive_color(COLOR_RESET),
                   disp,
                   cdrive_color(COLOR_YELLOW), id_s, cdrive_color(COLOR_RESET));
        }
    }
    printf("\n");
}

int cdrive_list_files_ex(const char *folder_ref, int long_fmt, int shared_with_me, int trashed, const char *drive_id) {
    return cdrive_list_files_opts(folder_ref, long_fmt, shared_with_me, trashed, drive_id, NULL, 0, 0);
}

static int g_sort_reverse = 0;

static int cmp_by_size(const void *a, const void *b) {
    json_object *ja = *(json_object *const *)a;
    json_object *jb = *(json_object *const *)b;
    json_object *sa = NULL, *sb = NULL;
    double va = (json_object_object_get_ex(ja, "size", &sa) && json_object_get_string(sa)) ? strtod(json_object_get_string(sa), NULL) : -1.0;
    double vb = (json_object_object_get_ex(jb, "size", &sb) && json_object_get_string(sb)) ? strtod(json_object_get_string(sb), NULL) : -1.0;
    int r = (va > vb) - (va < vb);
    return g_sort_reverse ? -r : r;
}

static int cmp_by_date(const void *a, const void *b) {
    json_object *ja = *(json_object *const *)a;
    json_object *jb = *(json_object *const *)b;
    json_object *da = NULL, *db = NULL;
    const char *va = (json_object_object_get_ex(ja, "modifiedTime", &da) && json_object_get_string(da)) ? json_object_get_string(da) : "";
    const char *vb = (json_object_object_get_ex(jb, "modifiedTime", &db) && json_object_get_string(db)) ? json_object_get_string(db) : "";
    int r = strcmp(va, vb);
    return g_sort_reverse ? -r : r;
}

static int cmp_by_name(const void *a, const void *b) {
    json_object *ja = *(json_object *const *)a;
    json_object *jb = *(json_object *const *)b;
    json_object *na = NULL, *nb = NULL;
    const char *va = (json_object_object_get_ex(ja, "name", &na) && json_object_get_string(na)) ? json_object_get_string(na) : "";
    const char *vb = (json_object_object_get_ex(jb, "name", &nb) && json_object_get_string(nb)) ? json_object_get_string(nb) : "";
    int r = strcasecmp(va, vb);
    return g_sort_reverse ? -r : r;
}

int cdrive_list_files_opts(const char *folder_ref, int long_fmt, int shared_with_me, int trashed,
                           const char *drive_id, const char *sort_by, int reverse, int limit) {
    return cdrive_list_files_full(folder_ref, long_fmt, shared_with_me, trashed, 0, drive_id, sort_by, reverse, limit);
}

int cdrive_list_files_full(const char *folder_ref, int long_fmt, int shared_with_me, int trashed,
                           int starred, const char *drive_id, const char *sort_by, int reverse, int limit) {
    if (sort_by && sort_by[0] &&
        strcasecmp(sort_by, "name") != 0 &&
        strcasecmp(sort_by, "size") != 0 &&
        strcasecmp(sort_by, "date") != 0) {
        print_error("Invalid --sort value. Use: name, size, or date");
        return -1;
    }
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }

    char qbuf[2048];
    if (starred) {
        snprintf(qbuf, sizeof(qbuf), "starred=true and trashed=%s", trashed ? "true" : "false");
    } else if (shared_with_me) {
        snprintf(qbuf, sizeof(qbuf), "sharedWithMe=true and trashed=%s", trashed ? "true" : "false");
    } else if (trashed && (!folder_ref || strcmp(folder_ref, "root") == 0)) {
        snprintf(qbuf, sizeof(qbuf), "trashed=true");
    } else {
        char folder_id[256];
        if (cdrive_resolve_ref(folder_ref ? folder_ref : "root", folder_id, sizeof(folder_id), NULL) != 0) {
            return -1;
        }
        char *esc_folder = escape_drive_query(folder_id);
        if (!esc_folder) return -1;
        snprintf(qbuf, sizeof(qbuf), "'%s' in parents and trashed=%s", esc_folder, trashed ? "true" : "false");
        free(esc_folder);
    }

    char *enc_q = url_encode(qbuf);
    if (!enc_q) return -1;

    char base_url[4096];
    if (drive_id && drive_id[0]) {
        char *enc_d = url_encode(drive_id);
        if (!enc_d) {
            free(enc_q);
            return -1;
        }
        snprintf(base_url, sizeof(base_url),
                 "%s?q=%s&corpora=drive&driveId=%s&includeItemsFromAllDrives=true&supportsAllDrives=true&fields=nextPageToken,files(id,name,mimeType,size,modifiedTime)&pageSize=1000",
                 DRIVE_API_URL, enc_q, enc_d);
        free(enc_d);
    } else {
        snprintf(base_url, sizeof(base_url),
                 "%s?q=%s&includeItemsFromAllDrives=true&supportsAllDrives=true&fields=nextPageToken,files(id,name,mimeType,size,modifiedTime)&pageSize=1000",
                 DRIVE_API_URL, enc_q);
    }
    free(enc_q);

    json_object *all_files = NULL;
    LoadingSpinner spinner = {0};
    if (!g_json_mode && !g_quiet) start_spinner(&spinner, "Fetching files from Google Drive...");
    int rc = cdrive_api_list_all(base_url, &all_files, 100);
    if (!g_json_mode && !g_quiet) stop_spinner(&spinner);
    if (rc != 0) return -1;

    if (sort_by && sort_by[0]) {
        g_sort_reverse = reverse;
        if (strcasecmp(sort_by, "size") == 0) json_object_array_sort(all_files, cmp_by_size);
        else if (strcasecmp(sort_by, "date") == 0) json_object_array_sort(all_files, cmp_by_date);
        else json_object_array_sort(all_files, cmp_by_name);
    } else if (reverse) {
        g_sort_reverse = 1;
        json_object_array_sort(all_files, cmp_by_name);
    }

    if (limit > 0 && json_object_array_length(all_files) > (size_t)limit) {
        json_object *trimmed = json_object_new_array();
        for (int i = 0; i < limit; i++) {
            json_object_array_add(trimmed, json_object_get(json_object_array_get_idx(all_files, i)));
        }
        json_object_put(all_files);
        all_files = trimmed;
    }

    if (g_json_mode) {
        printf("%s\n", json_object_to_json_string(all_files));
    } else {
        print_files_table(all_files, long_fmt);
    }
    json_object_put(all_files);
    return 0;
}

int cdrive_open(const char *ref) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }

    char file_id[256];
    if (cdrive_resolve_ref(ref, file_id, sizeof(file_id), NULL) != 0) return -1;

    json_object *meta = NULL;
    if (cdrive_api_get_file_meta(file_id, "id,name,mimeType,webViewLink", &meta) != 0) return -1;

    json_object *link_o = NULL, *mime_o = NULL;
    json_object_object_get_ex(meta, "webViewLink", &link_o);
    json_object_object_get_ex(meta, "mimeType", &mime_o);
    const char *link = link_o ? json_object_get_string(link_o) : NULL;
    char fallback[MAX_URL_SIZE];
    if (!link || !link[0]) {
        const char *mime = mime_o ? json_object_get_string(mime_o) : "";
        if (cdrive_is_folder_mime(mime)) {
            snprintf(fallback, sizeof(fallback), "https://drive.google.com/drive/folders/%s", file_id);
        } else {
            snprintf(fallback, sizeof(fallback), "https://drive.google.com/file/d/%s/view", file_id);
        }
        link = fallback;
    }

    int rc = open_browser_url(link);
    if (g_json_mode) {
        json_object *out = json_object_new_object();
        json_object_object_add(out, "status", json_object_new_string(rc == 0 ? "success" : "error"));
        json_object_object_add(out, "id", json_object_new_string(file_id));
        json_object_object_add(out, "url", json_object_new_string(link));
        printf("%s\n", json_object_to_json_string(out));
        json_object_put(out);
    } else if (rc == 0) {
        if (!g_quiet) {
            print_success("Opened in browser:");
            printf("  %s\n", link);
        }
    } else {
        print_warning("Could not open browser automatically. Open this URL:");
        printf("  %s\n", link);
    }

    json_object_put(meta);
    return rc;
}

static int du_walk(const char *folder_id, double *total_bytes, long *file_count, long *dir_count) {
    char *esc = escape_drive_query(folder_id);
    if (!esc) return -1;
    char qbuf[512];
    snprintf(qbuf, sizeof(qbuf), "'%s' in parents and trashed=false", esc);
    free(esc);

    char *enc_q = url_encode(qbuf);
    if (!enc_q) return -1;
    char base_url[2048];
    snprintf(base_url, sizeof(base_url),
             "%s?q=%s&fields=nextPageToken,files(id,name,mimeType,size)&pageSize=1000&supportsAllDrives=true&includeItemsFromAllDrives=true",
             DRIVE_API_URL, enc_q);
    free(enc_q);

    json_object *items = NULL;
    if (cdrive_api_list_all(base_url, &items, 100) != 0) return -1;

    int n = json_object_array_length(items);
    for (int i = 0; i < n; i++) {
        json_object *f = json_object_array_get_idx(items, i);
        json_object *id_o = NULL, *m_o = NULL, *s_o = NULL;
        json_object_object_get_ex(f, "id", &id_o);
        json_object_object_get_ex(f, "mimeType", &m_o);
        json_object_object_get_ex(f, "size", &s_o);
        const char *mime = m_o ? json_object_get_string(m_o) : "";
        if (cdrive_is_folder_mime(mime)) {
            (*dir_count)++;
            if (id_o && json_object_get_string(id_o)) {
                du_walk(json_object_get_string(id_o), total_bytes, file_count, dir_count);
            }
        } else {
            (*file_count)++;
            if (s_o && json_object_get_string(s_o)) {
                *total_bytes += strtod(json_object_get_string(s_o), NULL);
            }
        }
    }

    json_object_put(items);
    return 0;
}

int cdrive_du(const char *folder_ref) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }

    char folder_id[256];
    if (cdrive_resolve_ref(folder_ref ? folder_ref : "root", folder_id, sizeof(folder_id), NULL) != 0) {
        return -1;
    }

    double total_bytes = 0.0;
    long file_count = 0, dir_count = 0;

    LoadingSpinner spinner = {0};
    if (!g_json_mode && !g_quiet) start_spinner(&spinner, "Calculating folder usage...");
    int rc = du_walk(folder_id, &total_bytes, &file_count, &dir_count);
    if (!g_json_mode && !g_quiet) stop_spinner(&spinner);
    if (rc != 0) return -1;

    char hbuf[32];
    cdrive_format_bytes(hbuf, sizeof(hbuf), total_bytes);

    if (g_json_mode) {
        json_object *out = json_object_new_object();
        json_object_object_add(out, "id", json_object_new_string(folder_id));
        json_object_object_add(out, "bytes", json_object_new_int64((int64_t)total_bytes));
        json_object_object_add(out, "human_size", json_object_new_string(hbuf));
        json_object_object_add(out, "files", json_object_new_int64(file_count));
        json_object_object_add(out, "folders", json_object_new_int64(dir_count));
        printf("%s\n", json_object_to_json_string(out));
        json_object_put(out);
    } else {
        printf("\n  %s%-12s%s %s\n", cdrive_color(COLOR_BOLD), "Folder:", cdrive_color(COLOR_RESET), folder_ref ? folder_ref : "root");
        printf("  %s%-12s%s %s (%.0f bytes)\n", cdrive_color(COLOR_BOLD), "Total Size:", cdrive_color(COLOR_RESET), hbuf, total_bytes);
        printf("  %s%-12s%s %ld\n", cdrive_color(COLOR_BOLD), "Files:", cdrive_color(COLOR_RESET), file_count);
        printf("  %s%-12s%s %ld\n\n", cdrive_color(COLOR_BOLD), "Subfolders:", cdrive_color(COLOR_RESET), dir_count);
    }
    return 0;
}

static const char *type_filter_clause(const char *type_filter) {
    if (!type_filter || !type_filter[0]) return NULL;
    if (strcasecmp(type_filter, "folder") == 0) return "mimeType='application/vnd.google-apps.folder'";
    if (strcasecmp(type_filter, "file") == 0) return "mimeType!='application/vnd.google-apps.folder'";
    if (strcasecmp(type_filter, "doc") == 0) return "mimeType='application/vnd.google-apps.document'";
    if (strcasecmp(type_filter, "sheet") == 0) return "mimeType='application/vnd.google-apps.spreadsheet'";
    if (strcasecmp(type_filter, "slide") == 0) return "mimeType='application/vnd.google-apps.presentation'";
    if (strcasecmp(type_filter, "pdf") == 0) return "mimeType='application/pdf'";
    if (strcasecmp(type_filter, "image") == 0) return "mimeType contains 'image/'";
    if (strcasecmp(type_filter, "video") == 0) return "mimeType contains 'video/'";
    if (strcasecmp(type_filter, "audio") == 0) return "mimeType contains 'audio/'";
    return NULL;
}

int cdrive_search_ex(const char *query, const char *type_filter, const char *in_folder_ref,
                     int trashed, int shared_with_me, const char *drive_id) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }

    char qbuf[2048];
    size_t pos = 0;

    if (query && query[0]) {
        char *esc_q = escape_drive_query(query);
        if (!esc_q) return -1;
        pos += (size_t)snprintf(qbuf + pos, sizeof(qbuf) - pos, "name contains '%s'", esc_q);
        free(esc_q);
    }

    if (type_filter && type_filter[0]) {
        const char *clause = type_filter_clause(type_filter);
        if (!clause) {
            print_error("Invalid --type. Use: folder, file, doc, sheet, slide, pdf, image, video, audio");
            return -1;
        }
        pos += (size_t)snprintf(qbuf + pos, sizeof(qbuf) - pos, "%s%s", pos ? " and " : "", clause);
    }

    if (in_folder_ref && in_folder_ref[0]) {
        char fid[256];
        if (cdrive_resolve_ref(in_folder_ref, fid, sizeof(fid), NULL) != 0) return -1;
        char *esc_f = escape_drive_query(fid);
        if (!esc_f) return -1;
        pos += (size_t)snprintf(qbuf + pos, sizeof(qbuf) - pos, "%s'%s' in parents", pos ? " and " : "", esc_f);
        free(esc_f);
    }

    if (shared_with_me) {
        pos += (size_t)snprintf(qbuf + pos, sizeof(qbuf) - pos, "%ssharedWithMe=true", pos ? " and " : "");
    }

    snprintf(qbuf + pos, sizeof(qbuf) - pos, "%strashed=%s", pos ? " and " : "", trashed ? "true" : "false");

    char *enc_q = url_encode(qbuf);
    if (!enc_q) return -1;

    char base_url[4096];
    if (drive_id && drive_id[0]) {
        char *enc_d = url_encode(drive_id);
        if (!enc_d) {
            free(enc_q);
            return -1;
        }
        snprintf(base_url, sizeof(base_url),
                 "%s?q=%s&corpora=drive&driveId=%s&includeItemsFromAllDrives=true&supportsAllDrives=true&fields=nextPageToken,files(id,name,mimeType,size,modifiedTime)&pageSize=1000",
                 DRIVE_API_URL, enc_q, enc_d);
        free(enc_d);
    } else {
        snprintf(base_url, sizeof(base_url),
                 "%s?q=%s&includeItemsFromAllDrives=true&supportsAllDrives=true&fields=nextPageToken,files(id,name,mimeType,size,modifiedTime)&pageSize=1000",
                 DRIVE_API_URL, enc_q);
    }
    free(enc_q);

    json_object *all_files = NULL;
    if (cdrive_api_list_all(base_url, &all_files, 100) != 0) return -1;

    if (g_json_mode) {
        json_object *out = json_object_new_object();
        json_object_object_add(out, "command", json_object_new_string("search"));
        json_object_object_add(out, "query", json_object_new_string(query ? query : ""));
        json_object_object_add(out, "results", all_files);
        printf("%s\n", json_object_to_json_string(out));
        json_object_put(out);
        return 0;
    }

    print_files_table(all_files, 0);
    json_object_put(all_files);
    return 0;
}

static int tree_walk(const char *folder_id, const char *prefix, int depth, int max_depth, json_object *json_children) {
    if (max_depth > 0 && depth >= max_depth) return 0;

    char *esc = escape_drive_query(folder_id);
    if (!esc) return -1;
    char qbuf[512];
    snprintf(qbuf, sizeof(qbuf), "'%s' in parents and trashed=false", esc);
    free(esc);

    char *enc_q = url_encode(qbuf);
    if (!enc_q) return -1;
    char base_url[2048];
    snprintf(base_url, sizeof(base_url),
             "%s?q=%s&orderBy=folder,name&fields=nextPageToken,files(id,name,mimeType,size)&pageSize=1000&supportsAllDrives=true&includeItemsFromAllDrives=true",
             DRIVE_API_URL, enc_q);
    free(enc_q);

    json_object *items = NULL;
    if (cdrive_api_list_all(base_url, &items, 20) != 0) return -1;

    int count = json_object_array_length(items);
    for (int i = 0; i < count; i++) {
        json_object *f = json_object_array_get_idx(items, i);
        json_object *id_o = NULL, *name_o = NULL, *mime_o = NULL;
        json_object_object_get_ex(f, "id", &id_o);
        json_object_object_get_ex(f, "name", &name_o);
        json_object_object_get_ex(f, "mimeType", &mime_o);
        const char *fid = id_o ? json_object_get_string(id_o) : "";
        const char *fname = name_o ? json_object_get_string(name_o) : "";
        int is_dir = cdrive_is_folder_mime(mime_o ? json_object_get_string(mime_o) : "");
        int is_last = (i == count - 1);

        if (json_children) {
            json_object *node = json_object_new_object();
            json_object_object_add(node, "id", json_object_new_string(fid));
            json_object_object_add(node, "name", json_object_new_string(fname));
            json_object_object_add(node, "type", json_object_new_string(is_dir ? "folder" : "file"));
            if (is_dir && (max_depth <= 0 || depth + 1 < max_depth)) {
                json_object *kids = json_object_new_array();
                tree_walk(fid, "", depth + 1, max_depth, kids);
                json_object_object_add(node, "children", kids);
            }
            json_object_array_add(json_children, node);
        } else {
            printf("%s%s%s%s%s\n",
                   prefix,
                   is_last ? "└── " : "├── ",
                   cdrive_color(is_dir ? COLOR_CYAN : COLOR_RESET),
                   fname,
                   cdrive_color(COLOR_RESET));
            if (is_dir && (max_depth <= 0 || depth + 1 < max_depth)) {
                char next_prefix[1024];
                snprintf(next_prefix, sizeof(next_prefix), "%s%s", prefix, is_last ? "    " : "│   ");
                tree_walk(fid, next_prefix, depth + 1, max_depth, NULL);
            }
        }
    }

    json_object_put(items);
    return 0;
}

int cdrive_tree(const char *folder_ref, int max_depth) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }

    char folder_id[256];
    if (cdrive_resolve_ref(folder_ref ? folder_ref : "root", folder_id, sizeof(folder_id), NULL) != 0) {
        return -1;
    }

    if (g_json_mode) {
        json_object *children = json_object_new_array();
        int rc = tree_walk(folder_id, "", 0, max_depth, children);
        if (rc != 0) {
            json_object_put(children);
            return -1;
        }
        json_object *root = json_object_new_object();
        json_object_object_add(root, "id", json_object_new_string(folder_id));
        json_object_object_add(root, "children", children);
        printf("%s\n", json_object_to_json_string(root));
        json_object_put(root);
        return 0;
    }

    printf("%s%s%s\n", cdrive_color(COLOR_BOLD), folder_ref ? folder_ref : "root", cdrive_color(COLOR_RESET));
    return tree_walk(folder_id, "", 0, max_depth, NULL);
}

int cdrive_cat(const char *ref, const char *export_fmt) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }

    char file_id[256];
    if (cdrive_resolve_ref(ref, file_id, sizeof(file_id), NULL) != 0) return -1;

    json_object *meta = NULL;
    if (cdrive_api_get_file_meta(file_id, "id,name,mimeType", &meta) != 0) return -1;
    json_object *mime_o = NULL;
    json_object_object_get_ex(meta, "mimeType", &mime_o);
    const char *mime = mime_o ? json_object_get_string(mime_o) : "";

    if (cdrive_is_folder_mime(mime)) {
        json_object_put(meta);
        print_error("Cannot cat a folder.");
        return -1;
    }

    char *enc_id = url_encode(file_id);
    if (!enc_id) {
        json_object_put(meta);
        return -1;
    }

    char url[2048];
    if (cdrive_is_google_workspace_mime(mime)) {
        const char *ext = NULL;
        const char *exp_mime = cdrive_export_mime_for_format(mime, export_fmt, &ext);
        if (!exp_mime) {
            free(enc_id);
            json_object_put(meta);
            print_error("Unsupported --format value.");
            return -1;
        }
        char *enc_m = url_encode(exp_mime);
        if (!enc_m) {
            free(enc_id);
            json_object_put(meta);
            return -1;
        }
        snprintf(url, sizeof(url), "%s/%s/export?mimeType=%s", DRIVE_API_URL, enc_id, enc_m);
        free(enc_m);
    } else {
        snprintf(url, sizeof(url), "%s/%s?alt=media&supportsAllDrives=true", DRIVE_API_URL, enc_id);
    }
    free(enc_id);
    json_object_put(meta);

    long http_code = 0;
    if (cdrive_api_stream_to_fp(url, stdout, &http_code) != 0) {
        fprintf(stderr, "Failed to stream file (HTTP %ld)\n", http_code);
        return -1;
    }
    fflush(stdout);
    return 0;
}
