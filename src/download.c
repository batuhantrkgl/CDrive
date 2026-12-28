#define _GNU_SOURCE
#include "download.h"
#include "cdrive.h"
#include <time.h>    // Needed for ETA calculation
#include <stdlib.h>  // Needed for malloc/free
#include <string.h>  // Needed for strlen
#include <math.h>    // Needed for isnan()

// Struct to hold file information for the interactive browser
typedef struct {
    char id[256];
    char name[256];
    char size_str[16];
    char modified[20];
    int is_folder;
} BrowserFile;

// Struct to manage data for both file writing and progress bar
struct DownloadProgressData {
    FILE *fp;
    CURL *curl;
    time_t start_time;
    const char *filename;
    curl_off_t resume_offset;
    curl_off_t content_range_total;
    int completed;
};

// --- Forward declarations for local functions ---
static void sanitize_filename(char *dest, const char *src, size_t max_len);
static int fetch_files_for_browser(const char *folder_id, BrowserFile **files, int *count);
static int get_file_metadata(const char *file_id, char *filename_out, size_t filename_size);
static int download_file_with_progress(const char *file_id, const char *filename);
static void format_size(char *buf, size_t size, double bytes);
static int progress_callback(void *clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow);
static size_t write_file_callback(void *ptr, size_t size, size_t nmemb, void *stream);

static void sanitize_filename(char *dest, const char *src, size_t max_len) {
    if (!dest || max_len == 0) return;
    if (!src || !*src) {
        strncpy(dest, "downloaded_file", max_len - 1);
        dest[max_len - 1] = '\0';
        return;
    }
    const char *base = src;
    for (const char *p = src; *p; p++) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    if (*base == '\0' || strcmp(base, ".") == 0 || strcmp(base, "..") == 0) {
        strncpy(dest, "downloaded_file", max_len - 1);
        dest[max_len - 1] = '\0';
        return;
    }
    size_t i = 0;
    if (base[0] == '.' && max_len > 2) {
        dest[i++] = '_';
    }
    for (size_t j = 0; base[j] && i < max_len - 1; j++) {
        char c = base[j];
        if (c == '/' || c == '\\' || (unsigned char)c < 32) {
            dest[i++] = '_';
        } else {
            dest[i++] = c;
        }
    }
    dest[i] = '\0';
}


// --- Main Functions ---

int cdrive_pull_file_by_id(const char *file_id, const char *output_filename) {
    char final_filename[MAX_PATH_SIZE];

    if (output_filename) {
        sanitize_filename(final_filename, output_filename, sizeof(final_filename));
    } else {
        print_info("Fetching file metadata...");
        if (get_file_metadata(file_id, final_filename, sizeof(final_filename)) != 0) {
            print_error("Could not retrieve filename for the given ID.");
            return -1;
        }
        print_success("Retrieved filename:");
        printf("  %s\n", final_filename);
    }

    return download_file_with_progress(file_id, final_filename);
}

static int tui_read_key(void) {
#ifdef _WIN32
    int c = _getch();
    if (c == 0xE0 || c == 0x00) {
        int s = _getch();
        if (s == 0x48) return 'k';
        if (s == 0x50) return 'j';
        return 0;
    }
    return c;
#else
    struct termios old_t, raw_t;
    tcgetattr(STDIN_FILENO, &old_t);
    raw_t = old_t;
    raw_t.c_lflag &= ~(unsigned int)(ECHO | ICANON);
    raw_t.c_cc[VMIN] = 1;
    raw_t.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSANOW, &raw_t);

    unsigned char c = 0;
    int key = -1;
    if (read(STDIN_FILENO, &c, 1) == 1) {
        if (c == '\033') {
            fd_set fds;
            FD_ZERO(&fds);
            FD_SET(STDIN_FILENO, &fds);
            struct timeval tv = {0, 40000};
            if (select(STDIN_FILENO + 1, &fds, NULL, NULL, &tv) > 0) {
                unsigned char s0 = 0, s1 = 0;
                if (read(STDIN_FILENO, &s0, 1) == 1 && s0 == '[' && read(STDIN_FILENO, &s1, 1) == 1) {
                    if (s1 == 'A') key = 'k';
                    else if (s1 == 'B') key = 'j';
                    else key = 0;
                }
            } else {
                key = '\033';
            }
        } else {
            key = c;
        }
    }
    tcsetattr(STDIN_FILENO, TCSANOW, &old_t);
    return key;
#endif
}

static int name_matches_ci(const char *hay, const char *needle) {
    if (!needle || !needle[0]) return 1;
    size_t nl = strlen(needle);
    for (const char *p = hay; *p; p++) {
        size_t i = 0;
        while (i < nl && p[i] &&
               ((p[i] >= 'A' && p[i] <= 'Z') ? p[i] + 32 : p[i]) ==
               ((needle[i] >= 'A' && needle[i] <= 'Z') ? needle[i] + 32 : needle[i])) {
            i++;
        }
        if (i == nl) return 1;
    }
    return 0;
}

static void tui_pause(void) {
    printf("\nPress Enter to continue...");
    fflush(stdout);
    int ch;
    while ((ch = getchar()) != '\n' && ch != EOF) {}
}

int cdrive_pull_interactive(void) {
    typedef struct {
        char id[256];
        char name[256];
    } FolderBreadcrumb;

    FolderBreadcrumb folder_stack[64];
    int stack_depth = 0;
    char current_folder_id[256] = "root";
    char current_folder_name[256] = "My Drive";

    while (1) {
        BrowserFile *files = NULL;
        int file_count = 0;

        if (fetch_files_for_browser(current_folder_id, &files, &file_count) != 0) {
            print_error("Failed to fetch files from Google Drive.");
            free(files);
            return -1;
        }

        if (file_count == 0) {
            print_info("This folder is empty. Press Enter to go back.");
            (void)getchar();
            free(files);
            if (stack_depth > 0) {
                stack_depth--;
                strcpy(current_folder_id, folder_stack[stack_depth].id);
                strcpy(current_folder_name, folder_stack[stack_depth].name);
                continue;
            }
            break;
        }

        int *visible = malloc(sizeof(int) * (size_t)file_count);
        if (!visible) {
            free(files);
            return -1;
        }
        char filter[128] = {0};
        int selected = 0;
        int start_idx = 0;
        const int win_size = 12;
        int reload = 0;
        int exit_all = 0;

        while (!reload && !exit_all) {
            int vis_count = 0;
            for (int i = 0; i < file_count; i++) {
                if (name_matches_ci(files[i].name, filter)) {
                    visible[vis_count++] = i;
                }
            }
            int total_rows = vis_count + 1; // +1 for back/refresh row
            if (selected >= total_rows) selected = total_rows - 1;
            if (selected < 0) selected = 0;
            if (selected < start_idx) start_idx = selected;
            if (selected >= start_idx + win_size) start_idx = selected - win_size + 1;

            printf("\033[2J\033[1;1H");
            printf("%s[?] %s%s%s", cdrive_color(COLOR_CYAN), cdrive_color(COLOR_BOLD), current_folder_name, cdrive_color(COLOR_RESET));
            if (filter[0]) printf("  %s(filter: /%s)%s", cdrive_color(COLOR_YELLOW), filter, cdrive_color(COLOR_RESET));
            printf("\n");
            printf("  %s↑/↓ j/k%s move  %sEnter%s open/dl  %s/%s filter  %so%s browser  %si%s info  %sr%s rename  %sd%s trash  %sq%s quit\n\n",
                   cdrive_color(COLOR_YELLOW), cdrive_color(COLOR_RESET),
                   cdrive_color(COLOR_GREEN), cdrive_color(COLOR_RESET),
                   cdrive_color(COLOR_CYAN), cdrive_color(COLOR_RESET),
                   cdrive_color(COLOR_CYAN), cdrive_color(COLOR_RESET),
                   cdrive_color(COLOR_CYAN), cdrive_color(COLOR_RESET),
                   cdrive_color(COLOR_CYAN), cdrive_color(COLOR_RESET),
                   cdrive_color(COLOR_RED), cdrive_color(COLOR_RESET),
                   cdrive_color(COLOR_RED), cdrive_color(COLOR_RESET));

            int end_idx = start_idx + win_size;
            if (end_idx > total_rows) end_idx = total_rows;
            for (int r = start_idx; r < end_idx; r++) {
                const char *ptr = (r == selected) ? " > " : "   ";
                if (r == selected) printf("%s%s%s", cdrive_color(COLOR_GREEN), ptr, cdrive_color(COLOR_RESET));
                else printf("%s", ptr);

                if (r < vis_count) {
                    BrowserFile *bf = &files[visible[r]];
                    printf("%s%-6s%s  %9s  %-16s  %s%s%s\n",
                           cdrive_color(bf->is_folder ? COLOR_CYAN : COLOR_WHITE),
                           bf->is_folder ? "[DIR]" : "[FILE]",
                           cdrive_color(COLOR_RESET),
                           bf->is_folder ? "-" : bf->size_str,
                           bf->modified,
                           (r == selected) ? cdrive_color(COLOR_BOLD) : "",
                           bf->name,
                           cdrive_color(COLOR_RESET));
                } else {
                    printf("%s%s%s\n",
                           (r == selected) ? cdrive_color(COLOR_BOLD) : cdrive_color(COLOR_YELLOW),
                           (stack_depth > 0) ? "[..] Go Back" : "[..] Refresh",
                           cdrive_color(COLOR_RESET));
                }
            }
            if (start_idx + win_size < total_rows) {
                printf("   %s... (%d more)%s\n", cdrive_color(COLOR_YELLOW), total_rows - (start_idx + win_size), cdrive_color(COLOR_RESET));
            }
            fflush(stdout);

            int key = tui_read_key();
            if (key == 'k') {
                selected = (selected > 0) ? selected - 1 : total_rows - 1;
            } else if (key == 'j') {
                selected = (selected < total_rows - 1) ? selected + 1 : 0;
            } else if (key == 'q' || key == 'Q' || key == '\033') {
                exit_all = 1;
            } else if (key == '/') {
                printf("\n  Filter (empty to clear): ");
                fflush(stdout);
                if (fgets(filter, sizeof(filter), stdin)) {
                    filter[strcspn(filter, "\r\n")] = '\0';
                }
                selected = 0;
                start_idx = 0;
            } else if (key == '\n' || key == '\r') {
                printf("\033[2J\033[1;1H");
                if (selected == vis_count) {
                    if (stack_depth > 0) {
                        stack_depth--;
                        strcpy(current_folder_id, folder_stack[stack_depth].id);
                        strcpy(current_folder_name, folder_stack[stack_depth].name);
                    }
                    reload = 1;
                } else {
                    BrowserFile *bf = &files[visible[selected]];
                    if (bf->is_folder) {
                        if (stack_depth < 64) {
                            snprintf(folder_stack[stack_depth].id, sizeof(folder_stack[stack_depth].id), "%s", current_folder_id);
                            snprintf(folder_stack[stack_depth].name, sizeof(folder_stack[stack_depth].name), "%s", current_folder_name);
                            stack_depth++;
                        }
                        strcpy(current_folder_id, bf->id);
                        strcpy(current_folder_name, bf->name);
                        reload = 1;
                    } else {
                        cdrive_download_with_export(bf->id, bf->name, NULL);
                        tui_pause();
                    }
                }
            } else if (selected < vis_count) {
                BrowserFile *bf = &files[visible[selected]];
                if (key == 'o' || key == 'O') {
                    printf("\033[2J\033[1;1H");
                    cdrive_open(bf->id);
                    tui_pause();
                } else if (key == 'i' || key == 'I') {
                    printf("\033[2J\033[1;1H");
                    cdrive_info(bf->id);
                    tui_pause();
                } else if (key == 'r' || key == 'R') {
                    printf("\n  New name for '%s': ", bf->name);
                    fflush(stdout);
                    char new_name[256];
                    if (fgets(new_name, sizeof(new_name), stdin)) {
                        new_name[strcspn(new_name, "\r\n")] = '\0';
                        if (new_name[0]) {
                            cdrive_mv(bf->id, new_name, NULL);
                            reload = 1;
                        }
                    }
                    tui_pause();
                } else if (key == 'd' || key == 'D') {
                    printf("\n  Move '%s' to trash? [y/N]: ", bf->name);
                    fflush(stdout);
                    char ans[16];
                    if (fgets(ans, sizeof(ans), stdin) && (ans[0] == 'y' || ans[0] == 'Y')) {
                        cdrive_rm(bf->id, 0, 1);
                        reload = 1;
                    }
                    tui_pause();
                }
            }
        }

        free(visible);
        free(files);
        if (exit_all) break;
    }

    return 0;
}


// --- Static Helper Functions ---

static int get_file_metadata(const char *file_id, char *filename_out, size_t filename_size) {
    APIResponse response = {0};

    char *encoded_id = url_encode(file_id);
    if (!encoded_id) return -1;

    char url[1024];
    snprintf(url, sizeof(url), "https://www.googleapis.com/drive/v3/files/%s?fields=name,mimeType", encoded_id);
    free(encoded_id);

    if (cdrive_api_get(url, &response) != 0) {
        return -1;
    }

    json_object *root = json_tokener_parse(response.data);
    if (!root) { free(response.data); return -1; }
    json_object *name_obj;
    if (json_object_object_get_ex(root, "name", &name_obj)) {
        sanitize_filename(filename_out, json_object_get_string(name_obj), filename_size);
    } else {
        json_object_put(root);
        free(response.data);
        return -1;
    }

    json_object *mime_obj;
    if (json_object_object_get_ex(root, "mimeType", &mime_obj)) {
        const char *mime = json_object_get_string(mime_obj);
        if (mime && strncmp(mime, "application/vnd.google-apps.", 28) == 0 &&
            strcmp(mime, "application/vnd.google-apps.folder") != 0) {
            print_warning("Note: This is a Google Workspace document (Docs/Sheets/Slides). Direct binary download may be empty or fail; export via Drive UI is required.");
        }
    }

    json_object_put(root);
    free(response.data);
    return 0;
}

static int fetch_files_for_browser(const char *folder_id, BrowserFile **files, int *count) {
    *files = NULL;
    *count = 0;

    char *escaped_folder = escape_drive_query(folder_id);
    char *encoded_folder_id = url_encode(escaped_folder ? escaped_folder : folder_id);
    if (escaped_folder) free(escaped_folder);
    if (!encoded_folder_id) return -1;

    int capacity = 0;
    char *page_token = NULL;
    int ok = 1;

    for (int page = 0; page < 100; page++) {
        APIResponse response = {0};
        char url[4096];
        if (page_token && page_token[0]) {
            char *encoded_token = url_encode(page_token);
            if (!encoded_token) {
                ok = 0;
                break;
            }
            snprintf(url, sizeof(url),
                     "%s?q=%%27%s%%27%%20in%%20parents%%20and%%20trashed=false&fields=nextPageToken,files(id,name,mimeType,size,modifiedTime)&orderBy=folder,name&pageSize=1000&pageToken=%s",
                     DRIVE_API_URL, encoded_folder_id, encoded_token);
            free(encoded_token);
        } else {
            snprintf(url, sizeof(url),
                     "%s?q=%%27%s%%27%%20in%%20parents%%20and%%20trashed=false&fields=nextPageToken,files(id,name,mimeType,size,modifiedTime)&orderBy=folder,name&pageSize=1000",
                     DRIVE_API_URL, encoded_folder_id);
        }

        if (cdrive_api_get(url, &response) != 0) {
            ok = 0;
            break;
        }

        free(page_token);
        page_token = NULL;

        json_object *root = json_tokener_parse(response.data);
        free(response.data);
        if (!root) {
            ok = 0;
            break;
        }

        json_object *files_array;
        if (json_object_object_get_ex(root, "files", &files_array) &&
            json_object_get_type(files_array) == json_type_array) {
            int n = json_object_array_length(files_array);
            if (n > 0) {
                if (*count + n > capacity) {
                    int new_cap = capacity == 0 ? n : capacity * 2;
                    while (new_cap < *count + n) new_cap *= 2;
                    BrowserFile *tmp = realloc(*files, sizeof(BrowserFile) * (size_t)new_cap);
                    if (!tmp) {
                        json_object_put(root);
                        ok = 0;
                        break;
                    }
                    *files = tmp;
                    capacity = new_cap;
                }
                for (int i = 0; i < n; i++) {
                    json_object *file_obj = json_object_array_get_idx(files_array, i);
                    json_object *id_obj = NULL, *name_obj = NULL, *mime_obj = NULL, *size_obj = NULL, *mod_obj = NULL;
                    json_object_object_get_ex(file_obj, "id", &id_obj);
                    json_object_object_get_ex(file_obj, "name", &name_obj);
                    json_object_object_get_ex(file_obj, "mimeType", &mime_obj);
                    json_object_object_get_ex(file_obj, "size", &size_obj);
                    json_object_object_get_ex(file_obj, "modifiedTime", &mod_obj);

                    const char *id_str = id_obj ? json_object_get_string(id_obj) : "";
                    const char *name_str = name_obj ? json_object_get_string(name_obj) : "unknown";
                    const char *mime_str = mime_obj ? json_object_get_string(mime_obj) : "";
                    const char *mod_str = mod_obj ? json_object_get_string(mod_obj) : "";

                    strncpy((*files)[*count].id, id_str ? id_str : "", sizeof((*files)[*count].id) - 1);
                    (*files)[*count].id[sizeof((*files)[*count].id) - 1] = '\0';
                    sanitize_filename((*files)[*count].name, name_str ? name_str : "unknown", sizeof((*files)[*count].name));
                    (*files)[*count].is_folder = (mime_str && strcmp(mime_str, "application/vnd.google-apps.folder") == 0);
                    if (size_obj && json_object_get_string(size_obj) && !(*files)[*count].is_folder) {
                        cdrive_format_bytes((*files)[*count].size_str, sizeof((*files)[*count].size_str),
                                            strtod(json_object_get_string(size_obj), NULL));
                    } else {
                        strcpy((*files)[*count].size_str, "-");
                    }
                    snprintf((*files)[*count].modified, sizeof((*files)[*count].modified), "%.16s", mod_str ? mod_str : "-");
                    if ((*files)[*count].modified[10] == 'T') (*files)[*count].modified[10] = ' ';
                    (*count)++;
                }
            }
        }

        json_object *next_obj;
        if (json_object_object_get_ex(root, "nextPageToken", &next_obj)) {
            const char *next_str = json_object_get_string(next_obj);
            if (next_str && next_str[0]) {
                page_token = strdup(next_str);
            }
        }
        json_object_put(root);

        if (!page_token) break;
    }

    free(page_token);
    free(encoded_folder_id);

    if (!ok) {
        free(*files);
        *files = NULL;
        *count = 0;
        return -1;
    }
    return 0;
}

static void format_size(char *buf, size_t size, double bytes) {
    if (isnan(bytes) || bytes <= 0) {
        snprintf(buf, size, "0.00 B");
        return;
    }
    const char *suffixes[] = {"B", "KB", "MB", "GB", "TB"};
    int i = 0;
    while (bytes >= 1024 && i < 4) {
        bytes /= 1024;
        i++;
    }
    snprintf(buf, size, "%.2f %s", bytes, suffixes[i]);
}

static size_t header_callback(char *buffer, size_t size, size_t nitems, void *userdata) {
    size_t total = size * nitems;
    struct DownloadProgressData *data = (struct DownloadProgressData *)userdata;
    if (data && total > 14 && strncasecmp(buffer, "Content-Range:", 14) == 0) {
        const char *slash = memchr(buffer + 14, '/', total - 14);
        if (slash && slash + 1 < buffer + total) {
            long long remote_total = -1;
            char tmp[32];
            size_t rem = (size_t)((buffer + total) - (slash + 1));
            if (rem >= sizeof(tmp)) rem = sizeof(tmp) - 1;
            memcpy(tmp, slash + 1, rem);
            tmp[rem] = '\0';
            if (sscanf(tmp, "%lld", &remote_total) == 1 && remote_total >= 0) {
                data->content_range_total = (curl_off_t)remote_total;
            }
        }
    }
    return total;
}

static size_t write_file_callback(void *ptr, size_t size, size_t nmemb, void *stream) {
    struct DownloadProgressData *data = (struct DownloadProgressData *)stream;
    long http_code = 0;
    if (data && data->curl) {
        curl_easy_getinfo(data->curl, CURLINFO_RESPONSE_CODE, &http_code);
        if (http_code != 200 && http_code != 206) {
            return size * nmemb;
        }
    }
    return fwrite(ptr, size, nmemb, data->fp);
}

// ** THE FULLY CORRECTED PROGRESS CALLBACK **
static int progress_callback(void *clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow) {
    (void)ultotal;
    (void)ulnow;
    struct DownloadProgressData *data = (struct DownloadProgressData *)clientp;
    time_t now = time(NULL);
    double elapsed = difftime(now, data->start_time);

    curl_off_t actual_downloaded = (data ? data->resume_offset : 0) + dlnow;
    curl_off_t actual_total = (data ? data->resume_offset : 0) + dltotal;

    if (actual_total <= 0) return 0;

    int percentage = (int)(((double)actual_downloaded / (double)actual_total) * 100);
    if (percentage > 100) percentage = 100;
    if (percentage < 0) percentage = 0;

    char downloaded_str[32], total_str[32], speed_str[32];
    format_size(downloaded_str, sizeof(downloaded_str), (double)actual_downloaded);
    format_size(total_str, sizeof(total_str), (double)actual_total);

    double speed = (elapsed > 0) ? ((double)dlnow / elapsed) : 0;
    format_size(speed_str, sizeof(speed_str), speed);

    char eta_str[32] = "??:??";
    if (speed > 0) {
        double eta_seconds = ((double)dltotal - (double)dlnow) / speed;
        int minutes = (int)(eta_seconds / 60);
        int seconds = (int)eta_seconds % 60;
        if (minutes >= 100) {
            snprintf(eta_str, sizeof(eta_str), ">99m");
        } else {
            snprintf(eta_str, sizeof(eta_str), "%02d:%02d", minutes, seconds);
        }
    }

    // --- NEW LOGIC: Build the entire string in a buffer first ---
    char progress_bar[21];
    int bar_width = 20;
    int pos = (int)(bar_width * ((double)actual_downloaded / actual_total));
    if (pos < 0) pos = 0;
    if (pos > bar_width) pos = bar_width;
    for (int i = 0; i < bar_width; ++i) {
        if (i < pos) progress_bar[i] = '=';
        else if (i == pos) progress_bar[i] = '>';
        else progress_bar[i] = ' ';
    }
    progress_bar[bar_width] = '\0';

    char line_buffer[512];
    snprintf(line_buffer, sizeof(line_buffer),
             "%s[%s]%s Downloading '%.30s...' | [%s] %3d%% | %s / %s | %s/s | ETA: %s",
             COLOR_BLUE, "INFO", COLOR_RESET,
             data->filename,
             progress_bar,
             percentage, downloaded_str, total_str, speed_str, eta_str);

    // --- FINAL FIX: Print with \r and ANSI clear-line code \x1b[K ---
    fprintf(stderr, "\r%s\x1b[K", line_buffer);

    if (dltotal > 0 && dlnow == dltotal && !data->completed) {
        data->completed = 1;
        fprintf(stderr, "\n");
    }

    fflush(stderr);
    return 0;
}

static int download_file_with_progress(const char *file_id, const char *filename) {
    CURL *curl;
    CURLcode res;
    long http_code = 0;

    // Build .part filename for resumable download
    char part_filename[MAX_PATH_SIZE + 5];
    snprintf(part_filename, sizeof(part_filename), "%s.part", filename);

    // Check if a partial download exists
    curl_off_t resume_offset = 0;
    FILE *fp = fopen(part_filename, "ab");
    if (!fp) {
        print_error("Could not open file for writing.");
        perror(part_filename);
        return -1;
    }

    // Get existing file size for resume
#ifdef _WIN32
    _fseeki64(fp, 0, SEEK_END);
    resume_offset = (curl_off_t)_ftelli64(fp);
#else
    fseeko(fp, 0, SEEK_END);
    resume_offset = (curl_off_t)ftello(fp);
#endif

    if (resume_offset > 0) {
        print_info("Resuming partial download");
        printf("  Existing bytes: %lld\n", (long long)resume_offset);
    }

    struct DownloadProgressData progress_data = {
        .fp = fp,
        .filename = filename,
        .resume_offset = resume_offset,
        .content_range_total = -1,
        .completed = 0
    };

    char *encoded_id = url_encode(file_id);
    if (!encoded_id) {
        fclose(fp);
        print_error("Failed to encode file ID.");
        return -1;
    }

    int is_success = 0;
    int stale_part = 0;

    for (int attempt = 0; attempt < 2; attempt++) {
        if (attempt > 0) {
            if (refresh_access_token(&g_tokens) != 0 || save_tokens(&g_tokens) != 0) break;
        }

        curl = curl_easy_init();
        if (!curl) break;

        char url[MAX_URL_SIZE];
        snprintf(url, sizeof(url), "https://www.googleapis.com/drive/v3/files/%s?alt=media", encoded_id);
        char auth_header[MAX_HEADER_SIZE];
        snprintf(auth_header, sizeof(auth_header), "Authorization: Bearer %s", g_tokens.access_token);
        struct curl_slist *headers = curl_slist_append(NULL, auth_header);
        
        progress_data.start_time = time(NULL);
        progress_data.curl = curl;
        progress_data.content_range_total = -1;
        progress_data.completed = 0;

        curl_easy_setopt(curl, CURLOPT_URL, url);
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, header_callback);
        curl_easy_setopt(curl, CURLOPT_HEADERDATA, &progress_data);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_file_callback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &progress_data);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 60L);
        curl_easy_setopt(curl, CURLOPT_TCP_KEEPALIVE, 1L);
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progress_callback);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &progress_data);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

        // Set resume position if we have partial data
        if (resume_offset > 0) {
            curl_easy_setopt(curl, CURLOPT_RESUME_FROM_LARGE, resume_offset);
        }

        res = curl_easy_perform(curl);
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        progress_data.curl = NULL;

        if (res == CURLE_OK && http_code == 200) {
            is_success = 1;
            break;
        }
        if (res == CURLE_OK && resume_offset > 0 && http_code == 206) {
            is_success = 1;
            break;
        }
        if (res == CURLE_OK && resume_offset > 0 && http_code == 416) {
            if (progress_data.content_range_total >= 0 && progress_data.content_range_total == resume_offset) {
                is_success = 1;
            } else {
                stale_part = 1;
            }
            break;
        }

        // Rollback any erroneous bytes written before retrying
        fflush(fp);
#ifdef _WIN32
        _chsize_s(_fileno(fp), resume_offset);
#else
        if (ftruncate(fileno(fp), (off_t)resume_offset) != 0) {}
#endif
#ifdef _WIN32
        _fseeki64(fp, resume_offset, SEEK_SET);
#else
        fseeko(fp, (off_t)resume_offset, SEEK_SET);
#endif

        if (res != CURLE_OK || (http_code != 401 && http_code != 403)) break;

        fprintf(stderr, "\n");
        print_warning("Authentication token expired. Refreshing and retrying...");
    }

    free(encoded_id);
    fclose(fp);

    if (!is_success) {
        if (res == CURLE_OK) {
             fprintf(stderr, "\n");
        }
        if (stale_part) {
            print_error("Partial download does not match remote file size (remote file may have changed).");
            remove(part_filename);
            print_info("Removed stale partial file. Please re-run the download command.");
        } else {
            print_error("Download failed.");
            if (http_code != 200 && http_code != 206) fprintf(stderr, "HTTP Error: %ld\n", http_code);
            if (res != CURLE_OK) fprintf(stderr, "cURL Error: %s\n", curl_easy_strerror(res));
            // Leave .part file for resumption, but notify user
            print_info("Partial download saved. Use the same command to resume.");
            printf("  Partial file: %s\n", part_filename);
        }
        return -1;
    }

    // Rename .part to final filename on success
#ifdef _WIN32
    remove(filename); // Windows rename requires destination to not exist
#endif
    if (rename(part_filename, filename) != 0) {
        print_error("Could not rename partial file to final filename.");
        perror(filename);
        return -1;
    }

    print_success("File downloaded successfully!");
    printf("Saved as: %s\n", filename);
    return 0;
}