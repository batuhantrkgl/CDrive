#define _GNU_SOURCE
#include "cdrive.h"

#define CONFIG_JSON_FILE "config.json"

static int config_json_path(char *out, size_t out_size) {
    const char *home_dir = getenv(HOME_ENV);
    if (!home_dir || !out || out_size == 0) return -1;
    int n = snprintf(out, out_size, "%s%s%s%s%s", home_dir, PATH_SEP, CONFIG_DIR, PATH_SEP, CONFIG_JSON_FILE);
    return (n >= 0 && (size_t)n < out_size) ? 0 : -1;
}

static json_object *load_config_obj(void) {
    char path[MAX_PATH_SIZE];
    if (config_json_path(path, sizeof(path)) != 0) return json_object_new_object();
    FILE *fp = fopen(path, "r");
    if (!fp) return json_object_new_object();
    char buf[8192];
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    buf[n] = '\0';
    json_object *obj = json_tokener_parse(buf);
    if (!obj || json_object_get_type(obj) != json_type_object) {
        if (obj) json_object_put(obj);
        return json_object_new_object();
    }
    return obj;
}

static int save_config_obj(json_object *obj) {
    char path[MAX_PATH_SIZE];
    if (config_json_path(path, sizeof(path)) != 0) return -1;
#ifdef _WIN32
    FILE *fp = fopen(path, "w");
#else
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    FILE *fp = (fd >= 0) ? fdopen(fd, "w") : NULL;
#endif
    if (!fp) return -1;
    fprintf(fp, "%s\n", json_object_to_json_string_ext(obj, JSON_C_TO_STRING_PRETTY));
    return fclose(fp) == 0 ? 0 : -1;
}

void cdrive_apply_config_defaults(void) {
    json_object *cfg = load_config_obj();
    json_object *val = NULL;
    if (!g_profile[0] && json_object_object_get_ex(cfg, "default_profile", &val)) {
        const char *s = json_object_get_string(val);
        if (s && s[0]) cdrive_set_profile(s);
    }
    if (!g_no_color && json_object_object_get_ex(cfg, "no_color", &val)) {
        const char *s = json_object_get_string(val);
        if (json_object_get_boolean(val) || (s && strcmp(s, "true") == 0)) g_no_color = 1;
    }
    if (!g_quiet && json_object_object_get_ex(cfg, "quiet", &val)) {
        const char *s = json_object_get_string(val);
        if (json_object_get_boolean(val) || (s && strcmp(s, "true") == 0)) g_quiet = 1;
    }
    json_object_put(cfg);
}

int cdrive_config_get_str(const char *key, char *out, size_t out_size) {
    if (!key || !out || out_size == 0) return -1;
    json_object *cfg = load_config_obj();
    json_object *val = NULL;
    int rc = -1;
    if (json_object_object_get_ex(cfg, key, &val)) {
        const char *s = json_object_get_string(val);
        if (s) {
            snprintf(out, out_size, "%s", s);
            rc = 0;
        }
    }
    json_object_put(cfg);
    return rc;
}

int cdrive_config_show(void) {
    json_object *cfg = load_config_obj();
    if (g_json_mode) {
        printf("%s\n", json_object_to_json_string(cfg));
    } else {
        char path[MAX_PATH_SIZE] = {0};
        config_json_path(path, sizeof(path));
        printf("%sConfig file:%s %s\n", cdrive_color(COLOR_BOLD), cdrive_color(COLOR_RESET), path);
        printf("%s\n", json_object_to_json_string_ext(cfg, JSON_C_TO_STRING_PRETTY));
    }
    json_object_put(cfg);
    return 0;
}

int cdrive_config_get(const char *key) {
    if (!key || !key[0]) {
        print_error("Config key is required.");
        return -1;
    }
    char val[MAX_PATH_SIZE];
    if (cdrive_config_get_str(key, val, sizeof(val)) != 0) {
        if (g_json_mode) {
            json_object *o = json_object_new_object();
            json_object_object_add(o, "key", json_object_new_string(key));
            json_object_object_add(o, "value", NULL);
            printf("%s\n", json_object_to_json_string(o));
            json_object_put(o);
        } else {
            fprintf(stderr, "Key not set: %s\n", key);
        }
        return -1;
    }
    if (g_json_mode) {
        json_object *o = json_object_new_object();
        json_object_object_add(o, "key", json_object_new_string(key));
        json_object_object_add(o, "value", json_object_new_string(val));
        printf("%s\n", json_object_to_json_string(o));
        json_object_put(o);
    } else {
        printf("%s\n", val);
    }
    return 0;
}

int cdrive_config_set(const char *key, const char *value) {
    if (!key || !key[0] || !value) {
        print_error("Usage: cdrive config set <key> <value>");
        return -1;
    }
    if (strcmp(key, "default_profile") != 0 &&
        strcmp(key, "download_dir") != 0 &&
        strcmp(key, "export_format") != 0 &&
        strcmp(key, "watch_interval") != 0 &&
        strcmp(key, "no_color") != 0 &&
        strcmp(key, "quiet") != 0) {
        print_error("Unknown config key. Valid keys: default_profile, download_dir, export_format, watch_interval, no_color, quiet");
        return -1;
    }
    if (strcmp(key, "default_profile") == 0 && value[0]) {
        char saved[64];
        snprintf(saved, sizeof(saved), "%s", g_profile);
        if (cdrive_set_profile(value) != 0) {
            print_error("Invalid profile name.");
            return -1;
        }
        cdrive_set_profile(saved);
    }

    json_object *cfg = load_config_obj();
    json_object_object_add(cfg, key, json_object_new_string(value));
    if (save_config_obj(cfg) != 0) {
        json_object_put(cfg);
        print_error("Failed to save config file.");
        return -1;
    }
    json_object_put(cfg);

    if (g_json_mode) {
        json_object *o = json_object_new_object();
        json_object_object_add(o, "status", json_object_new_string("success"));
        json_object_object_add(o, "key", json_object_new_string(key));
        json_object_object_add(o, "value", json_object_new_string(value));
        printf("%s\n", json_object_to_json_string(o));
        json_object_put(o);
    } else if (!g_quiet) {
        printf("%s[+]%s %s = %s\n", cdrive_color(COLOR_GREEN), cdrive_color(COLOR_RESET), key, value);
    }
    return 0;
}
