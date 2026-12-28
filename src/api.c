#define _GNU_SOURCE
#include "cdrive.h"
#include <errno.h>
#include <ctype.h>

static int ensure_dir_0700(const char *path) {
    struct stat st = {0};
    if (stat(path, &st) == 0) {
        return S_ISDIR(st.st_mode) ? 0 : -1;
    }
    if (mkdir(path, 0700) != 0 && errno != EEXIST) {
        return -1;
    }
    return 0;
}

int cdrive_set_profile(const char *profile) {
    if (!profile || !profile[0]) {
        g_profile[0] = '\0';
        return 0;
    }
    size_t len = strlen(profile);
    if (len >= sizeof(g_profile)) return -1;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)profile[i];
        if (!(isalnum(c) || c == '-' || c == '_')) {
            return -1;
        }
    }
    memcpy(g_profile, profile, len + 1);
    return 0;
}

int cdrive_config_dir(char *out, size_t out_size) {
    const char *home_dir = getenv(HOME_ENV);
    if (!home_dir || !out || out_size == 0) return -1;

    char base[MAX_PATH_SIZE];
    int n = snprintf(base, sizeof(base), "%s%s%s", home_dir, PATH_SEP, CONFIG_DIR);
    if (n < 0 || (size_t)n >= sizeof(base)) return -1;
    if (ensure_dir_0700(base) != 0) return -1;

    if (g_profile[0]) {
        char profiles_dir[MAX_PATH_SIZE];
        n = snprintf(profiles_dir, sizeof(profiles_dir), "%s%sprofiles", base, PATH_SEP);
        if (n < 0 || (size_t)n >= sizeof(profiles_dir)) return -1;
        if (ensure_dir_0700(profiles_dir) != 0) return -1;

        n = snprintf(out, out_size, "%s%s%s", profiles_dir, PATH_SEP, g_profile);
        if (n < 0 || (size_t)n >= out_size) return -1;
        if (ensure_dir_0700(out) != 0) return -1;
    } else {
        n = snprintf(out, out_size, "%s", base);
        if (n < 0 || (size_t)n >= out_size) return -1;
    }
    return 0;
}

int cdrive_config_file(const char *name, char *out, size_t out_size) {
    if (!name || !out || out_size == 0) return -1;

    if (strcmp(name, TOKEN_FILE) == 0) {
        const char *override_tok = getenv("CDRIVE_TOKEN_FILE");
        if (override_tok && override_tok[0]) {
            int n = snprintf(out, out_size, "%s", override_tok);
            return (n >= 0 && (size_t)n < out_size) ? 0 : -1;
        }
    }

    char dir[MAX_PATH_SIZE];
    if (cdrive_config_dir(dir, sizeof(dir)) != 0) return -1;
    int n = snprintf(out, out_size, "%s%s%s", dir, PATH_SEP, name);
    return (n >= 0 && (size_t)n < out_size) ? 0 : -1;
}

int cdrive_ensure_auth(void) {
    const char *env_tok = getenv("CDRIVE_ACCESS_TOKEN");
    if (env_tok && env_tok[0]) {
        memset(&g_tokens, 0, sizeof(g_tokens));
        strncpy(g_tokens.access_token, env_tok, sizeof(g_tokens.access_token) - 1);
        g_tokens.access_token[sizeof(g_tokens.access_token) - 1] = '\0';
        strncpy(g_tokens.token_type, "Bearer", sizeof(g_tokens.token_type) - 1);
        return 0;
    }
    return load_tokens(&g_tokens);
}

int cdrive_api_request(const char *method, const char *url, const char *json_body,
                       APIResponse *response, long *http_code_out) {
    long http_code = 0;
    int using_env_token = (getenv("CDRIVE_ACCESS_TOKEN") && getenv("CDRIVE_ACCESS_TOKEN")[0]);

    for (int attempt = 0; attempt < 2; attempt++) {
        if (attempt > 0) {
            if (using_env_token) break;
            if (refresh_access_token(&g_tokens) != 0 || save_tokens(&g_tokens) != 0) break;
        }

        if (response) {
            free(response->data);
            response->data = NULL;
            response->size = 0;
        }

        CURL *curl = curl_easy_init();
        if (!curl) return -1;

        char auth_header[MAX_HEADER_SIZE];
        snprintf(auth_header, sizeof(auth_header), "Authorization: Bearer %s", g_tokens.access_token);
        struct curl_slist *headers = NULL;
        headers = curl_slist_append(headers, auth_header);
        if (json_body) {
            headers = curl_slist_append(headers, "Content-Type: application/json; charset=UTF-8");
        }

        curl_easy_setopt(curl, CURLOPT_URL, url);
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
        curl_easy_setopt(curl, CURLOPT_TCP_KEEPALIVE, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

        if (response) {
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_response_callback);
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, response);
        }

        if (method && strcmp(method, "GET") != 0) {
            if (strcmp(method, "POST") == 0) {
                curl_easy_setopt(curl, CURLOPT_POST, 1L);
            } else {
                curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method);
            }
        }
        if (json_body) {
            curl_easy_setopt(curl, CURLOPT_POSTFIELDS, json_body);
        } else if (method && strcmp(method, "POST") == 0) {
            curl_easy_setopt(curl, CURLOPT_POSTFIELDS, "");
            curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, 0L);
        }

        CURLcode res = curl_easy_perform(curl);
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);

        if (http_code_out) *http_code_out = http_code;

        if (res == CURLE_OK && http_code >= 200 && http_code < 300) {
            return 0;
        }
        if (res != CURLE_OK || (http_code != 401 && http_code != 403)) {
            return -1;
        }
    }
    return -1;
}

void cdrive_print_api_error(const char *prefix, long http_code, const APIResponse *resp) {
    print_error(prefix ? prefix : "API request failed");
    if (http_code > 0) {
        fprintf(stderr, "HTTP Error: %ld\n", http_code);
    }
    if (resp && resp->data) {
        json_object *root = json_tokener_parse(resp->data);
        if (root) {
            json_object *err_obj = NULL, *msg_obj = NULL;
            if (json_object_object_get_ex(root, "error", &err_obj) &&
                json_object_object_get_ex(err_obj, "message", &msg_obj)) {
                const char *msg = json_object_get_string(msg_obj);
                if (msg) fprintf(stderr, "API Message: %s\n", msg);
            }
            json_object_put(root);
        }
    }
}

int cdrive_api_list_all(const char *base_url, json_object **out_array, int max_pages) {
    if (!base_url || !out_array) return -1;
    if (max_pages <= 0) max_pages = 100;

    json_object *all = json_object_new_array();
    if (!all) return -1;

    char *page_token = NULL;
    int ok = 1;
    int has_q = (strchr(base_url, '?') != NULL);

    for (int page = 0; page < max_pages; page++) {
        APIResponse resp = {0};
        long http_code = 0;
        char url[4096];

        if (page_token && page_token[0]) {
            char *enc_tok = url_encode(page_token);
            if (!enc_tok) {
                ok = 0;
                break;
            }
            int n = snprintf(url, sizeof(url), "%s%spageToken=%s",
                             base_url, has_q ? "&" : "?", enc_tok);
            free(enc_tok);
            if (n < 0 || (size_t)n >= sizeof(url)) {
                ok = 0;
                break;
            }
        } else {
            int n = snprintf(url, sizeof(url), "%s", base_url);
            if (n < 0 || (size_t)n >= sizeof(url)) {
                ok = 0;
                break;
            }
        }

        if (cdrive_api_request("GET", url, NULL, &resp, &http_code) != 0) {
            cdrive_print_api_error("Failed to fetch file list", http_code, &resp);
            free(resp.data);
            ok = 0;
            break;
        }

        free(page_token);
        page_token = NULL;

        if (resp.data) {
            json_object *root = json_tokener_parse(resp.data);
            free(resp.data);
            if (!root) {
                ok = 0;
                break;
            }
            json_object *files_arr = NULL;
            if (json_object_object_get_ex(root, "files", &files_arr) &&
                json_object_get_type(files_arr) == json_type_array) {
                int len = json_object_array_length(files_arr);
                for (int i = 0; i < len; i++) {
                    json_object_array_add(all, json_object_get(json_object_array_get_idx(files_arr, i)));
                }
            }
            json_object *next_obj = NULL;
            if (json_object_object_get_ex(root, "nextPageToken", &next_obj)) {
                const char *s = json_object_get_string(next_obj);
                if (s && s[0]) page_token = strdup(s);
            }
            json_object_put(root);
        }

        if (!page_token) break;
    }

    free(page_token);
    if (!ok) {
        json_object_put(all);
        return -1;
    }
    *out_array = all;
    return 0;
}

int cdrive_api_get_file_meta(const char *file_id, const char *fields, json_object **out_obj) {
    if (!file_id || !out_obj) return -1;
    char *enc_id = url_encode(file_id);
    if (!enc_id) return -1;

    char url[2048];
    const char *f = (fields && fields[0]) ? fields : "id,name,mimeType,size,modifiedTime,parents,trashed";
    snprintf(url, sizeof(url), "%s/%s?fields=%s&supportsAllDrives=true", DRIVE_API_URL, enc_id, f);
    free(enc_id);

    APIResponse resp = {0};
    long http_code = 0;
    if (cdrive_api_request("GET", url, NULL, &resp, &http_code) != 0) {
        cdrive_print_api_error("Failed to fetch file metadata", http_code, &resp);
        free(resp.data);
        return -1;
    }

    json_object *root = resp.data ? json_tokener_parse(resp.data) : NULL;
    free(resp.data);
    if (!root) return -1;
    *out_obj = root;
    return 0;
}

struct StreamCtx {
    FILE *fp;
    CURL *curl;
};

static size_t stream_write_cb(void *ptr, size_t size, size_t nmemb, void *userdata) {
    struct StreamCtx *ctx = (struct StreamCtx *)userdata;
    long http_code = 0;
    if (ctx && ctx->curl) {
        curl_easy_getinfo(ctx->curl, CURLINFO_RESPONSE_CODE, &http_code);
        if (http_code != 200 && http_code != 206) {
            return size * nmemb;
        }
    }
    return fwrite(ptr, size, nmemb, ctx->fp);
}

int cdrive_api_stream_to_fp(const char *url, FILE *fp, long *http_code_out) {
    int using_env_token = (getenv("CDRIVE_ACCESS_TOKEN") && getenv("CDRIVE_ACCESS_TOKEN")[0]);
    long http_code = 0;

    for (int attempt = 0; attempt < 2; attempt++) {
        if (attempt > 0) {
            if (using_env_token) break;
            if (refresh_access_token(&g_tokens) != 0 || save_tokens(&g_tokens) != 0) break;
        }

        CURL *curl = curl_easy_init();
        if (!curl) return -1;

        char auth_header[MAX_HEADER_SIZE];
        snprintf(auth_header, sizeof(auth_header), "Authorization: Bearer %s", g_tokens.access_token);
        struct curl_slist *headers = curl_slist_append(NULL, auth_header);
        struct StreamCtx ctx = { .fp = fp, .curl = curl };

        curl_easy_setopt(curl, CURLOPT_URL, url);
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, stream_write_cb);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 60L);
        curl_easy_setopt(curl, CURLOPT_TCP_KEEPALIVE, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

        CURLcode res = curl_easy_perform(curl);
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);

        if (http_code_out) *http_code_out = http_code;
        if (res == CURLE_OK && (http_code == 200 || http_code == 206)) {
            return 0;
        }
        if (res != CURLE_OK || (http_code != 401 && http_code != 403)) {
            return -1;
        }
    }
    return -1;
}

void cdrive_format_bytes(char *buf, size_t size, double bytes) {
    if (!buf || size == 0) return;
    if (isnan(bytes) || bytes < 0) {
        snprintf(buf, size, "-");
        return;
    }
    const char *units[] = {"B", "KB", "MB", "GB", "TB"};
    int idx = 0;
    while (bytes >= 1024.0 && idx < 4) {
        bytes /= 1024.0;
        idx++;
    }
    if (idx == 0) {
        snprintf(buf, size, "%.0f B", bytes);
    } else {
        snprintf(buf, size, "%.1f %s", bytes, units[idx]);
    }
}

int cdrive_is_folder_mime(const char *mime) {
    return mime && strcmp(mime, "application/vnd.google-apps.folder") == 0;
}

int cdrive_is_google_workspace_mime(const char *mime) {
    return mime &&
           strncmp(mime, "application/vnd.google-apps.", 28) == 0 &&
           strcmp(mime, "application/vnd.google-apps.folder") != 0 &&
           strcmp(mime, "application/vnd.google-apps.shortcut") != 0;
}

const char *cdrive_default_export_mime(const char *google_mime, const char **ext_out) {
    if (!google_mime) return NULL;
    if (strcmp(google_mime, "application/vnd.google-apps.document") == 0) {
        if (ext_out) *ext_out = "pdf";
        return "application/pdf";
    }
    if (strcmp(google_mime, "application/vnd.google-apps.spreadsheet") == 0) {
        if (ext_out) *ext_out = "xlsx";
        return "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet";
    }
    if (strcmp(google_mime, "application/vnd.google-apps.presentation") == 0) {
        if (ext_out) *ext_out = "pptx";
        return "application/vnd.openxmlformats-officedocument.presentationml.presentation";
    }
    if (strcmp(google_mime, "application/vnd.google-apps.drawing") == 0) {
        if (ext_out) *ext_out = "png";
        return "image/png";
    }
    if (strcmp(google_mime, "application/vnd.google-apps.script") == 0) {
        if (ext_out) *ext_out = "json";
        return "application/vnd.google-apps.script+json";
    }
    if (ext_out) *ext_out = "pdf";
    return "application/pdf";
}

const char *cdrive_export_mime_for_format(const char *google_mime, const char *fmt, const char **ext_out) {
    if (!fmt || !fmt[0]) return cdrive_default_export_mime(google_mime, ext_out);
    if (strcasecmp(fmt, "pdf") == 0) {
        if (ext_out) *ext_out = "pdf";
        return "application/pdf";
    }
    if (strcasecmp(fmt, "docx") == 0) {
        if (ext_out) *ext_out = "docx";
        return "application/vnd.openxmlformats-officedocument.wordprocessingml.document";
    }
    if (strcasecmp(fmt, "txt") == 0) {
        if (ext_out) *ext_out = "txt";
        return "text/plain";
    }
    if (strcasecmp(fmt, "html") == 0) {
        if (ext_out) *ext_out = "html";
        return "text/html";
    }
    if (strcasecmp(fmt, "md") == 0) {
        if (ext_out) *ext_out = "md";
        return "text/markdown";
    }
    if (strcasecmp(fmt, "odt") == 0) {
        if (ext_out) *ext_out = "odt";
        return "application/vnd.oasis.opendocument.text";
    }
    if (strcasecmp(fmt, "xlsx") == 0) {
        if (ext_out) *ext_out = "xlsx";
        return "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet";
    }
    if (strcasecmp(fmt, "csv") == 0) {
        if (ext_out) *ext_out = "csv";
        return "text/csv";
    }
    if (strcasecmp(fmt, "tsv") == 0) {
        if (ext_out) *ext_out = "tsv";
        return "text/tab-separated-values";
    }
    if (strcasecmp(fmt, "ods") == 0) {
        if (ext_out) *ext_out = "ods";
        return "application/vnd.oasis.opendocument.spreadsheet";
    }
    if (strcasecmp(fmt, "pptx") == 0) {
        if (ext_out) *ext_out = "pptx";
        return "application/vnd.openxmlformats-officedocument.presentationml.presentation";
    }
    if (strcasecmp(fmt, "odp") == 0) {
        if (ext_out) *ext_out = "odp";
        return "application/vnd.oasis.opendocument.presentation";
    }
    if (strcasecmp(fmt, "png") == 0) {
        if (ext_out) *ext_out = "png";
        return "image/png";
    }
    if (strcasecmp(fmt, "svg") == 0) {
        if (ext_out) *ext_out = "svg";
        return "image/svg+xml";
    }
    if (strcasecmp(fmt, "jpg") == 0 || strcasecmp(fmt, "jpeg") == 0) {
        if (ext_out) *ext_out = "jpg";
        return "image/jpeg";
    }
    if (strcasecmp(fmt, "json") == 0) {
        if (ext_out) *ext_out = "json";
        return "application/vnd.google-apps.script+json";
    }
    return NULL;
}
