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

// Function declarations
int cdrive_auth_login(int headless);
int cdrive_auth_logout(void);
int cdrive_upload(const char *source_path, const char *target_folder);
int cdrive_list_files(const char *folder_id);
int cdrive_create_folder(const char *folder_name, const char *parent_id);

// Version and update information
#define CDRIVE_VERSION "1.0.4"
#define CDRIVE_RELEASE_DATE "2026-12-28"
#define GITHUB_REPO_URL "https://api.github.com/repos/batuhantrkgl/CDrive/releases/latest"
#define GITHUB_REPO_HTML_URL "https://github.com/batuhantrkgl/CDrive"
#define GITHUB_RELEASES_URL "https://github.com/batuhantrkgl/CDrive/releases"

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
