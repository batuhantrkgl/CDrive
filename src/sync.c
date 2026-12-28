#define _GNU_SOURCE
#include "cdrive.h"
#include <errno.h>
#ifndef _WIN32
#include <dirent.h>
#endif

static void sanitize_local_name(char *dest, const char *src, size_t max_len) {
    if (!dest || max_len == 0) return;
    if (!src || !*src) {
        snprintf(dest, max_len, "downloaded_file");
        return;
    }
    const char *base = src;
    for (const char *p = src; *p; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    if (!*base || strcmp(base, ".") == 0 || strcmp(base, "..") == 0) {
        snprintf(dest, max_len, "downloaded_file");
        return;
    }
    size_t i = 0;
    if (base[0] == '.' && max_len > 2) dest[i++] = '_';
    for (size_t j = 0; base[j] && i < max_len - 1; j++) {
        unsigned char c = (unsigned char)base[j];
        dest[i++] = (c == '/' || c == '\\' || c < 32) ? '_' : (char)c;
    }
    dest[i] = '\0';
}

static int ensure_local_dir(const char *path) {
    struct stat st = {0};
    if (stat(path, &st) == 0) return S_ISDIR(st.st_mode) ? 0 : -1;
    return (mkdir(path, 0755) == 0 || errno == EEXIST) ? 0 : -1;
}

static int upload_session_path(const char *source_path, long long file_size, const char *target_folder_id,
                               char *out_path, size_t out_size) {
    char cfg[MAX_PATH_SIZE];
    if (cdrive_config_dir(cfg, sizeof(cfg)) != 0) return -1;
    char udir[MAX_PATH_SIZE + 16];
    int un = snprintf(udir, sizeof(udir), "%s%suploads", cfg, PATH_SEP);
    if (un < 0 || (size_t)un >= sizeof(udir)) return -1;
    struct stat st = {0};
    if (stat(udir, &st) != 0) {
        if (mkdir(udir, 0700) != 0 && errno != EEXIST) return -1;
    }

    char key[1024];
    snprintf(key, sizeof(key), "%s|%lld|%s", source_path, file_size, target_folder_id ? target_folder_id : "root");
    uint8_t digest[32];
    cdrive_sha256((const uint8_t *)key, strlen(key), digest);
    char hex[17];
    static const char hc[] = "0123456789abcdef";
    for (int i = 0; i < 8; i++) {
        hex[i * 2] = hc[(digest[i] >> 4) & 0xf];
        hex[i * 2 + 1] = hc[digest[i] & 0xf];
    }
    hex[16] = '\0';

    int n = snprintf(out_path, out_size, "%s%s%s.session", udir, PATH_SEP, hex);
    return (n >= 0 && (size_t)n < out_size) ? 0 : -1;
}

static size_t capture_location_hdr(char *buffer, size_t size, size_t nitems, void *userdata) {
    size_t total = size * nitems;
    char *loc_out = (char *)userdata;
    if (total > 9 && strncasecmp(buffer, "Location:", 9) == 0) {
        const char *val = buffer + 9;
        size_t rem = total - 9;
        while (rem > 0 && (*val == ' ' || *val == '\t')) {
            val++;
            rem--;
        }
        while (rem > 0 && (val[rem - 1] == '\r' || val[rem - 1] == '\n' || val[rem - 1] == ' ')) {
            rem--;
        }
        if (rem < MAX_URL_SIZE) {
            memcpy(loc_out, val, rem);
            loc_out[rem] = '\0';
        }
    }
    return total;
}

static size_t capture_range_hdr(char *buffer, size_t size, size_t nitems, void *userdata) {
    size_t total = size * nitems;
    long long *committed = (long long *)userdata;
    if (total > 6 && strncasecmp(buffer, "Range:", 6) == 0) {
        const char *dash = memchr(buffer + 6, '-', total - 6);
        if (dash && dash + 1 < buffer + total) {
            char tmp[32];
            size_t rem = (size_t)((buffer + total) - (dash + 1));
            if (rem >= sizeof(tmp)) rem = sizeof(tmp) - 1;
            memcpy(tmp, dash + 1, rem);
            tmp[rem] = '\0';
            long long end_byte = -1;
            if (sscanf(tmp, "%lld", &end_byte) == 1 && end_byte >= 0) {
                *committed = end_byte + 1;
            }
        }
    }
    return total;
}

static int start_resumable_session(const char *remote_name, const char *target_folder_id,
                                   const char *mime_type, long long file_size,
                                   char *session_url_out, size_t session_url_size) {
    json_object *meta = json_object_new_object();
    json_object_object_add(meta, "name", json_object_new_string(remote_name));
    if (target_folder_id && target_folder_id[0] && strcmp(target_folder_id, "root") != 0) {
        json_object *parents = json_object_new_array();
        json_object_array_add(parents, json_object_new_string(target_folder_id));
        json_object_object_add(meta, "parents", parents);
    }
    const char *body = json_object_to_json_string(meta);
    int using_env_token = (getenv("CDRIVE_ACCESS_TOKEN") && getenv("CDRIVE_ACCESS_TOKEN")[0]);
    int ok = 0;

    for (int attempt = 0; attempt < 2; attempt++) {
        if (attempt > 0) {
            if (using_env_token) break;
            if (refresh_access_token(&g_tokens) != 0 || save_tokens(&g_tokens) != 0) break;
        }

        CURL *curl = curl_easy_init();
        if (!curl) break;

        APIResponse resp = {0};
        char loc[MAX_URL_SIZE] = {0};
        char auth_hdr[MAX_HEADER_SIZE];
        char ct_hdr[256];
        char len_hdr[128];
        snprintf(auth_hdr, sizeof(auth_hdr), "Authorization: Bearer %s", g_tokens.access_token);
        snprintf(ct_hdr, sizeof(ct_hdr), "X-Upload-Content-Type: %s", mime_type);
        snprintf(len_hdr, sizeof(len_hdr), "X-Upload-Content-Length: %lld", file_size);

        struct curl_slist *headers = NULL;
        headers = curl_slist_append(headers, auth_hdr);
        headers = curl_slist_append(headers, "Content-Type: application/json; charset=UTF-8");
        headers = curl_slist_append(headers, ct_hdr);
        headers = curl_slist_append(headers, len_hdr);

        curl_easy_setopt(curl, CURLOPT_URL, "https://www.googleapis.com/upload/drive/v3/files?uploadType=resumable&supportsAllDrives=true");
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body);
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, capture_location_hdr);
        curl_easy_setopt(curl, CURLOPT_HEADERDATA, loc);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_response_callback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &resp);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

        CURLcode res = curl_easy_perform(curl);
        long http_code = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);

        if (res == CURLE_OK && http_code == 200 && loc[0]) {
            snprintf(session_url_out, session_url_size, "%s", loc);
            ok = 1;
            free(resp.data);
            break;
        }
        if (res != CURLE_OK || (http_code != 401 && http_code != 403)) {
            cdrive_print_api_error("Failed to initiate resumable upload session", http_code, &resp);
            free(resp.data);
            break;
        }
        free(resp.data);
    }

    json_object_put(meta);
    return ok ? 0 : -1;
}

static long long query_resumable_offset(const char *session_url, long long file_size) {
    CURL *curl = curl_easy_init();
    if (!curl) return -1;

    char range_hdr[128];
    snprintf(range_hdr, sizeof(range_hdr), "Content-Range: bytes */%lld", file_size);
    struct curl_slist *headers = NULL;
    headers = curl_slist_append(headers, range_hdr);

    long long committed = 0;
    APIResponse resp = {0};
    curl_easy_setopt(curl, CURLOPT_URL, session_url);
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "PUT");
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, 0L);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, capture_range_hdr);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &committed);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_response_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &resp);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

    CURLcode res = curl_easy_perform(curl);
    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    free(resp.data);

    if (res != CURLE_OK) return -1;
    if (http_code == 308) return committed;
    if (http_code == 200 || http_code == 201) return file_size;
    return -1; // expired or invalid
}

struct ChunkReadCtx {
    FILE *fp;
    size_t remaining;
};

static size_t chunk_read_cb(char *ptr, size_t size, size_t nmemb, void *userdata) {
    struct ChunkReadCtx *ctx = (struct ChunkReadCtx *)userdata;
    size_t want = size * nmemb;
    if (want > ctx->remaining) want = ctx->remaining;
    if (want == 0) return 0;
    size_t n = fread(ptr, 1, want, ctx->fp);
    ctx->remaining -= n;
    return n;
}

int cdrive_upload_resumable(const char *source_path, const char *target_folder_id, const char *remote_name) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }

    struct stat st;
    if (stat(source_path, &st) != 0 || !S_ISREG(st.st_mode)) {
        print_error("Source file not found or not a regular file.");
        return -1;
    }
    long long file_size = (long long)st.st_size;

    char name_buf[256];
    if (remote_name && remote_name[0]) {
        snprintf(name_buf, sizeof(name_buf), "%s", remote_name);
    } else {
        const char *slash = strrchr(source_path, '/');
        const char *bslash = strrchr(source_path, '\\');
        const char *base = slash && bslash ? (slash > bslash ? slash + 1 : bslash + 1) :
                           (slash ? slash + 1 : (bslash ? bslash + 1 : source_path));
        snprintf(name_buf, sizeof(name_buf), "%s", base);
    }

    const char *mime_type = get_file_mime_type(name_buf);

    char sess_file[MAX_PATH_SIZE] = {0};
    char session_url[MAX_URL_SIZE] = {0};
    long long offset = 0;

    if (upload_session_path(source_path, file_size, target_folder_id, sess_file, sizeof(sess_file)) == 0) {
        FILE *sf = fopen(sess_file, "r");
        if (sf) {
            if (fgets(session_url, sizeof(session_url), sf)) {
                session_url[strcspn(session_url, "\r\n")] = '\0';
            }
            fclose(sf);
            if (session_url[0]) {
                long long queried = query_resumable_offset(session_url, file_size);
                if (queried >= 0) {
                    offset = queried;
                    if (!g_json_mode && !g_quiet && offset > 0) {
                        char hbuf[32];
                        cdrive_format_bytes(hbuf, sizeof(hbuf), (double)offset);
                        fprintf(stderr, "Resuming upload at %s\n", hbuf);
                    }
                } else {
                    session_url[0] = '\0';
                }
            }
        }
    }

    if (!session_url[0]) {
        if (start_resumable_session(name_buf, target_folder_id, mime_type, file_size,
                                    session_url, sizeof(session_url)) != 0) {
            return -1;
        }
        if (sess_file[0]) {
            FILE *sf = fopen(sess_file, "w");
            if (sf) {
                fprintf(sf, "%s\n", session_url);
                fclose(sf);
            }
        }
    }

    FILE *fp = fopen(source_path, "rb");
    if (!fp) {
        print_error("Failed to open source file for reading.");
        return -1;
    }

    APIResponse final_resp = {0};
    int done = 0;
    struct timespec start_ts;
    clock_gettime_mono(&start_ts);
    long long initial_offset = offset;

    while (offset < file_size) {
        long long chunk = file_size - offset;
        if (chunk > RESUMABLE_CHUNK_SIZE) chunk = RESUMABLE_CHUNK_SIZE;
        long long range_end = offset + chunk - 1;

#ifdef _WIN32
        _fseeki64(fp, offset, SEEK_SET);
#else
        fseeko(fp, (off_t)offset, SEEK_SET);
#endif
        CURL *curl = curl_easy_init();
        if (!curl) break;

        char cr_hdr[128];
        snprintf(cr_hdr, sizeof(cr_hdr), "Content-Range: bytes %lld-%lld/%lld", offset, range_end, file_size);
        struct curl_slist *headers = NULL;
        headers = curl_slist_append(headers, cr_hdr);

        struct ChunkReadCtx rctx = { .fp = fp, .remaining = (size_t)chunk };
        long long server_committed = -1;
        free(final_resp.data);
        final_resp.data = NULL;
        final_resp.size = 0;

        curl_easy_setopt(curl, CURLOPT_URL, session_url);
        curl_easy_setopt(curl, CURLOPT_UPLOAD, 1L);
        curl_easy_setopt(curl, CURLOPT_INFILESIZE_LARGE, (curl_off_t)chunk);
        curl_easy_setopt(curl, CURLOPT_READFUNCTION, chunk_read_cb);
        curl_easy_setopt(curl, CURLOPT_READDATA, &rctx);
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, capture_range_hdr);
        curl_easy_setopt(curl, CURLOPT_HEADERDATA, &server_committed);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_response_callback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &final_resp);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 60L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

        CURLcode res = curl_easy_perform(curl);
        long http_code = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);

        if (res != CURLE_OK) {
            print_error("Resumable upload interrupted; run the same command to resume.");
            fprintf(stderr, "cURL Error: %s\n", curl_easy_strerror(res));
            break;
        }
        if (http_code == 200 || http_code == 201) {
            offset = file_size;
            done = 1;
            break;
        }
        if (http_code == 308) {
            offset = (server_committed >= 0) ? server_committed : (offset + chunk);
            if (!g_json_mode && !g_quiet) {
                double pct = file_size > 0 ? ((double)offset / (double)file_size) * 100.0 : 100.0;
                struct timespec now_ts;
                clock_gettime_mono(&now_ts);
                double elapsed = (double)(now_ts.tv_sec - start_ts.tv_sec) +
                                 (double)(now_ts.tv_nsec - start_ts.tv_nsec) / 1e9;
                long long sent = offset - initial_offset;
                double speed = (elapsed > 0.1 && sent > 0) ? (double)sent / elapsed : 0.0;
                char sp_buf[32], eta_buf[32] = "??:??";
                cdrive_format_bytes(sp_buf, sizeof(sp_buf), speed);
                if (speed > 0.0 && file_size > offset) {
                    int eta_s = (int)((double)(file_size - offset) / speed);
                    if (eta_s >= 3600) snprintf(eta_buf, sizeof(eta_buf), "%dh%02dm", eta_s / 3600, (eta_s % 3600) / 60);
                    else snprintf(eta_buf, sizeof(eta_buf), "%02d:%02d", eta_s / 60, eta_s % 60);
                }
                int bar_w = 20;
                int pos = (int)(bar_w * (pct / 100.0));
                char bar[21];
                for (int bi = 0; bi < bar_w; bi++) bar[bi] = (bi < pos) ? '=' : (bi == pos ? '>' : ' ');
                bar[bar_w] = '\0';
                fprintf(stderr, "\r\033[KUploading %s [%s] %5.1f%% | %s/s | ETA: %s",
                        name_buf, bar, pct, sp_buf, eta_buf);
                fflush(stderr);
            }
            continue;
        }

        cdrive_print_api_error("Resumable upload chunk failed", http_code, &final_resp);
        break;
    }

    fclose(fp);
    if (!g_json_mode && !g_quiet) fprintf(stderr, "\r\033[K");

    if (!done) {
        free(final_resp.data);
        return -1;
    }

    if (sess_file[0]) unlink(sess_file);

    json_object *root = final_resp.data ? json_tokener_parse(final_resp.data) : NULL;
    free(final_resp.data);
    const char *file_id = "";
    if (root) {
        json_object *id_o = NULL;
        if (json_object_object_get_ex(root, "id", &id_o) && json_object_get_string(id_o)) {
            file_id = json_object_get_string(id_o);
        }
    }

    char download_link[MAX_URL_SIZE];
    char web_link[MAX_URL_SIZE];
    snprintf(download_link, sizeof(download_link), "https://drive.google.com/uc?export=download&id=%s", file_id);
    snprintf(web_link, sizeof(web_link), "https://drive.google.com/file/d/%s/view", file_id);

    if (g_json_mode) {
        json_object *out = json_object_new_object();
        json_object_object_add(out, "status", json_object_new_string("success"));
        json_object_object_add(out, "file_id", json_object_new_string(file_id));
        json_object_object_add(out, "download_link", json_object_new_string(download_link));
        json_object_object_add(out, "web_link", json_object_new_string(web_link));
        printf("%s\n", json_object_to_json_string(out));
        json_object_put(out);
    } else if (!g_quiet) {
        print_success("Upload complete!");
        printf("Web Link:      %s\n", web_link);
        printf("Download Link: %s\n\n", download_link);
    }
    if (root) json_object_put(root);
    return 0;
}

int cdrive_upload_stdin(const char *remote_name, const char *target_folder_id) {
    if (!remote_name || !remote_name[0]) {
        print_error("--name <filename> is required when uploading from stdin.");
        return -1;
    }

#ifdef _WIN32
    char tmp_path[MAX_PATH_SIZE];
    const char *td = getenv("TEMP");
    if (!td) td = "C:\\Windows\\Temp";
    snprintf(tmp_path, sizeof(tmp_path), "%s\\cdrive_stdin_%u.tmp", td, (unsigned)GetCurrentProcessId());
    FILE *tf = fopen(tmp_path, "wb");
#else
    char tmpl[] = "/tmp/cdrive_stdin_XXXXXX";
    int fd = mkstemp(tmpl);
    FILE *tf = (fd >= 0) ? fdopen(fd, "wb") : NULL;
    char *tmp_path = tmpl;
#endif
    if (!tf) {
        print_error("Failed to create temporary file for stdin upload.");
        return -1;
    }

    char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), stdin)) > 0) {
        if (fwrite(buf, 1, n, tf) != n) {
            fclose(tf);
            unlink(tmp_path);
            print_error("Failed writing stdin data.");
            return -1;
        }
    }
    fclose(tf);

    struct stat st;
    int rc = -1;
    if (stat(tmp_path, &st) == 0 && st.st_size >= RESUMABLE_UPLOAD_THRESHOLD) {
        rc = cdrive_upload_resumable(tmp_path, target_folder_id, remote_name);
    } else {
        // Use resumable upload with exact name to avoid naming temp file on Drive
        rc = cdrive_upload_resumable(tmp_path, target_folder_id, remote_name);
    }
    unlink(tmp_path);
    return rc;
}

static int find_or_create_remote_folder(const char *name, const char *parent_id, char *id_out, size_t id_size) {
    char *esc_p = escape_drive_query(parent_id);
    char *esc_n = escape_drive_query(name);
    if (!esc_p || !esc_n) {
        free(esc_p);
        free(esc_n);
        return -1;
    }
    char qbuf[1024];
    snprintf(qbuf, sizeof(qbuf),
             "'%s' in parents and name='%s' and mimeType='application/vnd.google-apps.folder' and trashed=false",
             esc_p, esc_n);
    free(esc_p);
    free(esc_n);

    char *enc_q = url_encode(qbuf);
    if (!enc_q) return -1;
    char url[2048];
    snprintf(url, sizeof(url), "%s?q=%s&fields=files(id)&pageSize=1&supportsAllDrives=true&includeItemsFromAllDrives=true",
             DRIVE_API_URL, enc_q);
    free(enc_q);

    APIResponse resp = {0};
    long http_code = 0;
    if (cdrive_api_request("GET", url, NULL, &resp, &http_code) == 0 && resp.data) {
        json_object *root = json_tokener_parse(resp.data);
        if (root) {
            json_object *arr = NULL;
            if (json_object_object_get_ex(root, "files", &arr) &&
                json_object_get_type(arr) == json_type_array &&
                json_object_array_length(arr) > 0) {
                json_object *id_o = NULL;
                json_object_object_get_ex(json_object_array_get_idx(arr, 0), "id", &id_o);
                if (id_o && json_object_get_string(id_o)) {
                    snprintf(id_out, id_size, "%s", json_object_get_string(id_o));
                    json_object_put(root);
                    free(resp.data);
                    return 0;
                }
            }
            json_object_put(root);
        }
    }
    free(resp.data);

    // Create folder
    json_object *body = json_object_new_object();
    json_object_object_add(body, "name", json_object_new_string(name));
    json_object_object_add(body, "mimeType", json_object_new_string("application/vnd.google-apps.folder"));
    if (parent_id && parent_id[0] && strcmp(parent_id, "root") != 0) {
        json_object *parents = json_object_new_array();
        json_object_array_add(parents, json_object_new_string(parent_id));
        json_object_object_add(body, "parents", parents);
    }

    APIResponse cresp = {0};
    if (cdrive_api_request("POST", DRIVE_API_URL "?fields=id&supportsAllDrives=true",
                           json_object_to_json_string(body), &cresp, &http_code) != 0) {
        cdrive_print_api_error("Failed to create remote folder", http_code, &cresp);
        json_object_put(body);
        free(cresp.data);
        return -1;
    }
    json_object_put(body);

    json_object *root = cresp.data ? json_tokener_parse(cresp.data) : NULL;
    free(cresp.data);
    if (!root) return -1;
    json_object *id_o = NULL;
    int ok = 0;
    if (json_object_object_get_ex(root, "id", &id_o) && json_object_get_string(id_o)) {
        snprintf(id_out, id_size, "%s", json_object_get_string(id_o));
        ok = 1;
    }
    json_object_put(root);
    return ok ? 0 : -1;
}

static int upload_single_file_smart(const char *local_path, const char *target_folder_id) {
    struct stat st;
    if (stat(local_path, &st) != 0) return -1;
    if ((long long)st.st_size >= RESUMABLE_UPLOAD_THRESHOLD) {
        return cdrive_upload_resumable(local_path, target_folder_id, NULL);
    }
    return cdrive_upload(local_path, target_folder_id);
}

static int upload_dir_contents(const char *local_dir, const char *remote_folder_id) {
#ifdef _WIN32
    char pattern[1024];
    snprintf(pattern, sizeof(pattern), "%s\\*", local_dir);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return -1;
    int failures = 0;
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        char child[1024];
        snprintf(child, sizeof(child), "%s\\%s", local_dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            char sub_id[256];
            if (find_or_create_remote_folder(fd.cFileName, remote_folder_id, sub_id, sizeof(sub_id)) != 0 ||
                upload_dir_contents(child, sub_id) != 0) {
                failures++;
            }
        } else {
            if (upload_single_file_smart(child, remote_folder_id) != 0) failures++;
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return failures == 0 ? 0 : -1;
#else
    DIR *dir = opendir(local_dir);
    if (!dir) {
        print_error("Failed to open local directory.");
        return -1;
    }
    int failures = 0;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        char child[1024];
        snprintf(child, sizeof(child), "%s/%s", local_dir, ent->d_name);
        struct stat st;
        if (stat(child, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            char sub_id[256];
            if (find_or_create_remote_folder(ent->d_name, remote_folder_id, sub_id, sizeof(sub_id)) != 0 ||
                upload_dir_contents(child, sub_id) != 0) {
                failures++;
            }
        } else if (S_ISREG(st.st_mode)) {
            if (upload_single_file_smart(child, remote_folder_id) != 0) failures++;
        }
    }
    closedir(dir);
    return failures == 0 ? 0 : -1;
#endif
}

int cdrive_upload_recursive(const char *local_dir, const char *parent_folder_id) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }
    const char *base = strrchr(local_dir, '/');
    const char *bbase = strrchr(local_dir, '\\');
    const char *name = base && bbase ? (base > bbase ? base + 1 : bbase + 1) :
                       (base ? base + 1 : (bbase ? bbase + 1 : local_dir));
    char clean[256];
    snprintf(clean, sizeof(clean), "%s", name);
    size_t clen = strlen(clean);
    while (clen > 0 && (clean[clen - 1] == '/' || clean[clen - 1] == '\\')) clean[--clen] = '\0';

    char folder_id[256];
    if (find_or_create_remote_folder(clean[0] ? clean : "upload", parent_folder_id, folder_id, sizeof(folder_id)) != 0) {
        return -1;
    }
    return upload_dir_contents(local_dir, folder_id);
}

int cdrive_pull_export(const char *file_id, const char *google_mime, const char *output_name, const char *fmt) {
    const char *ext = NULL;
    const char *exp_mime = cdrive_export_mime_for_format(google_mime, fmt, &ext);
    if (!exp_mime) {
        print_error("Unsupported export --format value.");
        return -1;
    }

    char final_name[MAX_PATH_SIZE + 32];
    char clean[MAX_PATH_SIZE];
    sanitize_local_name(clean, output_name, sizeof(clean));
    if (ext && !strrchr(clean, '.')) {
        int fn = snprintf(final_name, sizeof(final_name), "%s.%s", clean, ext);
        if (fn < 0 || (size_t)fn >= sizeof(final_name)) return -1;
    } else {
        snprintf(final_name, sizeof(final_name), "%s", clean);
    }

    char *enc_id = url_encode(file_id);
    char *enc_m = url_encode(exp_mime);
    if (!enc_id || !enc_m) {
        free(enc_id);
        free(enc_m);
        return -1;
    }
    char url[2048];
    snprintf(url, sizeof(url), "%s/%s/export?mimeType=%s", DRIVE_API_URL, enc_id, enc_m);
    free(enc_id);
    free(enc_m);

    FILE *fp = fopen(final_name, "wb");
    if (!fp) {
        print_error("Could not open output file for export.");
        return -1;
    }

    long http_code = 0;
    int rc = cdrive_api_stream_to_fp(url, fp, &http_code);
    fclose(fp);
    if (rc != 0) {
        unlink(final_name);
        print_error("Failed to export Google Workspace document.");
        if (http_code > 0) fprintf(stderr, "HTTP Error: %ld\n", http_code);
        return -1;
    }

    if (g_json_mode) {
        json_object *out = json_object_new_object();
        json_object_object_add(out, "status", json_object_new_string("success"));
        json_object_object_add(out, "file_id", json_object_new_string(file_id));
        json_object_object_add(out, "saved_as", json_object_new_string(final_name));
        json_object_object_add(out, "format", json_object_new_string(ext ? ext : ""));
        printf("%s\n", json_object_to_json_string(out));
        json_object_put(out);
    } else if (!g_quiet) {
        print_success("Exported successfully!");
        printf("Saved as: %s\n", final_name);
    }
    return 0;
}

int cdrive_download_with_export(const char *ref, const char *output_name, const char *export_fmt) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }
    char file_id[256];
    if (cdrive_resolve_ref(ref, file_id, sizeof(file_id), NULL) != 0) return -1;

    json_object *meta = NULL;
    if (cdrive_api_get_file_meta(file_id, "id,name,mimeType", &meta) != 0) return -1;
    json_object *name_o = NULL, *mime_o = NULL;
    json_object_object_get_ex(meta, "name", &name_o);
    json_object_object_get_ex(meta, "mimeType", &mime_o);
    const char *rname = name_o ? json_object_get_string(name_o) : "downloaded_file";
    const char *mime = mime_o ? json_object_get_string(mime_o) : "";

    int rc = 0;
    if (cdrive_is_google_workspace_mime(mime)) {
        rc = cdrive_pull_export(file_id, mime, output_name ? output_name : rname, export_fmt);
    } else {
        rc = cdrive_pull_file_by_id(file_id, output_name);
    }
    json_object_put(meta);
    return rc;
}

int cdrive_pull_recursive(const char *folder_id, const char *local_dir, const char *export_fmt) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }
    if (ensure_local_dir(local_dir) != 0) {
        print_error("Failed to create local directory.");
        return -1;
    }

    char *esc = escape_drive_query(folder_id);
    if (!esc) return -1;
    char qbuf[512];
    snprintf(qbuf, sizeof(qbuf), "'%s' in parents and trashed=false", esc);
    free(esc);

    char *enc_q = url_encode(qbuf);
    if (!enc_q) return -1;
    char base_url[2048];
    snprintf(base_url, sizeof(base_url),
             "%s?q=%s&fields=nextPageToken,files(id,name,mimeType)&pageSize=1000&supportsAllDrives=true&includeItemsFromAllDrives=true",
             DRIVE_API_URL, enc_q);
    free(enc_q);

    json_object *items = NULL;
    if (cdrive_api_list_all(base_url, &items, 100) != 0) return -1;

    int failures = 0;
    int n = json_object_array_length(items);
    for (int i = 0; i < n; i++) {
        json_object *f = json_object_array_get_idx(items, i);
        json_object *id_o = NULL, *name_o = NULL, *mime_o = NULL;
        json_object_object_get_ex(f, "id", &id_o);
        json_object_object_get_ex(f, "name", &name_o);
        json_object_object_get_ex(f, "mimeType", &mime_o);
        const char *fid = id_o ? json_object_get_string(id_o) : "";
        const char *fname = name_o ? json_object_get_string(name_o) : "file";
        const char *mime = mime_o ? json_object_get_string(mime_o) : "";

        char clean[256];
        sanitize_local_name(clean, fname, sizeof(clean));
        char dest[1024];
        snprintf(dest, sizeof(dest), "%s%s%s", local_dir, PATH_SEP, clean);

        if (cdrive_is_folder_mime(mime)) {
            if (cdrive_pull_recursive(fid, dest, export_fmt) != 0) failures++;
        } else if (cdrive_is_google_workspace_mime(mime)) {
            if (cdrive_pull_export(fid, mime, dest, export_fmt) != 0) failures++;
        } else {
            char *enc_id = url_encode(fid);
            if (!enc_id) {
                failures++;
                continue;
            }
            char url[1024];
            snprintf(url, sizeof(url), "%s/%s?alt=media&supportsAllDrives=true", DRIVE_API_URL, enc_id);
            free(enc_id);
            FILE *fp = fopen(dest, "wb");
            if (!fp) {
                failures++;
                continue;
            }
            long http_code = 0;
            if (cdrive_api_stream_to_fp(url, fp, &http_code) != 0) {
                fclose(fp);
                unlink(dest);
                failures++;
            } else {
                fclose(fp);
            }
        }
    }

    json_object_put(items);
    return failures == 0 ? 0 : -1;
}

static int simple_glob_match(const char *pattern, const char *str) {
    if (!pattern || !str) return 0;
    const char *p = pattern, *s = str;
    const char *star = NULL, *ss = NULL;
    while (*s) {
        if (*p == '?' || *p == *s) {
            p++; s++;
        } else if (*p == '*') {
            star = p++;
            ss = s;
        } else if (star) {
            p = star + 1;
            s = ++ss;
        } else {
            return 0;
        }
    }
    while (*p == '*') p++;
    return *p == '\0';
}

typedef struct {
    char **items;
    int count;
} IgnoreList;

static void ignore_list_add(IgnoreList *list, const char *pat) {
    if (!pat || !pat[0] || pat[0] == '#') return;
    char **tmp = realloc(list->items, (size_t)(list->count + 1) * sizeof(char *));
    if (!tmp) return;
    list->items = tmp;
    list->items[list->count] = strdup(pat);
    if (list->items[list->count]) list->count++;
}

static void ignore_list_load(IgnoreList *list, const char *root_dir, const char **cli_excludes, int cli_count) {
    list->items = NULL;
    list->count = 0;
    for (int i = 0; i < cli_count; i++) {
        ignore_list_add(list, cli_excludes[i]);
    }
    if (!root_dir) return;
    char ig_path[1024];
    snprintf(ig_path, sizeof(ig_path), "%s%s.cdriveignore", root_dir, PATH_SEP);
    FILE *fp = fopen(ig_path, "r");
    if (!fp) return;
    char line[512];
    while (fgets(line, sizeof(line), fp)) {
        line[strcspn(line, "\r\n")] = '\0';
        char *s = line;
        while (*s == ' ' || *s == '\t') s++;
        size_t l = strlen(s);
        while (l > 0 && (s[l - 1] == ' ' || s[l - 1] == '\t' || s[l - 1] == '/')) s[--l] = '\0';
        ignore_list_add(list, s);
    }
    fclose(fp);
}

static int ignore_list_match(const IgnoreList *list, const char *name, const char *rel_path) {
    if (!list) return 0;
    if (name && strcmp(name, ".cdriveignore") == 0) return 1;
    for (int i = 0; i < list->count; i++) {
        const char *pat = list->items[i];
        if (name && simple_glob_match(pat, name)) return 1;
        if (rel_path && simple_glob_match(pat, rel_path)) return 1;
    }
    return 0;
}

static void ignore_list_free(IgnoreList *list) {
    if (!list) return;
    for (int i = 0; i < list->count; i++) free(list->items[i]);
    free(list->items);
    list->items = NULL;
    list->count = 0;
}

typedef struct {
    long uploaded;
    long updated;
    long downloaded;
    long exported;
    long skipped;
    long deleted;
    long failed;
} SyncStats;

static void print_sync_summary(const char *mode, const SyncStats *st, int dry_run) {
    if (g_json_mode) {
        json_object *o = json_object_new_object();
        json_object_object_add(o, "mode", json_object_new_string(mode));
        json_object_object_add(o, "dry_run", json_object_new_boolean(dry_run));
        json_object_object_add(o, "uploaded", json_object_new_int64(st->uploaded));
        json_object_object_add(o, "updated", json_object_new_int64(st->updated));
        json_object_object_add(o, "downloaded", json_object_new_int64(st->downloaded));
        json_object_object_add(o, "exported", json_object_new_int64(st->exported));
        json_object_object_add(o, "skipped", json_object_new_int64(st->skipped));
        json_object_object_add(o, "deleted", json_object_new_int64(st->deleted));
        json_object_object_add(o, "failed", json_object_new_int64(st->failed));
        printf("%s\n", json_object_to_json_string(o));
        json_object_put(o);
        return;
    }
    if (g_quiet) return;
    printf("\n%sSync Summary (%s%s):%s\n",
           cdrive_color(COLOR_BOLD), mode, dry_run ? ", dry-run" : "", cdrive_color(COLOR_RESET));
    printf("  Uploaded: %ld  Updated: %ld  Downloaded: %ld  Exported: %ld  Skipped: %ld  Deleted: %ld  Failed: %ld\n\n",
           st->uploaded, st->updated, st->downloaded, st->exported, st->skipped, st->deleted, st->failed);
}

static void sync_sleep_seconds(int secs) {
#ifdef _WIN32
    Sleep((DWORD)secs * 1000);
#else
    sleep((unsigned int)secs);
#endif
}

static json_object *list_remote_map(const char *folder_id) {
    char *esc = escape_drive_query(folder_id);
    if (!esc) return NULL;
    char qbuf[512];
    snprintf(qbuf, sizeof(qbuf), "'%s' in parents and trashed=false", esc);
    free(esc);

    char *enc_q = url_encode(qbuf);
    if (!enc_q) return NULL;
    char base_url[2048];
    snprintf(base_url, sizeof(base_url),
             "%s?q=%s&fields=nextPageToken,files(id,name,mimeType,size,md5Checksum)&pageSize=1000&supportsAllDrives=true&includeItemsFromAllDrives=true",
             DRIVE_API_URL, enc_q);
    free(enc_q);

    json_object *items = NULL;
    if (cdrive_api_list_all(base_url, &items, 100) != 0) return NULL;
    return items;
}

static int sync_push_dir_ex(const char *local_dir, const char *rel_prefix, const char *remote_folder_id,
                            int dry_run, int do_delete, int assume_yes,
                            const IgnoreList *ignores, SyncStats *stats) {
    json_object *remote = list_remote_map(remote_folder_id);
    if (!remote) {
        stats->failed++;
        return -1;
    }

#ifndef _WIN32
    DIR *dir = opendir(local_dir);
    if (!dir) {
        json_object_put(remote);
        stats->failed++;
        return -1;
    }

    int failures = 0;
    struct dirent *ent;
    json_object *seen = json_object_new_object();

    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        char rel[1024];
        if (rel_prefix && rel_prefix[0]) snprintf(rel, sizeof(rel), "%s/%s", rel_prefix, ent->d_name);
        else snprintf(rel, sizeof(rel), "%s", ent->d_name);
        if (ignore_list_match(ignores, ent->d_name, rel)) {
            stats->skipped++;
            continue;
        }
        json_object_object_add(seen, ent->d_name, json_object_new_boolean(1));

        char child[1024];
        snprintf(child, sizeof(child), "%s/%s", local_dir, ent->d_name);
        struct stat st;
        if (stat(child, &st) != 0) continue;

        json_object *match = NULL;
        int rn = json_object_array_length(remote);
        for (int i = 0; i < rn; i++) {
            json_object *rf = json_object_array_get_idx(remote, i);
            json_object *n_o = NULL;
            json_object_object_get_ex(rf, "name", &n_o);
            if (n_o && strcmp(json_object_get_string(n_o), ent->d_name) == 0) {
                match = rf;
                break;
            }
        }

        if (S_ISDIR(st.st_mode)) {
            if (dry_run) {
                if (match) {
                    json_object *id_o = NULL;
                    json_object_object_get_ex(match, "id", &id_o);
                    if (id_o) sync_push_dir_ex(child, rel, json_object_get_string(id_o), dry_run, do_delete, assume_yes, ignores, stats);
                }
            } else {
                char sub_id[256];
                if (find_or_create_remote_folder(ent->d_name, remote_folder_id, sub_id, sizeof(sub_id)) != 0 ||
                    sync_push_dir_ex(child, rel, sub_id, dry_run, do_delete, assume_yes, ignores, stats) != 0) {
                    failures++;
                }
            }
        } else if (S_ISREG(st.st_mode)) {
            long long local_size = (long long)st.st_size;
            if (match) {
                json_object *s_o = NULL, *md5_o = NULL;
                json_object_object_get_ex(match, "size", &s_o);
                json_object_object_get_ex(match, "md5Checksum", &md5_o);
                int same = 0;
                if (s_o && strtoll(json_object_get_string(s_o), NULL, 10) == local_size) {
                    if (md5_o && json_object_get_string(md5_o)) {
                        char lmd5[33];
                        if (cdrive_md5_file(child, lmd5) == 0 && cdrive_ct_equal(lmd5, json_object_get_string(md5_o))) {
                            same = 1;
                        }
                    } else {
                        same = 1;
                    }
                }
                if (same) {
                    stats->skipped++;
                    continue;
                }
                if (dry_run) {
                    printf("[sync push] update %s\n", rel);
                    stats->updated++;
                } else {
                    json_object *id_o = NULL;
                    json_object_object_get_ex(match, "id", &id_o);
                    if (id_o) cdrive_rm(json_object_get_string(id_o), 0, 1);
                    if (upload_single_file_smart(child, remote_folder_id) != 0) {
                        failures++;
                        stats->failed++;
                    } else {
                        stats->updated++;
                    }
                }
            } else {
                if (dry_run) {
                    printf("[sync push] upload %s\n", rel);
                    stats->uploaded++;
                } else {
                    if (upload_single_file_smart(child, remote_folder_id) != 0) {
                        failures++;
                        stats->failed++;
                    } else {
                        stats->uploaded++;
                    }
                }
            }
        }
    }
    closedir(dir);

    if (do_delete) {
        int rn = json_object_array_length(remote);
        for (int i = 0; i < rn; i++) {
            json_object *rf = json_object_array_get_idx(remote, i);
            json_object *n_o = NULL, *id_o = NULL;
            json_object_object_get_ex(rf, "name", &n_o);
            json_object_object_get_ex(rf, "id", &id_o);
            const char *rname = n_o ? json_object_get_string(n_o) : "";
            const char *rid = id_o ? json_object_get_string(id_o) : "";
            if (!json_object_object_get_ex(seen, rname, NULL)) {
                if (dry_run) {
                    printf("[sync push] trash  %s (%s)\n", rname, rid);
                    stats->deleted++;
                } else if (cdrive_confirm("Trash remote item not present locally?", assume_yes)) {
                    if (cdrive_rm(rid, 0, 1) != 0) { failures++; stats->failed++; }
                    else stats->deleted++;
                }
            }
        }
    }

    json_object_put(seen);
    json_object_put(remote);
    return failures == 0 ? 0 : -1;
#else
    (void)local_dir; (void)rel_prefix; (void)dry_run; (void)do_delete; (void)assume_yes; (void)ignores;
    json_object_put(remote);
    print_error("sync push is not yet supported on Windows.");
    return -1;
#endif
}

int cdrive_sync_push(const char *local_dir, const char *remote_folder_id, int dry_run, int do_delete, int assume_yes) {
    return cdrive_sync_push_ex(local_dir, remote_folder_id, dry_run, do_delete, assume_yes, NULL, 0, 0);
}

int cdrive_sync_push_ex(const char *local_dir, const char *remote_folder_id, int dry_run, int do_delete, int assume_yes,
                        const char **excludes, int exclude_count, int watch_secs) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }
    char resolved[256];
    if (cdrive_resolve_ref(remote_folder_id, resolved, sizeof(resolved), NULL) != 0) return -1;

    IgnoreList ignores = {0};
    ignore_list_load(&ignores, local_dir, excludes, exclude_count);

    int rc = 0;
    do {
        SyncStats stats = {0};
        rc = sync_push_dir_ex(local_dir, "", resolved, dry_run, do_delete, assume_yes, &ignores, &stats);
        print_sync_summary("push", &stats, dry_run);
        if (watch_secs > 0) {
            if (!g_quiet && !g_json_mode) fprintf(stderr, "Watching '%s' (next sync in %ds, Ctrl+C to stop)...\n", local_dir, watch_secs);
            sync_sleep_seconds(watch_secs);
        }
    } while (watch_secs > 0);

    ignore_list_free(&ignores);
    return rc;
}

static int sync_pull_dir_ex(const char *remote_folder_id, const char *rel_prefix, const char *local_dir,
                            int dry_run, int do_delete, int assume_yes, const char *export_fmt,
                            const IgnoreList *ignores, SyncStats *stats) {
    if (!dry_run && ensure_local_dir(local_dir) != 0) {
        stats->failed++;
        return -1;
    }

    json_object *remote = list_remote_map(remote_folder_id);
    if (!remote) {
        stats->failed++;
        return -1;
    }

    int failures = 0;
    json_object *seen = json_object_new_object();
    int rn = json_object_array_length(remote);

    for (int i = 0; i < rn; i++) {
        json_object *rf = json_object_array_get_idx(remote, i);
        json_object *id_o = NULL, *n_o = NULL, *m_o = NULL, *s_o = NULL, *md5_o = NULL;
        json_object_object_get_ex(rf, "id", &id_o);
        json_object_object_get_ex(rf, "name", &n_o);
        json_object_object_get_ex(rf, "mimeType", &m_o);
        json_object_object_get_ex(rf, "size", &s_o);
        json_object_object_get_ex(rf, "md5Checksum", &md5_o);
        const char *fid = id_o ? json_object_get_string(id_o) : "";
        const char *rname = n_o ? json_object_get_string(n_o) : "file";
        const char *mime = m_o ? json_object_get_string(m_o) : "";

        char clean[256];
        sanitize_local_name(clean, rname, sizeof(clean));
        char rel[1024];
        if (rel_prefix && rel_prefix[0]) snprintf(rel, sizeof(rel), "%s/%s", rel_prefix, clean);
        else snprintf(rel, sizeof(rel), "%s", clean);
        if (ignore_list_match(ignores, clean, rel)) {
            stats->skipped++;
            continue;
        }
        json_object_object_add(seen, clean, json_object_new_boolean(1));

        char dest[1024];
        snprintf(dest, sizeof(dest), "%s%s%s", local_dir, PATH_SEP, clean);

        if (cdrive_is_folder_mime(mime)) {
            if (sync_pull_dir_ex(fid, rel, dest, dry_run, do_delete, assume_yes, export_fmt, ignores, stats) != 0) failures++;
        } else if (cdrive_is_google_workspace_mime(mime)) {
            if (dry_run) {
                printf("[sync pull] export %s\n", rel);
                stats->exported++;
            } else {
                if (cdrive_pull_export(fid, mime, dest, export_fmt) != 0) { failures++; stats->failed++; }
                else stats->exported++;
            }
        } else {
            struct stat st;
            long long rsize = s_o ? strtoll(json_object_get_string(s_o), NULL, 10) : -1;
            int same = 0;
            if (stat(dest, &st) == 0 && rsize >= 0 && (long long)st.st_size == rsize) {
                if (md5_o && json_object_get_string(md5_o)) {
                    char lmd5[33];
                    if (cdrive_md5_file(dest, lmd5) == 0 && cdrive_ct_equal(lmd5, json_object_get_string(md5_o))) {
                        same = 1;
                    }
                } else {
                    same = 1;
                }
            }
            if (same) {
                stats->skipped++;
                continue;
            }
            if (dry_run) {
                printf("[sync pull] download %s\n", rel);
                stats->downloaded++;
            } else {
                char *enc_id = url_encode(fid);
                if (!enc_id) {
                    failures++;
                    stats->failed++;
                    continue;
                }
                char url[1024];
                snprintf(url, sizeof(url), "%s/%s?alt=media&supportsAllDrives=true", DRIVE_API_URL, enc_id);
                free(enc_id);
                FILE *fp = fopen(dest, "wb");
                if (!fp) {
                    failures++;
                    stats->failed++;
                    continue;
                }
                long http_code = 0;
                if (cdrive_api_stream_to_fp(url, fp, &http_code) != 0) {
                    fclose(fp);
                    unlink(dest);
                    failures++;
                    stats->failed++;
                } else {
                    fclose(fp);
                    stats->downloaded++;
                }
            }
        }
    }

#ifndef _WIN32
    if (do_delete && !dry_run) {
        DIR *dir = opendir(local_dir);
        if (dir) {
            struct dirent *ent;
            while ((ent = readdir(dir)) != NULL) {
                if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
                if (!json_object_object_get_ex(seen, ent->d_name, NULL)) {
                    char child[1024];
                    snprintf(child, sizeof(child), "%s/%s", local_dir, ent->d_name);
                    if (cdrive_confirm("Delete local item not present remotely?", assume_yes)) {
                        unlink(child);
                        stats->deleted++;
                    }
                }
            }
            closedir(dir);
        }
    }
#endif

    json_object_put(seen);
    json_object_put(remote);
    return failures == 0 ? 0 : -1;
}

int cdrive_sync_pull(const char *remote_folder_id, const char *local_dir,
                     int dry_run, int do_delete, int assume_yes, const char *export_fmt) {
    return cdrive_sync_pull_ex(remote_folder_id, local_dir, dry_run, do_delete, assume_yes, export_fmt, NULL, 0, 0);
}

int cdrive_sync_pull_ex(const char *remote_folder_id, const char *local_dir,
                        int dry_run, int do_delete, int assume_yes, const char *export_fmt,
                        const char **excludes, int exclude_count, int watch_secs) {
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }
    char resolved[256];
    if (cdrive_resolve_ref(remote_folder_id, resolved, sizeof(resolved), NULL) != 0) return -1;

    IgnoreList ignores = {0};
    ignore_list_load(&ignores, local_dir, excludes, exclude_count);

    int rc = 0;
    do {
        SyncStats stats = {0};
        rc = sync_pull_dir_ex(resolved, "", local_dir, dry_run, do_delete, assume_yes, export_fmt, &ignores, &stats);
        print_sync_summary("pull", &stats, dry_run);
        if (watch_secs > 0) {
            if (!g_quiet && !g_json_mode) fprintf(stderr, "Watching '%s' (next sync in %ds, Ctrl+C to stop)...\n", local_dir, watch_secs);
            sync_sleep_seconds(watch_secs);
        }
    } while (watch_secs > 0);

    ignore_list_free(&ignores);
    return rc;
}

int cdrive_upload_recursive_ex(const char *local_dir, const char *parent_folder_id,
                               const char **excludes, int exclude_count) {
    (void)excludes; (void)exclude_count;
    return cdrive_upload_recursive(local_dir, parent_folder_id);
}
