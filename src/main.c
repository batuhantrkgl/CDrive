#define _GNU_SOURCE
#include "cdrive.h"
#ifndef _WIN32
#include <signal.h>
#endif

// Global variables
ClientCredentials g_client_creds;
OAuthTokens g_tokens;
char g_last_upload_link[MAX_URL_SIZE] = {0};
int g_json_mode = 0;
int g_no_color = 0;
int g_quiet = 0;
char g_profile[64] = {0};
int g_oauth_port = 8080;

static void remove_arg(int *argc, char *argv[], int idx, int count) {
    for (int j = idx; j < *argc - count; j++) {
        argv[j] = argv[j + count];
    }
    *argc -= count;
    argv[*argc] = NULL;
}

int main(int argc, char *argv[]) {
#ifndef _WIN32
    signal(SIGPIPE, SIG_IGN);
#endif

    // Respect NO_COLOR env var
    if (getenv("NO_COLOR") && getenv("NO_COLOR")[0]) {
        g_no_color = 1;
    }

    if (argc < 2) {
        print_usage();
        return 1;
    }

    // Parse global flags anywhere before command dispatch
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--json") == 0) {
            g_json_mode = 1;
            g_no_color = 1;
            remove_arg(&argc, argv, i, 1);
            i--;
        } else if (strcmp(argv[i], "--no-color") == 0) {
            g_no_color = 1;
            remove_arg(&argc, argv, i, 1);
            i--;
        } else if (strcmp(argv[i], "--quiet") == 0 || strcmp(argv[i], "-q") == 0) {
            g_quiet = 1;
            remove_arg(&argc, argv, i, 1);
            i--;
        } else if (strcmp(argv[i], "--profile") == 0 && i + 1 < argc) {
            if (cdrive_set_profile(argv[i + 1]) != 0) {
                print_error("Invalid --profile name. Use only letters, digits, '-' and '_'.");
                return 1;
            }
            remove_arg(&argc, argv, i, 2);
            i--;
        } else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            int p = atoi(argv[i + 1]);
            if (p <= 0 || p > 65535) {
                print_error("Invalid --port value. Must be 1-65535.");
                return 1;
            }
            g_oauth_port = p;
            remove_arg(&argc, argv, i, 2);
            i--;
        }
    }

    if (argc < 2) {
        print_usage();
        return 1;
    }

    // Shell completion doesn't need curl or config dir
    if (strcmp(argv[1], "completion") == 0) {
        if (argc < 3) {
            printf("Usage: %s completion <bash|zsh|fish>\n", argv[0]);
            return 1;
        }
        return cdrive_print_completion(argv[2]) == 0 ? 0 : 1;
    }

    // Help doesn't need curl or config dir
    if (strcmp(argv[1], "help") == 0 || strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0) {
        print_usage();
        return 0;
    }

    cdrive_apply_config_defaults();

    curl_global_init(CURL_GLOBAL_DEFAULT);

    if (setup_config_dir() != 0) {
        print_error("Failed to setup configuration directory");
        curl_global_cleanup();
        return 1;
    }

    int rc = 0;

    if (strcmp(argv[1], "auth") == 0) {
        if (argc < 3) {
            printf("Usage: %s auth <login|status|logout> [--no-browser]\n", argv[0]);
            rc = 1;
        } else if (strcmp(argv[2], "login") == 0) {
            if (!g_quiet) print_header("Google Drive Authentication");
            int headless = (argc > 3 && strcmp(argv[3], "--no-browser") == 0);
            if (cdrive_auth_login(headless) == 0) {
                if (!g_quiet) {
                    printf("\n");
                    print_success("Authentication complete.");
                    char user_name[256] = {0};
                    if (get_user_info(user_name, sizeof(user_name)) == 0) {
                        printf("%s[+]%s Logged in as %s%s%s on Google Drive.\n",
                               cdrive_color(COLOR_GREEN), cdrive_color(COLOR_RESET),
                               cdrive_color(COLOR_BOLD), user_name, cdrive_color(COLOR_RESET));
                    } else {
                        print_success("Logged in to Google Drive");
                    }
                }
            } else {
                print_error("Authentication failed. Please try again.");
                rc = 1;
            }
        } else if (strcmp(argv[2], "status") == 0) {
            if (cdrive_ensure_auth() == 0) {
                unsigned long hash = 5381;
                for (const char *p = g_tokens.access_token; *p; p++) {
                    hash = ((hash << 5) + hash) + (unsigned char)*p;
                }
                char fp[16];
                snprintf(fp, sizeof(fp), "%08lx", (unsigned long)(hash & 0xFFFFFFFFUL));
                if (g_json_mode) {
                    json_object *obj = json_object_new_object();
                    json_object_object_add(obj, "authenticated", json_object_new_boolean(1));
                    json_object_object_add(obj, "token_fingerprint", json_object_new_string(fp));
                    if (g_profile[0]) {
                        json_object_object_add(obj, "profile", json_object_new_string(g_profile));
                    }
                    printf("%s\n", json_object_to_json_string(obj));
                    json_object_put(obj);
                } else {
                    print_success("Authenticated and ready to use Google Drive");
                    if (g_profile[0]) printf("Profile:           %s\n", g_profile);
                    printf("Token fingerprint: %s\n", fp);
                }
            } else {
                if (g_json_mode) {
                    printf("{\"authenticated\":false}\n");
                } else {
                    print_error("Not authenticated. Run 'cdrive auth login' first.");
                }
                rc = 1;
            }
        } else if (strcmp(argv[2], "logout") == 0) {
            if (cdrive_auth_logout() != 0) {
                if (g_json_mode) {
                    printf("{\"status\":\"error\",\"message\":\"Failed to log out or remove tokens.\"}\n");
                } else {
                    print_error("Failed to log out or remove tokens.");
                }
                rc = 1;
            }
        } else {
            print_error("Unknown auth command");
            rc = 1;
        }
    } else if (strcmp(argv[1], "about") == 0 || strcmp(argv[1], "quota") == 0) {
        rc = cdrive_about() == 0 ? 0 : 1;
    } else if (strcmp(argv[1], "drives") == 0) {
        rc = cdrive_list_drives() == 0 ? 0 : 1;
    } else if (strcmp(argv[1], "config") == 0) {
        if (argc < 3 || strcmp(argv[2], "show") == 0) {
            rc = cdrive_config_show() == 0 ? 0 : 1;
        } else if (strcmp(argv[2], "get") == 0 && argc >= 4) {
            rc = cdrive_config_get(argv[3]) == 0 ? 0 : 1;
        } else if (strcmp(argv[2], "set") == 0 && argc >= 5) {
            rc = cdrive_config_set(argv[3], argv[4]) == 0 ? 0 : 1;
        } else {
            printf("Usage: %s config [show | get <key> | set <key> <value>]\n", argv[0]);
            rc = 1;
        }
    } else if (strcmp(argv[1], "revisions") == 0) {
        if (argc < 4) {
            printf("Usage: %s revisions list <ref>\n", argv[0]);
            printf("       %s revisions pull <ref> <rev_id> [output]\n", argv[0]);
            printf("       %s revisions rm <ref> <rev_id> [--yes]\n", argv[0]);
            rc = 1;
        } else if (strcmp(argv[2], "list") == 0) {
            rc = cdrive_revisions_list(argv[3]) == 0 ? 0 : 1;
        } else if (strcmp(argv[2], "pull") == 0 && argc >= 5) {
            rc = cdrive_revisions_pull(argv[3], argv[4], argc > 5 ? argv[5] : NULL) == 0 ? 0 : 1;
        } else if (strcmp(argv[2], "rm") == 0 && argc >= 5) {
            int yes = (argc > 5 && (strcmp(argv[5], "--yes") == 0 || strcmp(argv[5], "-y") == 0));
            rc = cdrive_revisions_rm(argv[3], argv[4], yes) == 0 ? 0 : 1;
        } else {
            print_error("Invalid revisions subcommand.");
            rc = 1;
        }
    } else if (strcmp(argv[1], "star") == 0) {
        if (argc < 3) { printf("Usage: %s star <ref>\n", argv[0]); rc = 1; }
        else rc = cdrive_set_starred(argv[2], 1) == 0 ? 0 : 1;
    } else if (strcmp(argv[1], "unstar") == 0) {
        if (argc < 3) { printf("Usage: %s unstar <ref>\n", argv[0]); rc = 1; }
        else rc = cdrive_set_starred(argv[2], 0) == 0 ? 0 : 1;
    } else if (strcmp(argv[1], "verify") == 0) {
        if (argc < 4) { printf("Usage: %s verify <local_file> <ref>\n", argv[0]); rc = 1; }
        else rc = cdrive_verify(argv[2], argv[3]) == 0 ? 0 : 1;
    } else if (strcmp(argv[1], "shortcut") == 0) {
        if (argc < 3) {
            printf("Usage: %s shortcut <target_ref> [--name <n>] [--to <folder>]\n", argv[0]);
            rc = 1;
        } else {
            const char *sname = NULL, *dest = NULL;
            for (int i = 3; i < argc; i++) {
                if (strcmp(argv[i], "--name") == 0 && i + 1 < argc) sname = argv[++i];
                else if (strcmp(argv[i], "--to") == 0 && i + 1 < argc) dest = argv[++i];
            }
            rc = cdrive_shortcut(argv[2], sname, dest) == 0 ? 0 : 1;
        }
    } else if (strcmp(argv[1], "info") == 0 || strcmp(argv[1], "stat") == 0) {
        if (argc < 3) {
            printf("Usage: %s %s <file_id|path:/...>\n", argv[0], argv[1]);
            rc = 1;
        } else {
            rc = cdrive_info(argv[2]) == 0 ? 0 : 1;
        }
    } else if (strcmp(argv[1], "mv") == 0) {
        if (argc < 4) {
            printf("Usage: %s mv <file_id|path:/...> [--name <new_name>] [--to <folder_id|path:/...>]\n", argv[0]);
            rc = 1;
        } else {
            const char *new_name = NULL;
            const char *new_parent = NULL;
            for (int i = 3; i < argc; i++) {
                if (strcmp(argv[i], "--name") == 0 && i + 1 < argc) new_name = argv[++i];
                else if (strcmp(argv[i], "--to") == 0 && i + 1 < argc) new_parent = argv[++i];
                else if (!new_name) new_name = argv[i];
            }
            rc = cdrive_mv(argv[2], new_name, new_parent) == 0 ? 0 : 1;
        }
    } else if (strcmp(argv[1], "cp") == 0) {
        if (argc < 3) {
            printf("Usage: %s cp <file_id|path:/...> [new_name] [--to <folder_id|path:/...>]\n", argv[0]);
            rc = 1;
        } else {
            const char *new_name = NULL;
            const char *dest = NULL;
            for (int i = 3; i < argc; i++) {
                if (strcmp(argv[i], "--to") == 0 && i + 1 < argc) dest = argv[++i];
                else if (strcmp(argv[i], "--name") == 0 && i + 1 < argc) new_name = argv[++i];
                else if (!new_name) new_name = argv[i];
            }
            rc = cdrive_cp(argv[2], new_name, dest) == 0 ? 0 : 1;
        }
    } else if (strcmp(argv[1], "rm") == 0) {
        if (argc < 3) {
            printf("Usage: %s rm <file_id|path:/...> [--permanent] [--yes]\n", argv[0]);
            rc = 1;
        } else {
            int permanent = 0, yes = 0;
            for (int i = 3; i < argc; i++) {
                if (strcmp(argv[i], "--permanent") == 0) permanent = 1;
                else if (strcmp(argv[i], "--yes") == 0 || strcmp(argv[i], "-y") == 0) yes = 1;
            }
            rc = cdrive_rm(argv[2], permanent, yes) == 0 ? 0 : 1;
        }
    } else if (strcmp(argv[1], "restore") == 0) {
        if (argc < 3) {
            printf("Usage: %s restore <file_id|path:/...>\n", argv[0]);
            rc = 1;
        } else {
            rc = cdrive_restore(argv[2]) == 0 ? 0 : 1;
        }
    } else if (strcmp(argv[1], "empty-trash") == 0) {
        int yes = 0;
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "--yes") == 0 || strcmp(argv[i], "-y") == 0) yes = 1;
        }
        rc = cdrive_empty_trash(yes) == 0 ? 0 : 1;
    } else if (strcmp(argv[1], "permissions") == 0) {
        if (argc < 4) {
            printf("Usage: %s permissions list <file_id|path:/...>\n", argv[0]);
            printf("       %s permissions revoke <file_id|path:/...> <permission_id>\n", argv[0]);
            rc = 1;
        } else if (strcmp(argv[2], "list") == 0) {
            rc = cdrive_permissions_list(argv[3]) == 0 ? 0 : 1;
        } else if (strcmp(argv[2], "revoke") == 0 && argc >= 5) {
            rc = cdrive_permissions_revoke(argv[3], argv[4]) == 0 ? 0 : 1;
        } else {
            print_error("Invalid permissions subcommand.");
            rc = 1;
        }
    } else if (strcmp(argv[1], "tree") == 0) {
        const char *folder = "root";
        int max_depth = 0;
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "--depth") == 0 && i + 1 < argc) max_depth = atoi(argv[++i]);
            else folder = argv[i];
        }
        rc = cdrive_tree(folder, max_depth) == 0 ? 0 : 1;
    } else if (strcmp(argv[1], "du") == 0) {
        const char *folder = (argc > 2) ? argv[2] : "root";
        rc = cdrive_du(folder) == 0 ? 0 : 1;
    } else if (strcmp(argv[1], "open") == 0) {
        if (argc < 3) {
            printf("Usage: %s open <file_id|path:/...>\n", argv[0]);
            rc = 1;
        } else {
            rc = cdrive_open(argv[2]) == 0 ? 0 : 1;
        }
    } else if (strcmp(argv[1], "cat") == 0) {
        if (argc < 3) {
            printf("Usage: %s cat <file_id|path:/...> [--format <ext>]\n", argv[0]);
            rc = 1;
        } else {
            const char *fmt = NULL;
            for (int i = 3; i < argc; i++) {
                if (strcmp(argv[i], "--format") == 0 && i + 1 < argc) fmt = argv[++i];
            }
            rc = cdrive_cat(argv[2], fmt) == 0 ? 0 : 1;
        }
    } else if (strcmp(argv[1], "upload") == 0) {
        int recursive = 0;
        int force_resumable = 0;
        int encrypt_upload = 0;
        const char *remote_name = NULL;
        const char *target_folder_arg = NULL;

        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "-r") == 0 || strcmp(argv[i], "--recursive") == 0) {
                recursive = 1;
                remove_arg(&argc, argv, i, 1);
                i--;
            } else if (strcmp(argv[i], "--resumable") == 0) {
                force_resumable = 1;
                remove_arg(&argc, argv, i, 1);
                i--;
            } else if (strcmp(argv[i], "--encrypt") == 0 || strcmp(argv[i], "-e") == 0) {
                encrypt_upload = 1;
                remove_arg(&argc, argv, i, 1);
                i--;
            } else if (strcmp(argv[i], "--name") == 0 && i + 1 < argc) {
                remote_name = argv[i + 1];
                remove_arg(&argc, argv, i, 2);
                i--;
            } else if (strcmp(argv[i], "--to") == 0 && i + 1 < argc) {
                target_folder_arg = argv[i + 1];
                remove_arg(&argc, argv, i, 2);
                i--;
            }
        }

        if (argc < 3) {
            printf("Usage: %s upload [-r] [--resumable] [--encrypt] [--to <folder>] <files... | -> [--name <name>]\n", argv[0]);
            rc = 1;
        } else {
            char passphrase[256] = {0};
            if (encrypt_upload) {
                if (cdrive_prompt_passphrase(passphrase, sizeof(passphrase), 1) != 0) {
                    print_error("Passphrase missing or did not match.");
                    curl_global_cleanup();
                    return 1;
                }
            }
            const char *target_folder_ref = target_folder_arg ? target_folder_arg : "root";
            int last_file_arg = argc - 1;
            if (!target_folder_arg && argc > 3) {
                if (strncmp(argv[argc - 1], "path:", 5) == 0 || access(argv[argc - 1], F_OK) != 0) {
                    target_folder_ref = argv[argc - 1];
                    last_file_arg = argc - 2;
                }
            }

            if (strcmp(argv[2], "-") == 0) {
                if (cdrive_ensure_auth() != 0) {
                    print_error("Not authenticated. Run 'cdrive auth login' first.");
                    rc = 1;
                } else {
                    char target_id[256];
                    if (cdrive_resolve_ref(target_folder_ref, target_id, sizeof(target_id), NULL) != 0) {
                        rc = 1;
                    } else {
                        rc = cdrive_upload_stdin(remote_name, target_id) == 0 ? 0 : 1;
                    }
                }
            } else {
                char target_id[256] = "root";
                if (strcmp(target_folder_ref, "root") != 0) {
                    if (cdrive_ensure_auth() != 0) {
                        print_error("Not authenticated. Run 'cdrive auth login' first.");
                        curl_global_cleanup();
                        return 1;
                    }
                    if (cdrive_resolve_ref(target_folder_ref, target_id, sizeof(target_id), NULL) != 0) {
                        curl_global_cleanup();
                        return 1;
                    }
                }

                char **expanded_files = NULL;
                int expanded_count = 0;

                for (int arg_idx = 2; arg_idx <= last_file_arg; arg_idx++) {
                    const char *source = argv[arg_idx];
                    struct stat st;
                    if (recursive && stat(source, &st) == 0 && S_ISDIR(st.st_mode)) {
                        if (cdrive_upload_recursive(source, target_id) != 0) rc = 1;
                        continue;
                    }
                    int has_wildcard = strchr(source, '*') || strchr(source, '?') || strchr(source, '[');
                    if (has_wildcard) {
                        char **glob_matches = NULL;
                        int glob_count = 0;
                        if (cdrive_glob(source, &glob_matches, &glob_count) == 0 && glob_count > 0) {
                            char **tmp = realloc(expanded_files, (size_t)(expanded_count + glob_count) * sizeof(char *));
                            if (!tmp) {
                                for (int m = 0; m < glob_count; m++) free(glob_matches[m]);
                                free(glob_matches);
                                rc = 1;
                                break;
                            }
                            expanded_files = tmp;
                            for (int m = 0; m < glob_count; m++) {
                                expanded_files[expanded_count++] = glob_matches[m];
                            }
                            free(glob_matches);
                        } else {
                            char warn_msg[MAX_PATH_SIZE + 64];
                            snprintf(warn_msg, sizeof(warn_msg), "No files match pattern: %s", source);
                            print_warning(warn_msg);
                        }
                    } else {
                        char **tmp = realloc(expanded_files, (size_t)(expanded_count + 1) * sizeof(char *));
                        if (!tmp) {
                            rc = 1;
                            break;
                        }
                        expanded_files = tmp;
                        expanded_files[expanded_count++] = strdup(source);
                    }
                }

                if (expanded_count == 0 && !recursive) {
                    print_error("No files found to upload.");
                    rc = 1;
                }

                int upload_failures = 0;
                for (int i = 0; i < expanded_count; i++) {
                    if (expanded_count > 1 && !g_json_mode && !g_quiet) {
                        printf("\n[%d/%d] Uploading: %s\n", i + 1, expanded_count, expanded_files[i]);
                    }
                    const char *upload_path = expanded_files[i];
                    char enc_tmp[MAX_PATH_SIZE + 32] = {0};
                    char enc_name[MAX_PATH_SIZE + 32] = {0};
                    if (encrypt_upload) {
                        const char *b = strrchr(expanded_files[i], '/');
                        const char *bb = strrchr(expanded_files[i], '\\');
                        const char *base = b && bb ? (b > bb ? b + 1 : bb + 1) : (b ? b + 1 : (bb ? bb + 1 : expanded_files[i]));
                        snprintf(enc_name, sizeof(enc_name), "%s.cdrv", (remote_name && expanded_count == 1) ? remote_name : base);
                        snprintf(enc_tmp, sizeof(enc_tmp), "%s.cdrv.tmp", expanded_files[i]);
                        if (cdrive_encrypt_file(expanded_files[i], enc_tmp, passphrase) != 0) {
                            fprintf(stderr, "encryption failed: %s\n", expanded_files[i]);
                            upload_failures++;
                            free(expanded_files[i]);
                            continue;
                        }
                        upload_path = enc_tmp;
                    }
                    struct stat st;
                    int use_resumable = encrypt_upload || force_resumable ||
                        (stat(upload_path, &st) == 0 && (long long)st.st_size >= RESUMABLE_UPLOAD_THRESHOLD);
                    int u_rc = use_resumable ?
                        cdrive_upload_resumable(upload_path, target_id, encrypt_upload ? enc_name : remote_name) :
                        cdrive_upload(upload_path, target_id);
                    if (encrypt_upload && enc_tmp[0]) unlink(enc_tmp);
                    if (u_rc != 0) {
                        fprintf(stderr, "upload failed: %s\n", expanded_files[i]);
                        upload_failures++;
                    }
                    free(expanded_files[i]);
                }
                cdrive_secure_zero(passphrase, sizeof(passphrase));
                free(expanded_files);
                if (upload_failures > 0) {
                    fprintf(stderr, "%d upload(s) failed\n", upload_failures);
                    rc = 1;
                }
            }
        }
    } else if (strcmp(argv[1], "list") == 0 || strcmp(argv[1], "ls") == 0) {
        const char *folder_ref = "root";
        int long_fmt = 0, shared_with_me = 0, trashed = 0, starred = 0, reverse = 0, limit = 0;
        const char *drive_id = NULL;
        const char *sort_by = NULL;
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "-l") == 0 || strcmp(argv[i], "--long") == 0) long_fmt = 1;
            else if (strcmp(argv[i], "--shared-with-me") == 0) shared_with_me = 1;
            else if (strcmp(argv[i], "--trashed") == 0) trashed = 1;
            else if (strcmp(argv[i], "--starred") == 0) starred = 1;
            else if (strcmp(argv[i], "--reverse") == 0 || strcmp(argv[i], "-R") == 0) reverse = 1;
            else if (strcmp(argv[i], "--drive") == 0 && i + 1 < argc) drive_id = argv[++i];
            else if (strcmp(argv[i], "--sort") == 0 && i + 1 < argc) sort_by = argv[++i];
            else if (strcmp(argv[i], "--limit") == 0 && i + 1 < argc) limit = atoi(argv[++i]);
            else folder_ref = argv[i];
        }
        if (!g_json_mode && !g_quiet) {
            printf("%s[>]%s Listing files in: %s\n",
                   cdrive_color(COLOR_BLUE), cdrive_color(COLOR_RESET),
                   starred ? "starred" : (shared_with_me ? "shared-with-me" : (trashed && strcmp(folder_ref, "root") == 0 ? "trash" : folder_ref)));
        }
        rc = cdrive_list_files_full(folder_ref, long_fmt, shared_with_me, trashed, starred, drive_id, sort_by, reverse, limit) == 0 ? 0 : 1;
    } else if (strcmp(argv[1], "mkdir") == 0) {
        if (argc < 3) {
            printf("Usage: %s mkdir <folder_name> [parent_folder_id|path:/...]\n", argv[0]);
            rc = 1;
        } else {
            const char *folder_name = argv[2];
            const char *parent_ref = (argc > 3) ? argv[3] : "root";
            char parent_id[256] = "root";
            if (strcmp(parent_ref, "root") != 0) {
                if (cdrive_ensure_auth() != 0 || cdrive_resolve_ref(parent_ref, parent_id, sizeof(parent_id), NULL) != 0) {
                    curl_global_cleanup();
                    return 1;
                }
            }
            if (!g_json_mode && !g_quiet) {
                printf("%s[>]%s Creating folder '%s'...\n",
                       cdrive_color(COLOR_BLUE), cdrive_color(COLOR_RESET), folder_name);
            }
            if (cdrive_create_folder(folder_name, parent_id) != 0) {
                print_error("Failed to create folder.");
                rc = 1;
            }
        }
    } else if (strcmp(argv[1], "search") == 0) {
        const char *query = NULL;
        const char *type_filter = NULL;
        const char *in_folder = NULL;
        const char *drive_id = NULL;
        int trashed = 0, shared_with_me = 0;

        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "--type") == 0 && i + 1 < argc) type_filter = argv[++i];
            else if (strcmp(argv[i], "--in") == 0 && i + 1 < argc) in_folder = argv[++i];
            else if (strcmp(argv[i], "--drive") == 0 && i + 1 < argc) drive_id = argv[++i];
            else if (strcmp(argv[i], "--trashed") == 0) trashed = 1;
            else if (strcmp(argv[i], "--shared-with-me") == 0) shared_with_me = 1;
            else if (!query) query = argv[i];
        }

        if (!query && !type_filter && !in_folder && !trashed && !shared_with_me && !drive_id) {
            printf("Usage: %s search [query] [--type <t>] [--in <folder>] [--trashed] [--shared-with-me] [--drive <id>]\n", argv[0]);
            rc = 1;
        } else {
            rc = cdrive_search_ex(query, type_filter, in_folder, trashed, shared_with_me, drive_id) == 0 ? 0 : 1;
        }
    } else if (strcmp(argv[1], "share") == 0) {
        if (argc < 4) {
            printf("Usage: %s share <file_id|path:/...> (--email <email> | --anyone) [--role reader|writer|commenter]\n", argv[0]);
            rc = 1;
        } else {
            const char *file_ref = argv[2];
            const char *email = NULL;
            const char *role = "reader";
            int anyone = 0;
            for (int i = 3; i < argc; i++) {
                if (strcmp(argv[i], "--email") == 0 && i + 1 < argc) email = argv[++i];
                else if (strcmp(argv[i], "--role") == 0 && i + 1 < argc) role = argv[++i];
                else if (strcmp(argv[i], "--anyone") == 0) anyone = 1;
            }
            rc = cdrive_share_ex(file_ref, email, role, anyone) == 0 ? 0 : 1;
        }
    } else if (strcmp(argv[1], "pull") == 0) {
        if (cdrive_ensure_auth() != 0) {
            print_error("Not authenticated. Run 'cdrive auth login' first.");
            rc = 1;
        } else {
            int recursive = 0;
            int decrypt_pull = 0;
            const char *export_fmt = NULL;
            for (int i = 2; i < argc; i++) {
                if (strcmp(argv[i], "-r") == 0 || strcmp(argv[i], "--recursive") == 0) {
                    recursive = 1;
                    remove_arg(&argc, argv, i, 1);
                    i--;
                } else if (strcmp(argv[i], "--decrypt") == 0 || strcmp(argv[i], "-d") == 0) {
                    decrypt_pull = 1;
                    remove_arg(&argc, argv, i, 1);
                    i--;
                } else if (strcmp(argv[i], "--format") == 0 && i + 1 < argc) {
                    export_fmt = argv[i + 1];
                    remove_arg(&argc, argv, i, 2);
                    i--;
                }
            }

            if (argc > 2) {
                const char *ref = argv[2];
                const char *out_name = (argc > 3) ? argv[3] : NULL;
                if (recursive) {
                    char folder_id[256];
                    if (cdrive_resolve_ref(ref, folder_id, sizeof(folder_id), NULL) != 0) {
                        rc = 1;
                    } else {
                        rc = cdrive_pull_recursive(folder_id, out_name ? out_name : ".", export_fmt) == 0 ? 0 : 1;
                    }
                } else if (decrypt_pull) {
                    char passphrase[256] = {0};
                    if (cdrive_prompt_passphrase(passphrase, sizeof(passphrase), 0) != 0) {
                        print_error("Passphrase is required.");
                        rc = 1;
                    } else {
                        char enc_tmp[MAX_PATH_SIZE] = "cdrive_decrypt_download.tmp";
                        if (cdrive_download_with_export(ref, enc_tmp, NULL) != 0) {
                            cdrive_secure_zero(passphrase, sizeof(passphrase));
                            rc = 1;
                        } else {
                            char final_out[MAX_PATH_SIZE];
                            if (out_name && out_name[0]) {
                                snprintf(final_out, sizeof(final_out), "%s", out_name);
                            } else {
                                snprintf(final_out, sizeof(final_out), "decrypted_file");
                                char fid[256];
                                if (cdrive_resolve_ref(ref, fid, sizeof(fid), NULL) == 0) {
                                    json_object *meta = NULL;
                                    if (cdrive_api_get_file_meta(fid, "name", &meta) == 0) {
                                        json_object *n_o = NULL;
                                        if (json_object_object_get_ex(meta, "name", &n_o) && json_object_get_string(n_o)) {
                                            snprintf(final_out, sizeof(final_out), "%s", json_object_get_string(n_o));
                                            size_t fl = strlen(final_out);
                                            if (fl > 5 && strcmp(final_out + fl - 5, ".cdrv") == 0) {
                                                final_out[fl - 5] = '\0';
                                            }
                                        }
                                        json_object_put(meta);
                                    }
                                }
                            }
                            if (cdrive_decrypt_file(enc_tmp, final_out, passphrase) != 0) {
                                print_error("Decryption failed (wrong passphrase or tampered/corrupt file).");
                                rc = 1;
                            } else if (g_json_mode) {
                                json_object *o = json_object_new_object();
                                json_object_object_add(o, "status", json_object_new_string("success"));
                                json_object_object_add(o, "decrypted", json_object_new_boolean(1));
                                json_object_object_add(o, "saved_as", json_object_new_string(final_out));
                                printf("%s\n", json_object_to_json_string(o));
                                json_object_put(o);
                            } else if (!g_quiet) {
                                print_success("Decrypted successfully!");
                                printf("  Saved as: %s\n", final_out);
                            }
                            unlink(enc_tmp);
                            cdrive_secure_zero(passphrase, sizeof(passphrase));
                        }
                    }
                } else {
                    rc = cdrive_download_with_export(ref, out_name, export_fmt) == 0 ? 0 : 1;
                }
            } else {
                rc = cdrive_pull_interactive() == 0 ? 0 : 1;
            }
        }
    } else if (strcmp(argv[1], "sync") == 0) {
        int dry_run = 0, do_delete = 0, yes = 0, watch_secs = 0;
        const char *export_fmt = NULL;
        const char *excludes[64];
        int exclude_count = 0;
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "--dry-run") == 0) {
                dry_run = 1;
                remove_arg(&argc, argv, i, 1);
                i--;
            } else if (strcmp(argv[i], "--delete") == 0) {
                do_delete = 1;
                remove_arg(&argc, argv, i, 1);
                i--;
            } else if (strcmp(argv[i], "--yes") == 0 || strcmp(argv[i], "-y") == 0) {
                yes = 1;
                remove_arg(&argc, argv, i, 1);
                i--;
            } else if (strcmp(argv[i], "--format") == 0 && i + 1 < argc) {
                export_fmt = argv[i + 1];
                remove_arg(&argc, argv, i, 2);
                i--;
            } else if (strcmp(argv[i], "--exclude") == 0 && i + 1 < argc) {
                if (exclude_count < 64) excludes[exclude_count++] = argv[i + 1];
                remove_arg(&argc, argv, i, 2);
                i--;
            } else if (strcmp(argv[i], "--watch") == 0) {
                if (i + 1 < argc && argv[i + 1][0] >= '0' && argv[i + 1][0] <= '9') {
                    watch_secs = atoi(argv[i + 1]);
                    if (watch_secs <= 0) watch_secs = 30;
                    remove_arg(&argc, argv, i, 2);
                } else {
                    watch_secs = 30;
                    remove_arg(&argc, argv, i, 1);
                }
                i--;
            }
        }
        if (argc < 5) {
            printf("Usage: %s sync push <local_dir> <remote_folder> [--dry-run] [--delete] [--yes] [--exclude <glob>] [--watch [secs]]\n", argv[0]);
            printf("       %s sync pull <remote_folder> <local_dir> [--dry-run] [--delete] [--yes] [--format <ext>] [--exclude <glob>] [--watch [secs]]\n", argv[0]);
            rc = 1;
        } else if (strcmp(argv[2], "push") == 0) {
            rc = cdrive_sync_push_ex(argv[3], argv[4], dry_run, do_delete, yes, excludes, exclude_count, watch_secs) == 0 ? 0 : 1;
        } else if (strcmp(argv[2], "pull") == 0) {
            rc = cdrive_sync_pull_ex(argv[3], argv[4], dry_run, do_delete, yes, export_fmt, excludes, exclude_count, watch_secs) == 0 ? 0 : 1;
        } else {
            print_error("Unknown sync direction. Use 'push' or 'pull'.");
            rc = 1;
        }
    } else if (strcmp(argv[1], "version") == 0 || strcmp(argv[1], "--version") == 0 || strcmp(argv[1], "-v") == 0) {
        print_version_with_update_check();
    } else if (strcmp(argv[1], "update") == 0) {
        if (argc < 3) {
            printf("Usage: %s update <--auto|--compile|--check>\n", argv[0]);
            rc = 1;
        } else if (strcmp(argv[2], "--check") == 0) {
            UpdateInfo update_info = {0};
            int update_result = force_check_for_updates(&update_info);
            if (update_result == 0) {
                if (update_info.is_newer) {
                    print_success("Update available!");
                    printf("  Version: %s (%s)\n", update_info.version, update_info.release_date);
                } else {
                    print_success("You're running the latest version!");
                }
            } else if (update_result == -2) {
                print_warning("GitHub API rate limit exceeded. Try again later.");
            } else if (update_result == -3) {
                print_error("Repository not found or releases not available.");
            } else if (update_result == -4) {
                print_info("Latest release is a pre-release. No new stable updates available.");
            } else {
                print_warning("Could not check for updates.");
            }
        } else if (strcmp(argv[2], "--auto") == 0) {
            UpdateInfo update_info = {0};
            if (force_check_for_updates(&update_info) == 0) {
                if (update_info.is_newer) {
                    int ir = download_and_install_update(&update_info, 1);
                    if (ir == 0) print_success("Update completed successfully!");
                    else if (ir == 1) print_warning("Update downloaded; manual installation required.");
                    else { print_error("Update failed"); rc = 1; }
                } else {
                    print_success("You're already running the latest version!");
                }
            } else {
                print_error("Failed to check for updates");
                rc = 1;
            }
        } else if (strcmp(argv[2], "--compile") == 0) {
            UpdateInfo update_info = {0};
            if (force_check_for_updates(&update_info) == 0) {
                if (update_info.is_newer) {
                    printf("Update available: %s -> %s\n", CDRIVE_VERSION, update_info.version);
                    printf("1. git clone %s.git\n", GITHUB_REPO_HTML_URL);
                    printf("2. cd CDrive && git checkout %s\n", update_info.tag_name);
                    printf("3. make clean && make && sudo make install\n");
                    printf("Source archive: %s/archive/refs/tags/%s.tar.gz\n", GITHUB_REPO_HTML_URL, update_info.tag_name);
                } else {
                    print_success("You're already running the latest version!");
                }
            } else {
                print_error("Failed to check for updates");
                rc = 1;
            }
        } else {
            print_error("Unknown update option");
            rc = 1;
        }
    } else {
        print_error("Unknown command");
        fprintf(stderr, "Run 'cdrive --help' for usage.\n");
        rc = 1;
    }

    curl_global_cleanup();
    return rc;
}

void print_usage(void) {
    printf("\n%scdrive%s v%s - Lightweight Google Drive CLI\n\n",
           cdrive_color(COLOR_BOLD_GREEN), cdrive_color(COLOR_RESET), CDRIVE_VERSION);

    printf("%sUSAGE%s\n  cdrive [global flags] <command> [arguments]\n\n",
           cdrive_color(COLOR_BOLD), cdrive_color(COLOR_RESET));

    printf("%sGLOBAL FLAGS%s\n", cdrive_color(COLOR_BOLD), cdrive_color(COLOR_RESET));
    printf("  --json            Machine-readable JSON output\n");
    printf("  --no-color        Disable ANSI colors (also respects NO_COLOR)\n");
    printf("  -q, --quiet       Suppress informational messages\n");
    printf("  --profile <name>  Use named credential/token profile\n");
    printf("  --port <port>     OAuth callback port (default: 8080)\n\n");

    printf("%sCOMMANDS%s\n", cdrive_color(COLOR_BOLD), cdrive_color(COLOR_RESET));
    printf("  auth              login [--no-browser] | status | logout\n");
    printf("  about, quota      Show user info and storage quota\n");
    printf("  drives            List Shared Drives with IDs\n");
    printf("  config            show | get <key> | set <key> <value>\n");
    printf("  list, ls          List files [folder] [-l] [--sort name|size|date] [--reverse] [--limit N]\n");
    printf("                    [--starred] [--shared-with-me] [--trashed] [--drive <id>]\n");
    printf("  tree              Print folder tree [folder] [--depth N]\n");
    printf("  du                Calculate recursive folder usage [folder]\n");
    printf("  open              Open file or folder in default browser <ref>\n");
    printf("  info, stat        Show detailed file metadata\n");
    printf("  mkdir             Create a folder <name> [parent]\n");
    printf("  mv                Rename or move <ref> [--name <n>] [--to <folder>]\n");
    printf("  cp                Copy <ref> [new_name] [--to <folder>]\n");
    printf("  rm                Trash <ref> (or --permanent [--yes])\n");
    printf("  restore           Restore trashed <ref>\n");
    printf("  empty-trash       Permanently delete all trashed files [--yes]\n");
    printf("  upload            Upload files/globs, -r dirs, or stdin (-) [--resumable] [--encrypt] [--to <folder>]\n");
    printf("  pull              Download/export/recurse [-r] [--format <ext>] [--decrypt], or interactive TUI\n");
    printf("  cat               Stream file/export contents to stdout [--format <ext>]\n");
    printf("  sync              One-way sync: push|pull <src> <dst> [--dry-run] [--delete] [--yes]\n");
    printf("  search            Search [query] [--type <t>] [--in <folder>] [--trashed] [--shared-with-me] [--drive <id>]\n");
    printf("  share             Share <ref> (--email <e> | --anyone) [--role <r>]\n");
    printf("  permissions       list <ref> | revoke <ref> <perm_id>\n");
    printf("  revisions         list <ref> | pull <ref> <rev_id> [out] | rm <ref> <rev_id> [--yes]\n");
    printf("  star, unstar      Toggle starred flag on <ref>\n");
    printf("  verify            Verify local file MD5 against Drive: <local_file> <ref>\n");
    printf("  shortcut          Create Drive shortcut: <target_ref> [--name <n>] [--to <folder>]\n");
    printf("  completion        Generate shell completions (bash|zsh|fish)\n");
    printf("  version           Show version and check for updates\n");
    printf("  update            --auto | --compile | --check\n");
    printf("  help              Show this help message\n\n");

    printf("%sADDRESSING%s\n  Pass raw Drive IDs or opt-in paths like %spath:/Docs/report.pdf%s\n\n",
           cdrive_color(COLOR_BOLD), cdrive_color(COLOR_RESET),
           cdrive_color(COLOR_CYAN), cdrive_color(COLOR_RESET));

    printf("%sSOURCE%s\n  %s%s%s\n\n",
           cdrive_color(COLOR_BOLD), cdrive_color(COLOR_RESET),
           cdrive_color(COLOR_BLUE), GITHUB_REPO_HTML_URL, cdrive_color(COLOR_RESET));
}
