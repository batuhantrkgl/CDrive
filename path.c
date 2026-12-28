#define _GNU_SOURCE
#include "cdrive.h"

int cdrive_resolve_ref(const char *ref, char *id_out, size_t id_size, int *is_folder_out) {
    if (!ref || !id_out || id_size == 0) return -1;
    if (is_folder_out) *is_folder_out = -1;

    if (strncmp(ref, "path:", 5) != 0) {
        int n = snprintf(id_out, id_size, "%s", ref);
        return (n >= 0 && (size_t)n < id_size) ? 0 : -1;
    }

    const char *p = ref + 5;
    while (*p == '/') p++;
    if (*p == '\0') {
        snprintf(id_out, id_size, "root");
        if (is_folder_out) *is_folder_out = 1;
        return 0;
    }

    char current_id[256] = "root";
    int current_is_folder = 1;

    while (*p) {
        const char *slash = strchr(p, '/');
        size_t seglen = slash ? (size_t)(slash - p) : strlen(p);
        if (seglen == 0) {
            p = slash + 1;
            continue;
        }
        if (seglen >= 256) {
            print_error("Path segment too long");
            return -1;
        }

        char segment[256];
        memcpy(segment, p, seglen);
        segment[seglen] = '\0';

        const char *next = slash ? slash + 1 : "";
        while (*next == '/') next++;
        int expect_folder = (*next != '\0');

        char *esc_parent = escape_drive_query(current_id);
        char *esc_seg = escape_drive_query(segment);
        if (!esc_parent || !esc_seg) {
            free(esc_parent);
            free(esc_seg);
            return -1;
        }

        char qbuf[1024];
        if (expect_folder) {
            snprintf(qbuf, sizeof(qbuf),
                     "'%s' in parents and name = '%s' and mimeType = 'application/vnd.google-apps.folder' and trashed = false",
                     esc_parent, esc_seg);
        } else {
            snprintf(qbuf, sizeof(qbuf),
                     "'%s' in parents and name = '%s' and trashed = false",
                     esc_parent, esc_seg);
        }
        free(esc_parent);
        free(esc_seg);

        char *enc_q = url_encode(qbuf);
        if (!enc_q) return -1;

        char url[2048];
        snprintf(url, sizeof(url),
                 "%s?q=%s&fields=files(id,name,mimeType)&pageSize=20&supportsAllDrives=true&includeItemsFromAllDrives=true",
                 DRIVE_API_URL, enc_q);
        free(enc_q);

        APIResponse resp = {0};
        long http_code = 0;
        if (cdrive_api_request("GET", url, NULL, &resp, &http_code) != 0) {
            cdrive_print_api_error("Failed to resolve path", http_code, &resp);
            free(resp.data);
            return -1;
        }

        json_object *root = resp.data ? json_tokener_parse(resp.data) : NULL;
        free(resp.data);
        if (!root) return -1;

        json_object *files_arr = NULL;
        if (!json_object_object_get_ex(root, "files", &files_arr) ||
            json_object_get_type(files_arr) != json_type_array) {
            json_object_put(root);
            return -1;
        }

        int count = json_object_array_length(files_arr);
        if (count == 0) {
            char msg[512];
            snprintf(msg, sizeof(msg), "Path not found: %s (missing '%s')", ref, segment);
            print_error(msg);
            json_object_put(root);
            return -1;
        }
        if (count > 1) {
            char msg[512];
            snprintf(msg, sizeof(msg), "Ambiguous path '%s': multiple items named '%s'. Use a file ID instead:", ref, segment);
            print_error(msg);
            for (int i = 0; i < count; i++) {
                json_object *item = json_object_array_get_idx(files_arr, i);
                json_object *id_o = NULL, *mime_o = NULL;
                json_object_object_get_ex(item, "id", &id_o);
                json_object_object_get_ex(item, "mimeType", &mime_o);
                fprintf(stderr, "  - %s (%s)\n",
                        id_o ? json_object_get_string(id_o) : "?",
                        cdrive_is_folder_mime(mime_o ? json_object_get_string(mime_o) : "") ? "folder" : "file");
            }
            json_object_put(root);
            return -1;
        }

        json_object *item = json_object_array_get_idx(files_arr, 0);
        json_object *id_o = NULL, *mime_o = NULL;
        json_object_object_get_ex(item, "id", &id_o);
        json_object_object_get_ex(item, "mimeType", &mime_o);
        const char *fid = id_o ? json_object_get_string(id_o) : "";
        const char *mime = mime_o ? json_object_get_string(mime_o) : "";

        snprintf(current_id, sizeof(current_id), "%s", fid ? fid : "");
        current_is_folder = cdrive_is_folder_mime(mime);
        json_object_put(root);

        p = next;
    }

    int n = snprintf(id_out, id_size, "%s", current_id);
    if (is_folder_out) *is_folder_out = current_is_folder;
    return (n >= 0 && (size_t)n < id_size) ? 0 : -1;
}
