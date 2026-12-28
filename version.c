#define _GNU_SOURCE
#include "cdrive.h"
#ifndef _WIN32
#include <dirent.h>
#else
#include <process.h>
#endif

// Forward declarations
static int save_update_cache(const UpdateInfo *update_info);
static int load_update_cache(UpdateInfo *update_info);

// Function to force check for updates (bypass cache)
int force_check_for_updates(UpdateInfo *update_info) {
    // Delete cache file to force fresh check
    char cache_path[MAX_PATH_SIZE];
    const char *home_dir = getenv(HOME_ENV);
    
    if (home_dir) {
        snprintf(cache_path, sizeof(cache_path), "%s%s%s%s%s", 
                 home_dir, PATH_SEP, CONFIG_DIR, PATH_SEP, UPDATE_CACHE_FILE);
        unlink(cache_path); // Remove cache file
    }
    
    int result = check_for_updates(update_info);
    
    // Save new result to cache if successful
    if (result == 0) {
        save_update_cache(update_info);
    }
    
    return result;
}

// Cache functions for update checking
static int save_update_cache(const UpdateInfo *update_info) {
    char cache_path[MAX_PATH_SIZE];
    const char *home_dir = getenv(HOME_ENV);
    
    if (!home_dir) return -1;
    
    snprintf(cache_path, sizeof(cache_path), "%s%s%s%s%s", 
             home_dir, PATH_SEP, CONFIG_DIR, PATH_SEP, UPDATE_CACHE_FILE);
    
    FILE *file = fopen(cache_path, "w");
    if (!file) return -1;
    
    time_t now = time(NULL);
    
    json_object *cache_obj = json_object_new_object();
    json_object_object_add(cache_obj, "timestamp", json_object_new_int64((int64_t)now));
    json_object_object_add(cache_obj, "version", json_object_new_string(update_info->version));
    json_object_object_add(cache_obj, "release_date", json_object_new_string(update_info->release_date));
    json_object_object_add(cache_obj, "tag_name", json_object_new_string(update_info->tag_name));
    json_object_object_add(cache_obj, "download_url", json_object_new_string(update_info->download_url));
    json_object_object_add(cache_obj, "checksums_url", json_object_new_string(update_info->checksums_url));
    json_object_object_add(cache_obj, "asset_name", json_object_new_string(update_info->asset_name));
    json_object_object_add(cache_obj, "is_newer", json_object_new_boolean(update_info->is_newer));
    
    fprintf(file, "%s\n", json_object_to_json_string_ext(cache_obj, JSON_C_TO_STRING_PRETTY));
    json_object_put(cache_obj);
    
    if (fclose(file) != 0) return -1;
    return 0;
}

static int load_update_cache(UpdateInfo *update_info) {
    char cache_path[MAX_PATH_SIZE];
    const char *home_dir = getenv(HOME_ENV);
    
    if (!home_dir) return -1;
    
    snprintf(cache_path, sizeof(cache_path), "%s%s%s%s%s", 
             home_dir, PATH_SEP, CONFIG_DIR, PATH_SEP, UPDATE_CACHE_FILE);
    
    FILE *file = fopen(cache_path, "r");
    if (!file) return -1;
    
    char buffer[4096];
    size_t bytes_read = fread(buffer, 1, sizeof(buffer) - 1, file);
    fclose(file);
    buffer[bytes_read] = '\0';
    
    json_object *root = json_tokener_parse(buffer);
    if (!root) return -1;
    
    // Check if cache is still valid
    json_object *timestamp_obj;
    if (json_object_object_get_ex(root, "timestamp", &timestamp_obj)) {
        time_t cached_time = json_object_get_int64(timestamp_obj);
        time_t now = time(NULL);
        
        // If cache is older than UPDATE_CACHE_EXPIRE_HOURS, invalidate it
        if (now - cached_time > UPDATE_CACHE_EXPIRE_HOURS * 3600) {
            json_object_put(root);
            return -1;
        }
    } else {
        json_object_put(root);
        return -1;
    }
    
    // Load cached data
    json_object *version_obj, *release_date_obj, *tag_name_obj, *download_url_obj, *is_newer_obj;
    
    if (json_object_object_get_ex(root, "version", &version_obj)) {
        strncpy(update_info->version, json_object_get_string(version_obj), 
                sizeof(update_info->version) - 1);
        update_info->version[sizeof(update_info->version) - 1] = '\0';
    }
    
    if (json_object_object_get_ex(root, "release_date", &release_date_obj)) {
        strncpy(update_info->release_date, json_object_get_string(release_date_obj), 
                sizeof(update_info->release_date) - 1);
        update_info->release_date[sizeof(update_info->release_date) - 1] = '\0';
    }
    
    if (json_object_object_get_ex(root, "tag_name", &tag_name_obj)) {
        strncpy(update_info->tag_name, json_object_get_string(tag_name_obj), 
                sizeof(update_info->tag_name) - 1);
        update_info->tag_name[sizeof(update_info->tag_name) - 1] = '\0';
    }
    
    if (json_object_object_get_ex(root, "download_url", &download_url_obj)) {
        const char *val = json_object_get_string(download_url_obj);
        if (val) {
            strncpy(update_info->download_url, val, sizeof(update_info->download_url) - 1);
            update_info->download_url[sizeof(update_info->download_url) - 1] = '\0';
        }
    }

    json_object *checksums_url_obj, *asset_name_obj;
    if (json_object_object_get_ex(root, "checksums_url", &checksums_url_obj)) {
        const char *val = json_object_get_string(checksums_url_obj);
        if (val) {
            strncpy(update_info->checksums_url, val, sizeof(update_info->checksums_url) - 1);
            update_info->checksums_url[sizeof(update_info->checksums_url) - 1] = '\0';
        }
    }

    if (json_object_object_get_ex(root, "asset_name", &asset_name_obj)) {
        const char *val = json_object_get_string(asset_name_obj);
        if (val) {
            strncpy(update_info->asset_name, val, sizeof(update_info->asset_name) - 1);
            update_info->asset_name[sizeof(update_info->asset_name) - 1] = '\0';
        }
    }
    
    if (json_object_object_get_ex(root, "is_newer", &is_newer_obj)) {
        update_info->is_newer = json_object_get_boolean(is_newer_obj);
    }
    
    json_object_put(root);
    return 0;
}

void print_version(void) {
    print_colored("CDrive", COLOR_BOLD);
    printf(" version ");
    print_colored(CDRIVE_VERSION " (" CDRIVE_RELEASE_DATE ")", COLOR_GREEN);
    printf("\n");
    print_colored(GITHUB_RELEASES_URL "\n", COLOR_BLUE);
    printf("A professional Google Drive command-line interface\n");
    printf("Built with C Programming Language Using Love\n");
    printf("Made By: ");
    print_colored("Batuhantrkgl\n", COLOR_CYAN);
}

void print_version_with_update_check(void) {
    if (g_json_mode) {
        UpdateInfo update_info = {0};
        if (load_update_cache(&update_info) != 0) {
            check_for_updates(&update_info);
        }
        json_object *v_obj = json_object_new_object();
        json_object_object_add(v_obj, "version", json_object_new_string(CDRIVE_VERSION));
        json_object_object_add(v_obj, "release_date", json_object_new_string(CDRIVE_RELEASE_DATE));
        if (update_info.version[0]) {
            json_object_object_add(v_obj, "latest_version", json_object_new_string(update_info.version));
            json_object_object_add(v_obj, "is_newer", json_object_new_boolean(update_info.is_newer));
        }
        printf("%s\n", json_object_to_json_string(v_obj));
        json_object_put(v_obj);
        return;
    }

    // Print basic version info
    print_version();
    
    printf("\n");
    
    UpdateInfo update_info = {0};
    
    // Try to load from cache first
    int cache_result = load_update_cache(&update_info);
    
    if (cache_result == 0) {
        // We have valid cached data
        print_colored("[*] ", COLOR_BLUE);
        printf("Using cached update information...\n");
        
        if (update_info.is_newer) {
            printf("\n");
            print_colored("[+] ", COLOR_GREEN);
            print_colored("Update Available! ", COLOR_BOLD);
            printf("Version %s", update_info.version);
            if (strlen(update_info.release_date) > 0) {
                printf(" (%s)", update_info.release_date);
            }
            printf("\n");
            
            print_colored("[*] ", COLOR_CYAN);
            printf("Run ");
            print_colored("cdrive update --auto", COLOR_YELLOW);
            printf(" to install pre-compiled binary\n");
            
            print_colored("[*] ", COLOR_CYAN);
            printf("Or run ");
            print_colored("cdrive update --compile", COLOR_YELLOW);
            printf(" to automatically compile it on your machine\n");
            
            print_colored("[*] ", COLOR_CYAN);
            printf("View releases: ");
            print_colored(GITHUB_RELEASES_URL "\n", COLOR_BLUE);
        } else {
            printf("\n");
            print_colored("[+] ", COLOR_GREEN);
            printf("You're running the latest version!\n");
        }
        
        print_colored("[*] ", COLOR_BLUE);
        printf("Use ");
        print_colored("cdrive update --check", COLOR_YELLOW);
        printf(" to force refresh\n");
        return;
    }
    
    // Cache miss or expired, check online
    LoadingSpinner spinner = {0};
    start_spinner(&spinner, "Checking for updates...");
    
    int update_result = check_for_updates(&update_info);
    
    stop_spinner(&spinner);
    
    if (update_result == 0) {
        // Save successful result to cache
        save_update_cache(&update_info);
        
        if (update_info.is_newer) {
            printf("\n");
            print_colored("[+] ", COLOR_GREEN);
            print_colored("Update Available! ", COLOR_BOLD);
            printf("Version %s", update_info.version);
            if (strlen(update_info.release_date) > 0) {
                printf(" (%s)", update_info.release_date);
            }
            printf("\n");
            
            print_colored("[*] ", COLOR_CYAN);
            printf("Run ");
            print_colored("cdrive update --auto", COLOR_YELLOW);
            printf(" to install pre-compiled binary\n");
            
            print_colored("[*] ", COLOR_CYAN);
            printf("Or run ");
            print_colored("cdrive update --compile", COLOR_YELLOW);
            printf(" to automatically compile it on your machine\n");
            
            print_colored("[*] ", COLOR_CYAN);
            printf("View releases: ");
            print_colored(GITHUB_RELEASES_URL "\n", COLOR_BLUE);
        } else {
            printf("\n");
            print_colored("[+] ", COLOR_GREEN);
            printf("You're running the latest version!\n");
        }
    } else if (update_result == -2) {
        printf("\n");
        print_colored("[!] ", COLOR_YELLOW);
        printf("GitHub API rate limit exceeded. Try again later.\n");
    } else if (update_result == -3) {
        printf("\n");
        print_colored("[!] ", COLOR_RED);
        printf("Repository not found or releases not available.\n");
        print_colored("[*] ", COLOR_CYAN);
        printf("Check: ");
        print_colored(GITHUB_RELEASES_URL "\n", COLOR_BLUE);
    } else if (update_result == -4) {
        printf("\n");
        print_colored("[*] ", COLOR_CYAN);
        printf("Latest release is a pre-release. No new stable updates available.\n");
    } else {
        printf("\n");
        print_colored("[!] ", COLOR_YELLOW);
        printf("Could not check for updates. Please check your internet connection.\n");
        print_colored("[*] ", COLOR_CYAN);
        printf("Manual check: ");
        print_colored(GITHUB_RELEASES_URL "\n", COLOR_BLUE);
    }
}

int compare_versions(const char *current, const char *latest) {
    // Simple version comparison (assumes semantic versioning x.y.z)
    // Returns: 1 if latest > current, -1 if latest < current, 0 if equal
    
    if (!current || !latest) return 0;
    
    int current_major = 0, current_minor = 0, current_patch = 0;
    int latest_major = 0, latest_minor = 0, latest_patch = 0;
    
    // Parse current version with more flexible parsing (remove 'v' prefix if present)
    const char *curr_str = current;
    if (current[0] == 'v' || current[0] == 'V') {
        curr_str = current + 1;
    }
    int current_parsed = sscanf(curr_str, "%d.%d.%d", &current_major, &current_minor, &current_patch);
    if (current_parsed < 1) return 0; // Invalid format
    
    // Parse latest version (remove 'v' prefix if present)
    const char *version_str = latest;
    if (latest[0] == 'v' || latest[0] == 'V') {
        version_str = latest + 1;
    }
    
    int latest_parsed = sscanf(version_str, "%d.%d.%d", &latest_major, &latest_minor, &latest_patch);
    if (latest_parsed < 1) return 0; // Invalid format
    
    // Handle cases where minor or patch versions are missing
    if (current_parsed < 2) current_minor = 0;
    if (current_parsed < 3) current_patch = 0;
    if (latest_parsed < 2) latest_minor = 0;
    if (latest_parsed < 3) latest_patch = 0;
    
    // Compare versions
    if (latest_major > current_major) return 1;
    if (latest_major < current_major) return -1;
    
    if (latest_minor > current_minor) return 1;
    if (latest_minor < current_minor) return -1;
    
    if (latest_patch > current_patch) return 1;
    if (latest_patch < current_patch) return -1;
    
    return 0; // Equal
}

int check_for_updates(UpdateInfo *update_info) {
    CURL *curl;
    CURLcode res;
    APIResponse response = {0};
    
    curl = curl_easy_init();
    if (!curl) {
        return -1;
    }
    
    // Set up headers for GitHub API
    struct curl_slist *headers = NULL;
    headers = curl_slist_append(headers, "User-Agent: cdrive/" CDRIVE_VERSION " (+https://github.com/batuhantrkgl/CDrive)");
    headers = curl_slist_append(headers, "Accept: application/vnd.github.v3+json");
    headers = curl_slist_append(headers, "X-GitHub-Api-Version: 2022-11-28");
    
    // Configure curl with better options
    curl_easy_setopt(curl, CURLOPT_URL, GITHUB_REPO_URL);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_response_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L); // 15 second timeout
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L); // 10 second connect timeout
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 3L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    
    // Perform request
    res = curl_easy_perform(curl);
    
    // Check HTTP status
    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    
    // Clean up curl
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    
    // Handle different error cases
    if (res != CURLE_OK) {
        if (response.data) free(response.data);
        if (res == CURLE_OPERATION_TIMEDOUT) {
            return -1; // Timeout
        }
        return -1; // Other curl error
    }
    
    // Handle HTTP error codes
    if (http_code == 403) {
        if (response.data) free(response.data);
        return -2; // Rate limited
    } else if (http_code == 404) {
        if (response.data) free(response.data);
        return -3; // Repository not found
    } else if (http_code != 200) {
        if (response.data) free(response.data);
        return -1; // Other HTTP error
    }
    
    if (!response.data || response.size == 0) {
        if (response.data) free(response.data);
        return -1;
    }
    
    // Parse JSON response
    json_object *root = json_tokener_parse(response.data);
    if (!root) {
        free(response.data);
        return -1;
    }
    
    // Check if response has error message
    json_object *message_obj;
    if (json_object_object_get_ex(root, "message", &message_obj)) {
        const char *message = json_object_get_string(message_obj);
        if (strstr(message, "rate limit") || strstr(message, "Rate limit")) {
            json_object_put(root);
            free(response.data);
            return -2;
        }
    }
    
    // Extract release information
    json_object *tag_name_obj, *published_at_obj, *assets_obj, *prerelease_obj;
    
    // Check if this is a prerelease (skip prereleases)
    if (json_object_object_get_ex(root, "prerelease", &prerelease_obj)) {
        if (json_object_get_boolean(prerelease_obj)) {
            json_object_put(root);
            free(response.data);
            return -4; // Skip prereleases
        }
    }
    
    if (json_object_object_get_ex(root, "tag_name", &tag_name_obj)) {
        const char *tag_name = json_object_get_string(tag_name_obj);
        if (tag_name && strlen(tag_name) > 0) {
            strncpy(update_info->tag_name, tag_name, sizeof(update_info->tag_name) - 1);
            update_info->tag_name[sizeof(update_info->tag_name) - 1] = '\0';
            
            // Extract version (remove 'v' prefix if present)
            const char *version_str = tag_name;
            if (tag_name[0] == 'v' || tag_name[0] == 'V') {
                version_str = tag_name + 1;
            }
            strncpy(update_info->version, version_str, sizeof(update_info->version) - 1);
            update_info->version[sizeof(update_info->version) - 1] = '\0';
        }
    }

    // If tag_name is non-semver (e.g., "nightly-abc1234"), try extracting "(vX.Y.Z...)" from release name
    if (!(update_info->version[0] >= '0' && update_info->version[0] <= '9')) {
        json_object *name_obj = NULL;
        if (json_object_object_get_ex(root, "name", &name_obj)) {
            const char *rel_name = json_object_get_string(name_obj);
            if (rel_name) {
                const char *lparen = strchr(rel_name, '(');
                if (lparen) {
                    const char *vs = lparen + 1;
                    if (*vs == 'v' || *vs == 'V') vs++;
                    if (*vs >= '0' && *vs <= '9') {
                        const char *rparen = strchr(vs, ')');
                        size_t vlen = rparen ? (size_t)(rparen - vs) : strlen(vs);
                        if (vlen >= sizeof(update_info->version)) vlen = sizeof(update_info->version) - 1;
                        memcpy(update_info->version, vs, vlen);
                        update_info->version[vlen] = '\0';
                    }
                }
            }
        }
    }
    
    if (json_object_object_get_ex(root, "published_at", &published_at_obj)) {
        const char *published_at = json_object_get_string(published_at_obj);
        // Extract date from ISO 8601 format (YYYY-MM-DDTHH:MM:SSZ)
        if (published_at && strlen(published_at) >= 10) {
            snprintf(update_info->release_date, sizeof(update_info->release_date), 
                     "%.4s-%.2s-%.2s", published_at, published_at + 5, published_at + 8);
        }
    }
    
    // Look for download assets with better platform detection
    if (json_object_object_get_ex(root, "assets", &assets_obj)) {
        int assets_len = json_object_array_length(assets_obj);
        const char *platform_keyword = NULL;
        const char *arch_keyword = NULL;
        
        // Determine platform and architecture
#ifdef _WIN32
        platform_keyword = "windows";
        #ifdef _WIN64
            arch_keyword = "x86_64";
        #else
            arch_keyword = "i386";
        #endif
#elif defined(__APPLE__)
        platform_keyword = "darwin";
        #ifdef __aarch64__
            arch_keyword = "arm64";
        #else
            arch_keyword = "x86_64";
        #endif
#else
        platform_keyword = "linux";
        #ifdef __aarch64__
            arch_keyword = "arm64";
        #elif defined(__arm__)
            arch_keyword = "armv7";
        #elif defined(__i386__)
            arch_keyword = "i386";
        #else
            arch_keyword = "x86_64";
        #endif
#endif
        
        for (int i = 0; i < assets_len; i++) {
            json_object *asset = json_object_array_get_idx(assets_obj, i);
            json_object *name_obj, *download_url_obj;
            
            if (json_object_object_get_ex(asset, "name", &name_obj) &&
                json_object_object_get_ex(asset, "browser_download_url", &download_url_obj)) {
                
                const char *asset_name = json_object_get_string(name_obj);
                
                // Look for appropriate binary for current platform
                int platform_matches = 0;
                if (platform_keyword) {
                    if (strstr(asset_name, platform_keyword)) {
                        platform_matches = 1;
                    }
#ifdef _WIN32
                    else if (strstr(asset_name, "win")) {
                        platform_matches = 1;
                    }
#endif
#ifdef __APPLE__
                    else if (strstr(asset_name, "macos") || strstr(asset_name, "osx") || strstr(asset_name, "apple")) {
                        platform_matches = 1;
                    }
#endif
                }

                if (platform_matches) {
                    // Check architecture if specified
                    int arch_matches = 0;
                    if (!arch_keyword) {
                        arch_matches = 1;
                    } else if (strstr(asset_name, arch_keyword)) {
                        arch_matches = 1;
                    } else if (strcmp(arch_keyword, "x86_64") == 0 && (strstr(asset_name, "amd64") || strstr(asset_name, "x64"))) {
                        arch_matches = 1;
                    } else if (strcmp(arch_keyword, "arm64") == 0 && strstr(asset_name, "aarch64")) {
                        arch_matches = 1;
                    } else if (strcmp(arch_keyword, "armv7") == 0 && strstr(asset_name, "armhf")) {
                        arch_matches = 1;
                    }

                    if (arch_matches && !update_info->download_url[0]) {
                        const char *download_url = json_object_get_string(download_url_obj);
                        strncpy(update_info->download_url, download_url, sizeof(update_info->download_url) - 1);
                        update_info->download_url[sizeof(update_info->download_url) - 1] = '\0';
                        strncpy(update_info->asset_name, asset_name, sizeof(update_info->asset_name) - 1);
                        update_info->asset_name[sizeof(update_info->asset_name) - 1] = '\0';
                    }
                }

                if (strcmp(asset_name, "checksums.txt") == 0 && !update_info->checksums_url[0]) {
                    const char *cs_url = json_object_get_string(download_url_obj);
                    if (cs_url) {
                        strncpy(update_info->checksums_url, cs_url, sizeof(update_info->checksums_url) - 1);
                        update_info->checksums_url[sizeof(update_info->checksums_url) - 1] = '\0';
                    }
                }
            }
        }
    }
    
    // Compare versions only if we have valid version strings
    if (strlen(update_info->version) > 0) {
        update_info->is_newer = (compare_versions(CDRIVE_VERSION, update_info->version) > 0);
    } else {
        json_object_put(root);
        free(response.data);
        return -1; // No valid version found
    }
    
    json_object_put(root);
    free(response.data);
    
    return 0;
}

// Progress callback for download
struct DownloadProgress {
    LoadingSpinner *spinner;
    size_t total_size;
    size_t downloaded;
    int has_started;
    time_t last_update;
};

static int download_progress_callback(void *clientp, curl_off_t dltotal, curl_off_t dlnow, 
                                     curl_off_t ultotal, curl_off_t ulnow) {
    (void)ultotal;
    (void)ulnow;
    
    struct DownloadProgress *progress = (struct DownloadProgress *)clientp;
    
    if (dltotal <= 0) return 0;

    // On the first call, print a newline to not overwrite the "Downloading..." message
    if (!progress->has_started) {
        printf("\n");
        progress->has_started = 1;
    }

    time_t now = time(NULL);
    if (now > progress->last_update || dlnow == dltotal) {
        progress->last_update = now;
        
        double percent = (double)dlnow / (double)dltotal * 100.0;
        if (percent > 100.0) percent = 100.0;
        if (percent < 0.0) percent = 0.0;
        int bar_width = 40;
        int pos = (int)(bar_width * (percent / 100.0));
        if (pos < 0) pos = 0;
        if (pos > bar_width) pos = bar_width;

        printf("\r%s[", COLOR_GREEN);
        for (int i = 0; i < bar_width; ++i) {
            if (i < pos) printf("=");
            else if (i == pos) printf(">");
            else printf(" ");
        }
        printf("] %s%.1f%% ", COLOR_RESET, percent);

        // Print downloaded/total size
        printf("(%.1f/%.1f MB)", (double)dlnow / (1024*1024), (double)dltotal / (1024*1024));
        
        fflush(stdout);
    }
    
    return 0;
}

static int remove_directory_recursive(const char *path) {
    if (!path || !*path || !strstr(path, "cdrive_")) return -1;

#ifdef _WIN32
    char search_path[1024];
    snprintf(search_path, sizeof(search_path), "%s\\*", path);
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search_path, &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
            char child[1024];
            snprintf(child, sizeof(child), "%s\\%s", path, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                remove_directory_recursive(child);
            } else {
                DeleteFileA(child);
            }
        } while (FindNextFileA(hFind, &fd));
        FindClose(hFind);
    }
    return RemoveDirectoryA(path) ? 0 : -1;
#else
    DIR *dir = opendir(path);
    if (!dir) return -1;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        char child[1024];
        snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
        struct stat st;
        if (lstat(child, &st) == 0 && S_ISDIR(st.st_mode)) {
            remove_directory_recursive(child);
        } else {
            unlink(child);
        }
    }
    closedir(dir);
    return rmdir(path);
#endif
}

static int ends_with(const char *str, const char *suffix) {
    if (!str || !suffix) return 0;
    size_t slen = strlen(str);
    size_t xlen = strlen(suffix);
    if (slen < xlen) return 0;
    return strcmp(str + slen - xlen, suffix) == 0;
}

static int verify_download_checksum(const char *checksums_url, const char *asset_name, const char *file_path) {
    if (!checksums_url || !checksums_url[0]) return 0; // No checksums file published

    APIResponse resp = {0};
    CURL *curl = curl_easy_init();
    if (!curl) return -1;

    struct curl_slist *headers = NULL;
    headers = curl_slist_append(headers, "User-Agent: cdrive/" CDRIVE_VERSION " (+https://github.com/batuhantrkgl/CDrive)");

    curl_easy_setopt(curl, CURLOPT_URL, checksums_url);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_response_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &resp);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 3L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

    CURLcode res = curl_easy_perform(curl);
    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK || http_code != 200 || !resp.data) {
        if (resp.data) free(resp.data);
        print_error("Failed to download checksums.txt for verification");
        return -1;
    }

    char expected[65] = {0};
    char *line = resp.data;
    while (*line) {
        char *eol = strchr(line, '\n');
        if (eol) *eol = '\0';

        // Format: "<64-hex>  <filename>" or "<64-hex> *<filename>"
        if (strlen(line) > 65 && (line[64] == ' ' || line[64] == '\t')) {
            char *fname = line + 64;
            while (*fname == ' ' || *fname == '\t' || *fname == '*') fname++;
            size_t flen = strlen(fname);
            while (flen > 0 && (fname[flen - 1] == '\r' || fname[flen - 1] == ' ' || fname[flen - 1] == '\t')) {
                fname[--flen] = '\0';
            }
            if (strcmp(fname, asset_name) == 0) {
                memcpy(expected, line, 64);
                expected[64] = '\0';
                for (int i = 0; i < 64; i++) {
                    if (expected[i] >= 'A' && expected[i] <= 'F') expected[i] = (char)(expected[i] + 32);
                }
                break;
            }
        }
        if (!eol) break;
        line = eol + 1;
    }
    free(resp.data);

    if (!expected[0]) {
        print_error("Asset entry not found in checksums.txt");
        return -1;
    }

    char actual[65] = {0};
    if (cdrive_sha256_file(file_path, actual) != 0) {
        print_error("Failed to compute SHA-256 of downloaded update");
        return -1;
    }

    if (!cdrive_ct_equal(expected, actual)) {
        print_error("SHA-256 checksum mismatch! Aborting update.");
        fprintf(stderr, "  Expected: %s\n  Actual:   %s\n", expected, actual);
        return -1;
    }

    print_success("SHA-256 checksum verified!");
    return 0;
}

static int extract_tar_gz(const char *archive_path, const char *dest_dir) {
#ifdef _WIN32
    const char *const args[] = {"tar", "-xzf", archive_path, "-C", dest_dir, NULL};
    return (_spawnvp(_P_WAIT, "tar", args) == 0) ? 0 : -1;
#else
    pid_t pid = fork();
    if (pid == 0) {
        char *const args[] = {"tar", "-xzf", (char *)archive_path, "-C", (char *)dest_dir, NULL};
        execvp("tar", args);
        _exit(127);
    } else if (pid > 0) {
        int status = 0;
        if (waitpid(pid, &status, 0) < 0) return -1;
        return (WIFEXITED(status) && WEXITSTATUS(status) == 0) ? 0 : -1;
    }
    return -1;
#endif
}

int download_and_install_update(const UpdateInfo *update_info, int auto_install) {
    if (!update_info->download_url[0]) {
        print_error("No download URL available for your platform");
        print_colored("[*] ", COLOR_CYAN);
        printf("Available platforms at: ");
        print_colored(GITHUB_RELEASES_URL "\n", COLOR_BLUE);
        return -1;
    }

    // Validate update version format
    for (const char *p = update_info->version; *p; p++) {
        if (!((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || *p == '.' || *p == '-' || *p == '_')) {
            print_error("Invalid characters in update version tag");
            return -1;
        }
    }

    const char *url_base = strrchr(update_info->download_url, '/');
    const char *asset_name = update_info->asset_name[0] ? update_info->asset_name : (url_base ? url_base + 1 : "cdrive");
    int is_archive = ends_with(asset_name, ".tar.gz") || ends_with(asset_name, ".tgz");
    
    printf("\n");
    print_colored("[*] ", COLOR_YELLOW);
    printf("Downloading cdrive %s (%s)...\n", update_info->version, asset_name);
    
    char temp_file[2048];
    char temp_dir[256];
    char extracted_file[1024];
    
#ifdef _WIN32
    const char *env_temp = getenv("TEMP");
    if (!env_temp) env_temp = getenv("TMP");
    if (!env_temp) env_temp = "C:\\Windows\\Temp";
    strncpy(temp_dir, env_temp, sizeof(temp_dir) - 1);
    temp_dir[sizeof(temp_dir) - 1] = '\0';
    snprintf(extracted_file, sizeof(extracted_file), "%s\\cdrive_update_%u", temp_dir, (unsigned)GetCurrentProcessId());
    if (mkdir(extracted_file, 0700) != 0) {
        print_error("Failed to create temporary directory");
        return -1;
    }
    snprintf(temp_file, sizeof(temp_file), "%s\\%s", extracted_file, is_archive ? "update.tar.gz" : asset_name);
#else
    const char *env_temp = getenv("TMPDIR");
    if (!env_temp) env_temp = "/tmp";
    strncpy(temp_dir, env_temp, sizeof(temp_dir) - 1);
    temp_dir[sizeof(temp_dir) - 1] = '\0';
    char dir_template[1024];
    snprintf(dir_template, sizeof(dir_template), "%s/cdrive_update_XXXXXX", temp_dir);
    char *created_dir = mkdtemp(dir_template);
    if (!created_dir) {
        print_error("Failed to create secure temporary directory");
        return -1;
    }
    strncpy(extracted_file, created_dir, sizeof(extracted_file) - 1);
    extracted_file[sizeof(extracted_file) - 1] = '\0';
    snprintf(temp_file, sizeof(temp_file), "%s/%s", extracted_file, is_archive ? "update.tar.gz" : asset_name);
#endif
    
    // Download file with progress tracking
    CURL *curl = curl_easy_init();
    if (!curl) {
        print_error("Failed to initialize download");
        remove_directory_recursive(extracted_file);
        return -1;
    }
    
    FILE *fp = fopen(temp_file, "wb");
    if (!fp) {
        print_error("Failed to create temporary file");
        printf("Target location: %s\n", temp_file);
        curl_easy_cleanup(curl);
        remove_directory_recursive(extracted_file);
        return -1;
    }
    
    struct DownloadProgress progress = {0};
    progress.last_update = time(NULL);
    progress.has_started = 0;
    
    curl_easy_setopt(curl, CURLOPT_URL, update_info->download_url);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, fp);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 600L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, download_progress_callback);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &progress);
    
    struct curl_slist *headers = NULL;
    headers = curl_slist_append(headers, "User-Agent: cdrive/" CDRIVE_VERSION " (+https://github.com/batuhantrkgl/CDrive)");
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    
    CURLcode res = curl_easy_perform(curl);
    printf("\n");

    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    
    int close_err = fclose(fp);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    
    if (res != CURLE_OK || http_code != 200 || close_err != 0) {
        print_error("Download failed");
        if (res == CURLE_OPERATION_TIMEDOUT) {
            printf("Download timed out. Please try again with a better connection.\n");
        } else if (http_code == 404) {
            printf("Download URL not found. The release might have been moved.\n");
        } else if (http_code != 200) {
            printf("HTTP error: %ld\n", http_code);
        } else if (res != CURLE_OK) {
            printf("Network error: %s\n", curl_easy_strerror(res));
        }
        remove_directory_recursive(extracted_file);
        return -1;
    }
    
    // Verify file size
    struct stat file_stat;
    if (stat(temp_file, &file_stat) == 0) {
        if (file_stat.st_size < 1024) {
            print_error("Downloaded file is too small. Download may have failed.");
            remove_directory_recursive(extracted_file);
            return -1;
        }
        
        print_success("Download completed!");
        if (file_stat.st_size > 1024 * 1024) {
            printf("Downloaded %.1f MB\n", (double)file_stat.st_size / (1024*1024));
        } else {
            printf("Downloaded %.1f KB\n", (double)file_stat.st_size / 1024);
        }
    } else {
        print_error("Could not verify downloaded file");
        remove_directory_recursive(extracted_file);
        return -1;
    }

    // Verify SHA-256 checksum if checksums.txt is available
    if (update_info->checksums_url[0]) {
        if (verify_download_checksum(update_info->checksums_url, asset_name, temp_file) != 0) {
            remove_directory_recursive(extracted_file);
            return -1;
        }
    }

    char binary_path[2048];
    if (is_archive) {
        printf("\n");
        print_colored("[*] ", COLOR_YELLOW);
        printf("Extracting archive...\n");

        if (extract_tar_gz(temp_file, extracted_file) != 0) {
            print_error("Failed to extract archive");
            remove_directory_recursive(extracted_file);
            return -1;
        }

#ifdef _WIN32
        snprintf(binary_path, sizeof(binary_path), "%s\\cdrive.exe", extracted_file);
        if (access(binary_path, F_OK) != 0) {
            snprintf(binary_path, sizeof(binary_path), "%s\\cdrive", extracted_file);
        }
#else
        snprintf(binary_path, sizeof(binary_path), "%s/cdrive", extracted_file);
#endif
        if (access(binary_path, F_OK) != 0) {
            print_error("Extracted binary not found");
            printf("Expected location: %s\n", binary_path);
            remove_directory_recursive(extracted_file);
            return -1;
        }
        print_success("Archive extracted successfully!");
    } else {
        snprintf(binary_path, sizeof(binary_path), "%s", temp_file);
    }
    
    if (auto_install) {
        printf("\n");
        print_colored("[*] ", COLOR_YELLOW);
        printf("Installing update...\n");
        
        // Get current executable path
        char current_exe[1024];
        int found_exe = 0;
        
#ifdef _WIN32
        if (GetModuleFileName(NULL, current_exe, sizeof(current_exe)) > 0) {
            found_exe = 1;
        }
#elif defined(__APPLE__)
        uint32_t size = sizeof(current_exe);
        if (_NSGetExecutablePath(current_exe, &size) == 0) {
            char real_path[1024];
            if (realpath(current_exe, real_path)) {
                strncpy(current_exe, real_path, sizeof(current_exe) - 1);
                current_exe[sizeof(current_exe) - 1] = '\0';
            }
            found_exe = 1;
        }
#else
        ssize_t len = readlink("/proc/self/exe", current_exe, sizeof(current_exe) - 1);
        if (len != -1) {
            current_exe[len] = '\0';
            found_exe = 1;
        }
#endif
        
        if (!found_exe) {
            print_warning("Could not determine current executable path");
            print_colored("[*] ", COLOR_CYAN);
            printf("Downloaded binary: %s\n", binary_path);
            printf("Please install manually by replacing your cdrive binary.\n");
            return 1;
        }
        
#ifdef _WIN32
        int has_permission = 1;
#else
        int has_permission = 0;
        if (geteuid() == 0 || access(current_exe, W_OK) == 0) {
            has_permission = 1;
        } else {
            char *dir_path = strdup(current_exe);
            if (dir_path) {
                char *last_slash = strrchr(dir_path, '/');
                if (last_slash) {
                    if (last_slash == dir_path) {
                        dir_path[1] = '\0';
                    } else {
                        *last_slash = '\0';
                    }
                    if (access(dir_path, W_OK) == 0) {
                        has_permission = 1;
                    }
                }
                free(dir_path);
            }
        }
#endif
        
        if (!has_permission) {
            print_warning("Permission denied for automatic installation");
            print_colored("[*] ", COLOR_CYAN);
            printf("Downloaded binary: %s\n", binary_path);
            print_colored("[*] ", COLOR_CYAN);
            printf("To install manually:\n");
#ifdef _WIN32
            printf("  move \"%s\" \"%s\"\n", binary_path, current_exe);
#else
            printf("  sudo mv \"%s\" \"%s\"\n", binary_path, current_exe);
            printf("  sudo chmod +x \"%s\"\n", current_exe);
#endif
            return 1;
        }
        
        // Reuse a single backup path instead of accumulating timestamped backups
        char backup_file[1032];
        snprintf(backup_file, sizeof(backup_file), "%s.bak", current_exe);
        
        int install_success = 0;
        
#ifdef _WIN32
        if (MoveFileEx(current_exe, backup_file, MOVEFILE_REPLACE_EXISTING) && 
            CopyFile(binary_path, current_exe, FALSE)) {
            install_success = 1;
        } else {
            MoveFileEx(backup_file, current_exe, MOVEFILE_REPLACE_EXISTING);
        }
#else
        if (rename(current_exe, backup_file) == 0) {
            if (rename(binary_path, current_exe) == 0) {
                if (chmod(current_exe, 0755) == 0) {
                    install_success = 1;
                }
            } else {
                FILE *src_f = fopen(binary_path, "rb");
                FILE *dst_f = fopen(current_exe, "wb");
                if (src_f && dst_f) {
                    char copy_buf[8192];
                    size_t n;
                    int copy_err = 0;
                    while ((n = fread(copy_buf, 1, sizeof(copy_buf), src_f)) > 0) {
                        if (fwrite(copy_buf, 1, n, dst_f) != n) {
                            copy_err = 1;
                            break;
                        }
                    }
                    fclose(src_f);
                    if (fclose(dst_f) != 0) copy_err = 1;
                    if (!copy_err && chmod(current_exe, 0755) == 0) {
                        unlink(binary_path);
                        install_success = 1;
                    }
                } else {
                    if (src_f) fclose(src_f);
                    if (dst_f) fclose(dst_f);
                }

                if (!install_success) {
                    rename(backup_file, current_exe);
                }
            }
        }
#endif
        
        if (install_success) {
            print_success("Update installed successfully!");
            print_colored("[+] ", COLOR_GREEN);
            printf("cdrive %s is now ready to use\n", update_info->version);
            print_colored("[*] ", COLOR_CYAN);
            printf("Previous version backed up as: %s\n", backup_file);
            remove_directory_recursive(extracted_file);
        } else {
            print_error("Installation failed");
            remove_directory_recursive(extracted_file);
            return -1;
        }
    } else {
        print_colored("[*] ", COLOR_CYAN);
        printf("Downloaded binary: %s\n", binary_path);
        print_colored("[*] ", COLOR_CYAN);
        printf("To install manually, replace your current cdrive binary with this file.\n");
    }
    
    return 0;
}
