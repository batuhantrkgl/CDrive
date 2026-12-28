#define _GNU_SOURCE
#include "cdrive.h"

int cdrive_share_ex(const char *ref, const char *email, const char *role, int anyone) {
    if (!role || (strcmp(role, "reader") != 0 &&
                  strcmp(role, "writer") != 0 &&
                  strcmp(role, "commenter") != 0 &&
                  strcmp(role, "owner") != 0 &&
                  strcmp(role, "organizer") != 0 &&
                  strcmp(role, "fileOrganizer") != 0)) {
        print_error("Invalid role. Must be one of: reader, writer, commenter, owner, organizer, fileOrganizer");
        return -1;
    }
    if (!anyone && (!email || !email[0])) {
        print_error("Specify --email <email> or --anyone.");
        return -1;
    }
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }

    char file_id[256];
    if (cdrive_resolve_ref(ref, file_id, sizeof(file_id), NULL) != 0) return -1;

    char *enc_id = url_encode(file_id);
    if (!enc_id) return -1;
    char url[1024];
    snprintf(url, sizeof(url), "%s/%s/permissions?supportsAllDrives=true", DRIVE_API_URL, enc_id);
    free(enc_id);

    json_object *body = json_object_new_object();
    json_object_object_add(body, "type", json_object_new_string(anyone ? "anyone" : "user"));
    json_object_object_add(body, "role", json_object_new_string(role));
    if (!anyone) {
        json_object_object_add(body, "emailAddress", json_object_new_string(email));
    }

    APIResponse resp = {0};
    long http_code = 0;
    int rc = cdrive_api_request("POST", url, json_object_to_json_string(body), &resp, &http_code);
    json_object_put(body);

    if (rc != 0) {
        cdrive_print_api_error("Failed to share file", http_code, &resp);
        free(resp.data);
        return -1;
    }

    json_object *root = resp.data ? json_tokener_parse(resp.data) : NULL;
    free(resp.data);
    const char *perm_id = "";
    if (root) {
        json_object *pid_o = NULL;
        if (json_object_object_get_ex(root, "id", &pid_o) && json_object_get_string(pid_o)) {
            perm_id = json_object_get_string(pid_o);
        }
    }

    if (g_json_mode) {
        json_object *out = json_object_new_object();
        json_object_object_add(out, "status", json_object_new_string("success"));
        json_object_object_add(out, "file_id", json_object_new_string(file_id));
        json_object_object_add(out, "permission_id", json_object_new_string(perm_id));
        json_object_object_add(out, "type", json_object_new_string(anyone ? "anyone" : "user"));
        if (!anyone) json_object_object_add(out, "shared_with", json_object_new_string(email));
        json_object_object_add(out, "role", json_object_new_string(role));
        if (anyone) {
            char link[MAX_URL_SIZE];
            snprintf(link, sizeof(link), "https://drive.google.com/file/d/%s/view", file_id);
            json_object_object_add(out, "web_link", json_object_new_string(link));
        }
        printf("%s\n", json_object_to_json_string(out));
        json_object_put(out);
    } else if (!g_quiet) {
        print_success("File shared successfully!");
        printf("  File ID:       %s\n", file_id);
        printf("  Permission ID: %s\n", perm_id);
        printf("  Shared with:   %s\n", anyone ? "anyone with the link" : email);
        printf("  Role:          %s\n", role);
        if (anyone) {
            printf("  Link:          https://drive.google.com/file/d/%s/view\n", file_id);
        }
    }

    if (root) json_object_put(root);
    return 0;
}

int cdrive_permissions_list(const char *ref) {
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
             "%s/%s/permissions?fields=permissions(id,type,role,emailAddress,displayName,domain)&supportsAllDrives=true",
             DRIVE_API_URL, enc_id);
    free(enc_id);

    APIResponse resp = {0};
    long http_code = 0;
    if (cdrive_api_request("GET", url, NULL, &resp, &http_code) != 0) {
        cdrive_print_api_error("Failed to list permissions", http_code, &resp);
        free(resp.data);
        return -1;
    }

    json_object *root = resp.data ? json_tokener_parse(resp.data) : NULL;
    free(resp.data);
    if (!root) return -1;

    json_object *perms = NULL;
    json_object_object_get_ex(root, "permissions", &perms);

    if (g_json_mode) {
        printf("%s\n", json_object_to_json_string(perms ? perms : root));
        json_object_put(root);
        return 0;
    }

    if (!perms || json_object_get_type(perms) != json_type_array || json_object_array_length(perms) == 0) {
        print_info("No permissions found.");
        json_object_put(root);
        return 0;
    }

    printf("\n%s%-22s  %-10s  %-12s  %s%s\n",
           cdrive_color(COLOR_BOLD), "ID", "TYPE", "ROLE", "EMAIL / TARGET", cdrive_color(COLOR_RESET));
    printf("%s----------------------  ----------  ------------  --------------%s\n",
           cdrive_color(COLOR_BOLD), cdrive_color(COLOR_RESET));

    int n = json_object_array_length(perms);
    for (int i = 0; i < n; i++) {
        json_object *p = json_object_array_get_idx(perms, i);
        json_object *id_o = NULL, *type_o = NULL, *role_o = NULL, *email_o = NULL, *dom_o = NULL;
        json_object_object_get_ex(p, "id", &id_o);
        json_object_object_get_ex(p, "type", &type_o);
        json_object_object_get_ex(p, "role", &role_o);
        json_object_object_get_ex(p, "emailAddress", &email_o);
        json_object_object_get_ex(p, "domain", &dom_o);
        const char *target = email_o ? json_object_get_string(email_o) :
                             (dom_o ? json_object_get_string(dom_o) : "anyone");
        printf("%-22s  %-10s  %-12s  %s\n",
               id_o ? json_object_get_string(id_o) : "-",
               type_o ? json_object_get_string(type_o) : "-",
               role_o ? json_object_get_string(role_o) : "-",
               target ? target : "-");
    }
    printf("\n");

    json_object_put(root);
    return 0;
}

int cdrive_permissions_revoke(const char *ref, const char *perm_id) {
    if (!perm_id || !perm_id[0]) {
        print_error("Permission ID is required.");
        return -1;
    }
    if (cdrive_ensure_auth() != 0) {
        print_error("Not authenticated. Run 'cdrive auth login' first.");
        return -1;
    }

    char file_id[256];
    if (cdrive_resolve_ref(ref, file_id, sizeof(file_id), NULL) != 0) return -1;

    char *enc_id = url_encode(file_id);
    char *enc_pid = url_encode(perm_id);
    if (!enc_id || !enc_pid) {
        free(enc_id);
        free(enc_pid);
        return -1;
    }
    char url[1024];
    snprintf(url, sizeof(url), "%s/%s/permissions/%s?supportsAllDrives=true",
             DRIVE_API_URL, enc_id, enc_pid);
    free(enc_id);
    free(enc_pid);

    APIResponse resp = {0};
    long http_code = 0;
    if (cdrive_api_request("DELETE", url, NULL, &resp, &http_code) != 0) {
        cdrive_print_api_error("Failed to revoke permission", http_code, &resp);
        free(resp.data);
        return -1;
    }
    free(resp.data);

    if (g_json_mode) {
        json_object *out = json_object_new_object();
        json_object_object_add(out, "status", json_object_new_string("success"));
        json_object_object_add(out, "file_id", json_object_new_string(file_id));
        json_object_object_add(out, "permission_id", json_object_new_string(perm_id));
        printf("%s\n", json_object_to_json_string(out));
        json_object_put(out);
    } else if (!g_quiet) {
        print_success("Permission revoked.");
    }
    return 0;
}
