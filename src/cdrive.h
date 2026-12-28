#ifndef CDRIVE_H
#define CDRIVE_H

// Must be defined early to prevent winsock.h conflicts with winsock2.h
#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include <winsock2.h>
    #include <ws2tcpip.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include <pthread.h>
#include <curl/curl.h>
#include <json-c/json.h>
#include "download.h"
#include "compat.h"
#include "sha256.h"
#include "md5.h"
#include "crypto_e2e.h"

// Platform-specific includes
#ifdef _WIN32 // Windows specific definitions
    #include <windows.h>
    #include <shellapi.h>
    #include <conio.h>
    #include <direct.h>
    #include <io.h>
    #include <sys/stat.h> // For stat, _mkdir
    #define mkdir(path, mode) _mkdir(path)
    #define access(path, mode) _access(path, mode)
    #define F_OK 0
    #define PATH_SEP "\\"
    #define HOME_ENV "USERPROFILE"
    #define STDIN_FILENO 0
    #define strcasecmp _stricmp
    typedef int socklen_t;

#else // For Linux/macOS (non-Windows)
    #include <sys/stat.h> // For mkdir, stat
    #include <unistd.h>   // For access, read, write, geteuid, readlink, fork, pipe
    #include <termios.h>  // For termios functions
    #include <signal.h>   // For kill
    #include <sys/wait.h> // For waitpid
    #include <sys/socket.h> // For socket functions
    #include <netinet/in.h> // For sockaddr_in
    #include <fcntl.h>
#ifdef __APPLE__
    #include <mach-o/dyld.h>
#endif

    #define PATH_SEP "/"
    #define HOME_ENV "HOME"
#endif // End of platform-specific block

// Constants
#define MAX_URL_SIZE 2048
#define MAX_TOKEN_SIZE 4096
#define MAX_HEADER_SIZE (MAX_TOKEN_SIZE + 128)
#define MAX_CMD_SIZE (MAX_URL_SIZE * 2 + 100)
#define MAX_PATH_SIZE 512
#define MAX_RESPONSE_SIZE 8192
#define CONFIG_DIR ".cdrive"
#define TOKEN_FILE "token.json"
#define CLIENT_ID_FILE "client_id.json"
#define UPDATE_CACHE_FILE "update_cache.json"
#define UPDATE_CACHE_EXPIRE_HOURS 4  // Cache update checks for 4 hours

// Colors for terminal output
#define COLOR_RESET     "\033[0m"
#define COLOR_BOLD      "\033[1m"
#define COLOR_BOLD_GREEN "\033[1;32m"
#define COLOR_RED       "\033[31m"
#define COLOR_GREEN     "\033[32m"
#define COLOR_YELLOW    "\033[33m"
#define COLOR_BLUE      "\033[34m"
#define COLOR_MAGENTA   "\033[35m"
#define COLOR_CYAN      "\033[36m"
#define COLOR_WHITE     "\033[37m"
#define COLOR_BG_GREEN  "\033[42m"
#define COLOR_BG_BLUE   "\033[44m"

// OAuth2 Configuration
#define OAUTH_AUTH_URL "https://accounts.google.com/o/oauth2/v2/auth"
#define OAUTH_TOKEN_URL "https://oauth2.googleapis.com/token"
#define DRIVE_API_URL "https://www.googleapis.com/drive/v3/files"
#define UPLOAD_API_URL "https://www.googleapis.com/upload/drive/v3/files"
#define REDIRECT_URI "http://localhost:8080/"
#define SCOPE "https://www.googleapis.com/auth/drive"

// Menu options
typedef enum {
    MENU_CREDENTIALS = 0,
    MENU_HELP = 1,
    MENU_EXIT = 2
} MenuOption;

// Structures
typedef struct {
    char *data;
    size_t size;
} APIResponse;

typedef struct {
    char access_token[MAX_TOKEN_SIZE];
    char refresh_token[MAX_TOKEN_SIZE];
    char token_type[64];
    int expires_in;
} OAuthTokens;

typedef struct {
    char client_id[512];
    char client_secret[256];
} ClientCredentials;

typedef struct {
    char id[64];
    char name[256];
    char webViewLink[MAX_URL_SIZE];
    char webContentLink[MAX_URL_SIZE];
} DriveFile;

// Global variables (declared in main.c)
extern ClientCredentials g_client_creds;
extern OAuthTokens g_tokens;
extern char g_last_upload_link[MAX_URL_SIZE];
extern int g_json_mode;
extern int g_no_color;
extern int g_quiet;
extern char g_profile[64];
extern int g_oauth_port;

// Function declarations
int cdrive_auth_login(int headless);
int cdrive_auth_logout(void);
int cdrive_upload(const char *source_path, const char *target_folder);
int cdrive_list_files(const char *folder_id);
int cdrive_create_folder(const char *folder_name, const char *parent_id);

// Version and update information
#define CDRIVE_VERSION "1.4.0"
#define CDRIVE_RELEASE_DATE "2026-12-28"
#define GITHUB_REPO_URL "https://api.github.com/repos/batuhantrkgl/CDrive/releases/latest"
#define GITHUB_REPO_HTML_URL "https://github.com/batuhantrkgl/CDrive"
#define GITHUB_RELEASES_URL "https://github.com/batuhantrkgl/CDrive/releases"

#define RESUMABLE_UPLOAD_THRESHOLD (5LL * 1024LL * 1024LL)
#define RESUMABLE_CHUNK_SIZE (8LL * 1024LL * 1024LL)

typedef struct {
    char version[64];
    char release_date[16];
    char download_url[512];
    char checksums_url[512];
    char asset_name[128];
    char tag_name[64];
    int is_newer;
} UpdateInfo;

// Helper functions
int setup_config_dir(void);
int save_tokens(const OAuthTokens *tokens);
int load_tokens(OAuthTokens *tokens);
int load_client_credentials(ClientCredentials *creds);
int refresh_access_token(OAuthTokens *tokens);
int get_user_info(char *user_name, size_t name_size);
const char *get_file_mime_type(const char *filename);
size_t write_response_callback(char *contents, size_t size, size_t nmemb, void *userp);
int cdrive_api_get(const char *url, APIResponse *response);
void print_usage(void);
void print_version(void);
void print_version_with_update_check(void);
int check_for_updates(UpdateInfo *update_info);
int force_check_for_updates(UpdateInfo *update_info);
int download_and_install_update(const UpdateInfo *update_info, int auto_install);
int compare_versions(const char *current, const char *latest);
int start_local_server(char *auth_code, size_t max_code_len, const char *auth_url, int open_browser, const char *expected_state);
char *url_encode(const char *str);
char *url_decode(const char *str);
char *escape_drive_query(const char *str);

// Search and share commands
int cdrive_search(const char *query);
int cdrive_share(const char *file_id, const char *email, const char *role);
int cdrive_glob(const char *pattern, char ***results, int *count);

// Modular API / config / CLI helpers (api.c, cli.c, path.c)
int cdrive_config_dir(char *out, size_t out_size);
int cdrive_config_file(const char *name, char *out, size_t out_size);
int cdrive_ensure_auth(void);
int cdrive_api_request(const char *method, const char *url, const char *json_body, APIResponse *response, long *http_code_out);
int cdrive_api_list_all(const char *base_url, json_object **out_array, int max_pages);
int cdrive_api_get_file_meta(const char *file_id, const char *fields, json_object **out_obj);
int cdrive_api_stream_to_fp(const char *url, FILE *fp, long *http_code_out);
void cdrive_print_api_error(const char *prefix, long http_code, const APIResponse *resp);
void cdrive_format_bytes(char *buf, size_t size, double bytes);
int cdrive_is_folder_mime(const char *mime);
int cdrive_is_google_workspace_mime(const char *mime);
const char *cdrive_default_export_mime(const char *google_mime, const char **ext_out);
const char *cdrive_export_mime_for_format(const char *google_mime, const char *fmt, const char **ext_out);
const char *cdrive_color(const char *code);
int cdrive_confirm(const char *prompt, int assume_yes);
int cdrive_print_completion(const char *shell);
int cdrive_resolve_ref(const char *ref, char *id_out, size_t id_size, int *is_folder_out);
int cdrive_set_profile(const char *profile);

// File lifecycle, metadata, discovery (files.c)
int cdrive_info(const char *ref);
int cdrive_mv(const char *ref, const char *new_name, const char *new_parent_ref);
int cdrive_cp(const char *ref, const char *new_name, const char *dest_folder_ref);
int cdrive_rm(const char *ref, int permanent, int assume_yes);
int cdrive_restore(const char *ref);
int cdrive_empty_trash(int assume_yes);
int cdrive_about(void);
int cdrive_list_files_ex(const char *folder_ref, int long_fmt, int shared_with_me, int trashed, const char *drive_id);
int cdrive_list_files_opts(const char *folder_ref, int long_fmt, int shared_with_me, int trashed, const char *drive_id, const char *sort_by, int reverse, int limit);
int cdrive_list_files_full(const char *folder_ref, int long_fmt, int shared_with_me, int trashed, int starred, const char *drive_id, const char *sort_by, int reverse, int limit);
int cdrive_open(const char *ref);
int cdrive_du(const char *folder_ref);
int open_browser_url(const char *url);

// Config (config.c)
void cdrive_apply_config_defaults(void);
int cdrive_config_get_str(const char *key, char *out, size_t out_size);
int cdrive_config_show(void);
int cdrive_config_get(const char *key);
int cdrive_config_set(const char *key, const char *value);

// Drive API gems (extras.c)
int cdrive_list_drives(void);
int cdrive_revisions_list(const char *ref);
int cdrive_revisions_pull(const char *ref, const char *rev_id, const char *out_name);
int cdrive_revisions_rm(const char *ref, const char *rev_id, int assume_yes);
int cdrive_set_starred(const char *ref, int starred);
int cdrive_verify(const char *local_path, const char *ref);
int cdrive_shortcut(const char *target_ref, const char *name, const char *dest_folder_ref);

// Sync with ignore, MD5, watch, summary (sync.c)
int cdrive_sync_push_ex(const char *local_dir, const char *remote_folder_id, int dry_run, int do_delete, int assume_yes, const char **excludes, int exclude_count, int watch_secs);
int cdrive_sync_pull_ex(const char *remote_folder_id, const char *local_dir, int dry_run, int do_delete, int assume_yes, const char *export_fmt, const char **excludes, int exclude_count, int watch_secs);
int cdrive_upload_recursive_ex(const char *local_dir, const char *parent_folder_id, const char **excludes, int exclude_count);
int cdrive_search_ex(const char *query, const char *type_filter, const char *in_folder_ref, int trashed, int shared_with_me, const char *drive_id);
int cdrive_tree(const char *folder_ref, int max_depth);
int cdrive_cat(const char *ref, const char *export_fmt);

// Permissions (perms.c)
int cdrive_share_ex(const char *ref, const char *email, const char *role, int anyone);
int cdrive_permissions_list(const char *ref);
int cdrive_permissions_revoke(const char *ref, const char *perm_id);

// Resumable uploads, exports, recursive transfers, sync (sync.c)
int cdrive_upload_resumable(const char *source_path, const char *target_folder_id, const char *remote_name);
int cdrive_upload_stdin(const char *remote_name, const char *target_folder_id);
int cdrive_upload_recursive(const char *local_dir, const char *parent_folder_id);
int cdrive_pull_export(const char *file_id, const char *google_mime, const char *output_name, const char *fmt);
int cdrive_pull_recursive(const char *folder_id, const char *local_dir, const char *export_fmt);
int cdrive_sync_push(const char *local_dir, const char *remote_folder_id, int dry_run, int do_delete, int assume_yes);
int cdrive_sync_pull(const char *remote_folder_id, const char *local_dir, int dry_run, int do_delete, int assume_yes, const char *export_fmt);
int cdrive_download_with_export(const char *ref, const char *output_name, const char *export_fmt);

// Interactive UI functions
int show_interactive_menu(const char *title, const char **options, int num_options);
void print_colored(const char *text, const char *color);
void print_header(const char *title);
void print_success(const char *message);
void print_error(const char *message);
void print_info(const char *message);
void print_warning(const char *message);


// Loading spinner functions
typedef struct {
    volatile int active;
    pthread_t thread;
    char message[256];
} LoadingSpinner;

void start_spinner(LoadingSpinner *spinner, const char *message);
void stop_spinner(LoadingSpinner *spinner);
void *spinner_thread(void *arg);

#endif // cdrive_H
