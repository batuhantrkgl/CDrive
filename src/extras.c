#define _GNU_SOURCE
#include "cdrive.h"

int cdrive_list_drives(void) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }

    const char *base_url = "https://www.googleapis.com/drive/v3/drives?pageSize=100&fields=nextPageToken,drives(id,name,hidden)";
    APIResponse resp = {0};
    long http_code = 0;
    if (cdrive_api_request("GET", base_url, NULL, &resp, &http_code) != 0) {
        cdrive_print_api_error("Failed to list Shared Drives", http_code, &resp);
        free(resp.data);
        return -1;
    }

    json_object *root = resp.data ? json_tokener_parse(resp.data) : NULL;
    free(resp.data);
    if (!root) return -1;

    json_object *drives = NULL;
    json_object_object_get_ex(root, "drives", &drives);

    if (g_json_mode) {
        printf("%s\n", json_object_to_json_string(drives ? drives : json_object_new_array()));
        json_object_put(root);
        return 0;
    }

    if (!drives || json_object_get_type(drives) != json_type_array || json_object_array_length(drives) == 0) {
        if (!g_quiet) print_info("No Shared Drives found.");
        json_object_put(root);
        return 0;
    }

    printf("\n%s%-36s  %s%s\n", cdrive_color(COLOR_BOLD), "NAME", "ID", cdrive_color(COLOR_RESET));
    printf("%s------------------------------------  --%s\n", cdrive_color(COLOR_BOLD), cdrive_color(COLOR_RESET));
    int n = json_object_array_length(drives);
    for (int i = 0; i < n; i++) {
        json_object *d = json_object_array_get_idx(drives, i);
        json_object *n_o = NULL, *id_o = NULL;
        json_object_object_get_ex(d, "name", &n_o);
        json_object_object_get_ex(d, "id", &id_o);
        printf("%-36.36s  %s%s%s\n",
               n_o ? json_object_get_string(n_o) : "-",
               cdrive_color(COLOR_YELLOW),
               id_o ? json_object_get_string(id_o) : "-",
               cdrive_color(COLOR_RESET));
    }
    printf("\n");
    json_object_put(root);
    return 0;
}

int cdrive_revisions_list(const char *ref) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }
    char file_id[256];
    if (cdrive_resolve_ref(ref, file_id, sizeof(file_id), NULL) != 0) return -1;

    char *enc_id = url_encode(file_id);
    if (!enc_id) return -1;
    char url[1024];
    snprintf(url, sizeof(url),
             "%s/%s/revisions?fields=revisions(id,modifiedTime,size,keepForever,lastModifyingUser(displayName))&pageSize=100",
             DRIVE_API_URL, enc_id);
    free(enc_id);

    APIResponse resp = {0};
    long http_code = 0;
    if (cdrive_api_request("GET", url, NULL, &resp, &http_code) != 0) {
        cdrive_print_api_error("Failed to list revisions", http_code, &resp);
        free(resp.data);
        return -1;
    }

    json_object *root = resp.data ? json_tokener_parse(resp.data) : NULL;
    free(resp.data);
    if (!root) return -1;

    json_object *revs = NULL;
    json_object_object_get_ex(root, "revisions", &revs);

    if (g_json_mode) {
        printf("%s\n", json_object_to_json_string(revs ? revs : root));
        json_object_put(root);
        return 0;
    }

    if (!revs || json_object_get_type(revs) != json_type_array || json_object_array_length(revs) == 0) {
        if (!g_quiet) print_info("No revisions found.");
        json_object_put(root);
        return 0;
    }

    printf("\n%s%-12s  %10s  %-20s  %s%s\n",
           cdrive_color(COLOR_BOLD), "REV ID", "SIZE", "MODIFIED", "BY", cdrive_color(COLOR_RESET));
    printf("%s------------  ----------  --------------------  --%s\n",
           cdrive_color(COLOR_BOLD), cdrive_color(COLOR_RESET));
    int n = json_object_array_length(revs);
    for (int i = 0; i < n; i++) {
        json_object *rv = json_object_array_get_idx(revs, i);
        json_object *id_o = NULL, *s_o = NULL, *m_o = NULL, *u_o = NULL, *dn_o = NULL;
        json_object_object_get_ex(rv, "id", &id_o);
        json_object_object_get_ex(rv, "size", &s_o);
        json_object_object_get_ex(rv, "modifiedTime", &m_o);
        char sz[16] = "-";
        if (s_o && json_object_get_string(s_o)) {
            cdrive_format_bytes(sz, sizeof(sz), strtod(json_object_get_string(s_o), NULL));
        }
        const char *mod = m_o ? json_object_get_string(m_o) : "-";
        char ms[21];
        snprintf(ms, sizeof(ms), "%.19s", mod ? mod : "-");
        if (ms[10] == 'T') ms[10] = ' ';
        const char *who = "-";
        if (json_object_object_get_ex(rv, "lastModifyingUser", &u_o) &&
            json_object_object_get_ex(u_o, "displayName", &dn_o) &&
            json_object_get_string(dn_o)) {
            who = json_object_get_string(dn_o);
        }
        printf("%-12s  %10s  %-20s  %s\n",
               id_o ? json_object_get_string(id_o) : "-",
               sz, ms, who);
    }
    printf("\n");
    json_object_put(root);
    return 0;
}

int cdrive_revisions_pull(const char *ref, const char *rev_id, const char *out_name) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }
    char file_id[256];
    if (cdrive_resolve_ref(ref, file_id, sizeof(file_id), NULL) != 0) return -1;

    char *enc_id = url_encode(file_id);
    char *enc_rv = url_encode(rev_id);
    if (!enc_id || !enc_rv) {
        free(enc_id);
        free(enc_rv);
        return -1;
    }
    char url[1024];
    snprintf(url, sizeof(url), "%s/%s/revisions/%s?alt=media", DRIVE_API_URL, enc_id, enc_rv);
    free(enc_id);
    free(enc_rv);

    char final_name[MAX_PATH_SIZE];
    if (out_name && out_name[0]) {
        snprintf(final_name, sizeof(final_name), "%s", out_name);
    } else {
        snprintf(final_name, sizeof(final_name), "revision_%s", rev_id);
    }

    FILE *fp = fopen(final_name, "wb");
    if (!fp) {
        print_error("Could not open output file.");
        return -1;
    }
    long http_code = 0;
    int rc = cdrive_api_stream_to_fp(url, fp, &http_code);
    fclose(fp);
    if (rc != 0) {
        unlink(final_name);
        print_error("Failed to download revision.");
        if (http_code > 0) fprintf(stderr, "HTTP Error: %ld\n", http_code);
        return -1;
    }
    if (g_json_mode) {
        json_object *o = json_object_new_object();
        json_object_object_add(o, "status", json_object_new_string("success"));
        json_object_object_add(o, "file_id", json_object_new_string(file_id));
        json_object_object_add(o, "revision_id", json_object_new_string(rev_id));
        json_object_object_add(o, "saved_as", json_object_new_string(final_name));
        printf("%s\n", json_object_to_json_string(o));
        json_object_put(o);
    } else if (!g_quiet) {
        print_success("Revision downloaded.");
        printf("  Saved as: %s\n", final_name);
    }
    return 0;
}

int cdrive_revisions_rm(const char *ref, const char *rev_id, int assume_yes) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }
    char file_id[256];
    if (cdrive_resolve_ref(ref, file_id, sizeof(file_id), NULL) != 0) return -1;

    char prompt[512];
    snprintf(prompt, sizeof(prompt), "Permanently delete revision '%s' of '%s'?", rev_id, file_id);
    if (!cdrive_confirm(prompt, assume_yes)) {
        print_error("Aborted.");
        return -1;
    }

    char *enc_id = url_encode(file_id);
    char *enc_rv = url_encode(rev_id);
    if (!enc_id || !enc_rv) {
        free(enc_id);
        free(enc_rv);
        return -1;
    }
    char url[1024];
    snprintf(url, sizeof(url), "%s/%s/revisions/%s", DRIVE_API_URL, enc_id, enc_rv);
    free(enc_id);
    free(enc_rv);

    APIResponse resp = {0};
    long http_code = 0;
    if (cdrive_api_request("DELETE", url, NULL, &resp, &http_code) != 0) {
        cdrive_print_api_error("Failed to delete revision", http_code, &resp);
        free(resp.data);
        return -1;
    }
    free(resp.data);

    if (g_json_mode) {
        json_object *o = json_object_new_object();
        json_object_object_add(o, "status", json_object_new_string("success"));
        json_object_object_add(o, "file_id", json_object_new_string(file_id));
        json_object_object_add(o, "revision_id", json_object_new_string(rev_id));
        printf("%s\n", json_object_to_json_string(o));
        json_object_put(o);
    } else if (!g_quiet) {
        print_success("Revision deleted.");
    }
    return 0;
}

int cdrive_set_starred(const char *ref, int starred) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }
    char file_id[256];
    if (cdrive_resolve_ref(ref, file_id, sizeof(file_id), NULL) != 0) return -1;

    char *enc_id = url_encode(file_id);
    if (!enc_id) return -1;
    char url[1024];
    snprintf(url, sizeof(url), "%s/%s?fields=id,name,starred&supportsAllDrives=true", DRIVE_API_URL, enc_id);
    free(enc_id);

    APIResponse resp = {0};
    long http_code = 0;
    const char *body = starred ? "{\"starred\":true}" : "{\"starred\":false}";
    if (cdrive_api_request("PATCH", url, body, &resp, &http_code) != 0) {
        cdrive_print_api_error("Failed to update starred state", http_code, &resp);
        free(resp.data);
        return -1;
    }
    free(resp.data);

    if (g_json_mode) {
        json_object *o = json_object_new_object();
        json_object_object_add(o, "status", json_object_new_string("success"));
        json_object_object_add(o, "id", json_object_new_string(file_id));
        json_object_object_add(o, "starred", json_object_new_boolean(starred));
        printf("%s\n", json_object_to_json_string(o));
        json_object_put(o);
    } else if (!g_quiet) {
        print_success(starred ? "Item starred." : "Item unstarred.");
    }
    return 0;
}

int cdrive_verify(const char *local_path, const char *ref) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }
    char local_md5[33];
    if (cdrive_md5_file(local_path, local_md5) != 0) {
        print_error("Failed to read local file for MD5 checksum.");
        return -1;
    }

    char file_id[256];
    if (cdrive_resolve_ref(ref, file_id, sizeof(file_id), NULL) != 0) return -1;

    json_object *meta = NULL;
    if (cdrive_api_get_file_meta(file_id, "id,name,md5Checksum,size", &meta) != 0) return -1;

    json_object *md5_o = NULL;
    if (!json_object_object_get_ex(meta, "md5Checksum", &md5_o) || !json_object_get_string(md5_o)) {
        json_object_put(meta);
        print_error("Remote item has no MD5 checksum (folders and Google Docs do not expose MD5).");
        return -1;
    }
    const char *remote_md5 = json_object_get_string(md5_o);
    int match = cdrive_ct_equal(local_md5, remote_md5);

    if (g_json_mode) {
        json_object *o = json_object_new_object();
        json_object_object_add(o, "match", json_object_new_boolean(match));
        json_object_object_add(o, "local_md5", json_object_new_string(local_md5));
        json_object_object_add(o, "remote_md5", json_object_new_string(remote_md5));
        json_object_object_add(o, "file_id", json_object_new_string(file_id));
        printf("%s\n", json_object_to_json_string(o));
        json_object_put(o);
    } else if (match) {
        print_success("MD5 match!");
        printf("  %s\n", local_md5);
    } else {
        print_error("MD5 mismatch!");
        fprintf(stderr, "  Local:  %s\n  Remote: %s\n", local_md5, remote_md5);
    }

    json_object_put(meta);
    return match ? 0 : -1;
}

int cdrive_shortcut(const char *target_ref, const char *name, const char *dest_folder_ref) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }
    char target_id[256];
    if (cdrive_resolve_ref(target_ref, target_id, sizeof(target_id), NULL) != 0) return -1;

    char dest_id[256] = "root";
    if (dest_folder_ref && dest_folder_ref[0]) {
        if (cdrive_resolve_ref(dest_folder_ref, dest_id, sizeof(dest_id), NULL) != 0) return -1;
    }

    char resolved_name[256] = {0};
    if (name && name[0]) {
        snprintf(resolved_name, sizeof(resolved_name), "%s", name);
    } else {
        json_object *meta = NULL;
        if (cdrive_api_get_file_meta(target_id, "name", &meta) == 0) {
            json_object *n_o = NULL;
            if (json_object_object_get_ex(meta, "name", &n_o) && json_object_get_string(n_o)) {
                snprintf(resolved_name, sizeof(resolved_name), "%s", json_object_get_string(n_o));
            }
            json_object_put(meta);
        }
        if (!resolved_name[0]) snprintf(resolved_name, sizeof(resolved_name), "Shortcut");
    }

    json_object *body = json_object_new_object();
    json_object_object_add(body, "name", json_object_new_string(resolved_name));
    json_object_object_add(body, "mimeType", json_object_new_string("application/vnd.google-apps.shortcut"));
    json_object *sd = json_object_new_object();
    json_object_object_add(sd, "targetId", json_object_new_string(target_id));
    json_object_object_add(body, "shortcutDetails", sd);
    if (strcmp(dest_id, "root") != 0) {
        json_object *parents = json_object_new_array();
        json_object_array_add(parents, json_object_new_string(dest_id));
        json_object_object_add(body, "parents", parents);
    }

    APIResponse resp = {0};
    long http_code = 0;
    int rc = cdrive_api_request("POST", DRIVE_API_URL "?fields=id,name&supportsAllDrives=true",
                                json_object_to_json_string(body), &resp, &http_code);
    json_object_put(body);
    if (rc != 0) {
        cdrive_print_api_error("Failed to create shortcut", http_code, &resp);
        free(resp.data);
        return -1;
    }

    json_object *root = resp.data ? json_tokener_parse(resp.data) : NULL;
    free(resp.data);
    if (g_json_mode) {
        if (root) {
            json_object_object_add(root, "status", json_object_new_string("success"));
            json_object_object_add(root, "target_id", json_object_new_string(target_id));
            printf("%s\n", json_object_to_json_string(root));
        } else {
            printf("{\"status\":\"success\"}\n");
        }
    } else if (!g_quiet) {
        print_success("Shortcut created!");
        if (root) {
            json_object *id_o = NULL;
            if (json_object_object_get_ex(root, "id", &id_o) && json_object_get_string(id_o)) {
                printf("  ID: %s\n", json_object_get_string(id_o));
            }
        }
    }
    if (root) json_object_put(root);
    return 0;
}
