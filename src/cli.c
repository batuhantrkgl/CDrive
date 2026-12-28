#define _GNU_SOURCE
#include "cdrive.h"

const char *cdrive_color(const char *code) {
    if (g_no_color || !code) return "";
    return code;
}

int cdrive_confirm(const char *prompt, int assume_yes) {
    if (assume_yes) return 1;
#ifdef _WIN32
    if (!_isatty(_fileno(stdin))) {
        print_error("Refusing destructive operation on non-interactive stdin without --yes.");
        return 0;
    }
#else
    if (!isatty(STDIN_FILENO)) {
        print_error("Refusing destructive operation on non-interactive stdin without --yes.");
        return 0;
    }
#endif
    fprintf(stderr, "%s [y/N]: ", prompt);
    fflush(stderr);
    char buf[32];
    if (!fgets(buf, sizeof(buf), stdin)) return 0;
    return (buf[0] == 'y' || buf[0] == 'Y');
}

int cdrive_print_completion(const char *shell) {
    if (!shell) return -1;

    if (strcmp(shell, "bash") == 0) {
        printf(
            "_cdrive_completions() {\n"
            "  local cur=\"${COMP_WORDS[COMP_CWORD]}\"\n"
            "  local prev=\"${COMP_WORDS[COMP_CWORD-1]}\"\n"
            "  local cmds=\"auth list ls mkdir upload pull search share permissions info stat mv cp rm restore empty-trash about quota drives revisions star unstar verify shortcut config tree du open cat sync version update completion help\"\n"
            "  local gflags=\"--json --no-color --quiet --profile --port\"\n"
            "  if [[ ${COMP_CWORD} -eq 1 ]]; then\n"
            "    COMPREPLY=( $(compgen -W \"${cmds} ${gflags}\" -- \"${cur}\") )\n"
            "    return 0\n"
            "  fi\n"
            "  case \"${prev}\" in\n"
            "    revisions) COMPREPLY=( $(compgen -W \"list pull rm\" -- \"${cur}\") ) ;;\n"
            "    config) COMPREPLY=( $(compgen -W \"show get set\" -- \"${cur}\") ) ;;\n"
            "    auth) COMPREPLY=( $(compgen -W \"login status logout\" -- \"${cur}\") ) ;;\n"
            "    permissions) COMPREPLY=( $(compgen -W \"list revoke\" -- \"${cur}\") ) ;;\n"
            "    update) COMPREPLY=( $(compgen -W \"--auto --compile --check\" -- \"${cur}\") ) ;;\n"
            "    completion) COMPREPLY=( $(compgen -W \"bash zsh fish\" -- \"${cur}\") ) ;;\n"
            "    --sort) COMPREPLY=( $(compgen -W \"name size date\" -- \"${cur}\") ) ;;\n"
            "    --role) COMPREPLY=( $(compgen -W \"reader writer commenter owner organizer fileOrganizer\" -- \"${cur}\") ) ;;\n"
            "    --type) COMPREPLY=( $(compgen -W \"folder file doc sheet slide pdf image video audio\" -- \"${cur}\") ) ;;\n"
            "    --format) COMPREPLY=( $(compgen -W \"pdf docx txt html md odt xlsx csv tsv ods pptx odp png svg jpg json\" -- \"${cur}\") ) ;;\n"
            "    *) COMPREPLY=( $(compgen -f -- \"${cur}\") ) ;;\n"
            "  esac\n"
            "}\n"
            "complete -F _cdrive_completions cdrive\n"
        );
        return 0;
    }

    if (strcmp(shell, "zsh") == 0) {
        printf(
            "#compdef cdrive\n"
            "_cdrive() {\n"
            "  local -a commands\n"
            "  commands=(\n"
            "    'auth:Manage authentication'\n"
            "    'list:List files and folders'\n"
            "    'mkdir:Create a folder'\n"
            "    'upload:Upload files or directories'\n"
            "    'pull:Download files, folders, or export Workspace docs'\n"
            "    'search:Search files with optional filters'\n"
            "    'share:Share a file with a user or anyone'\n"
            "    'permissions:List or revoke file permissions'\n"
            "    'info:Show detailed file metadata'\n"
            "    'stat:Alias for info'\n"
            "    'mv:Rename or move a file'\n"
            "    'cp:Copy a file'\n"
            "    'rm:Trash or permanently delete a file'\n"
            "    'restore:Restore a trashed file'\n"
            "    'empty-trash:Permanently delete all trashed files'\n"
            "    'about:Show account info and storage quota'\n"
            "    'quota:Alias for about'\n"
            "    'drives:List Shared Drives'\n"
            "    'revisions:List, download, or delete file revisions'\n"
            "    'star:Star a file or folder'\n"
            "    'unstar:Unstar a file or folder'\n"
            "    'verify:Verify local file MD5 against Drive'\n"
            "    'shortcut:Create a Drive shortcut'\n"
            "    'config:Show, get, or set defaults'\n"
            "    'tree:Print folder tree'\n"
            "    'du:Calculate folder disk usage'\n"
            "    'open:Open file or folder in browser'\n"
            "    'cat:Stream file contents to stdout'\n"
            "    'sync:One-way sync push or pull'\n"
            "    'version:Show version and update info'\n"
            "    'update:Check or install updates'\n"
            "    'completion:Generate shell completion script'\n"
            "    'help:Show help'\n"
            "  )\n"
            "  _arguments -C \\\n"
            "    '--json[Machine-readable JSON output]' \\\n"
            "    '--no-color[Disable ANSI colors]' \\\n"
            "    '(-q --quiet)'{-q,--quiet}'[Suppress informational output]' \\\n"
            "    '--profile[Use named auth profile]:profile:' \\\n"
            "    '--port[OAuth callback port]:port:' \\\n"
            "    '1:command:->cmd' '*::args:->args'\n"
            "  case $state in\n"
            "    cmd) _describe 'command' commands ;;\n"
            "    args)\n"
            "      case $words[1] in\n"
            "        auth) _values 'subcommand' login status logout ;;\n"
            "        permissions) _values 'subcommand' list revoke ;;\n"
            "        update) _values 'option' --auto --compile --check ;;\n"
            "        completion) _values 'shell' bash zsh fish ;;\n"
            "        sync) _values 'direction' push pull ;;\n"
            "        *) _files ;;\n"
            "      esac ;;\n"
            "  esac\n"
            "}\n"
            "_cdrive \"$@\"\n"
        );
        return 0;
    }

    if (strcmp(shell, "fish") == 0) {
        printf(
            "complete -c cdrive -f\n"
            "complete -c cdrive -l json -d 'JSON output'\n"
            "complete -c cdrive -l no-color -d 'Disable colors'\n"
            "complete -c cdrive -s q -l quiet -d 'Quiet mode'\n"
            "complete -c cdrive -l profile -r -d 'Auth profile name'\n"
            "complete -c cdrive -l port -r -d 'OAuth callback port'\n"
            "set -l cmds auth list ls mkdir upload pull search share permissions info stat mv cp rm restore empty-trash about quota drives revisions star unstar verify shortcut config tree du open cat sync version update completion help\n"
            "complete -c cdrive -n \"not __fish_seen_subcommand_from $cmds\" -a \"$cmds\"\n"
            "complete -c cdrive -n \"__fish_seen_subcommand_from auth\" -a \"login status logout\"\n"
            "complete -c cdrive -n \"__fish_seen_subcommand_from permissions\" -a \"list revoke\"\n"
            "complete -c cdrive -n \"__fish_seen_subcommand_from sync\" -a \"push pull\"\n"
            "complete -c cdrive -n \"__fish_seen_subcommand_from update\" -l auto -l compile -l check\n"
            "complete -c cdrive -n \"__fish_seen_subcommand_from completion\" -a \"bash zsh fish\"\n"
        );
        return 0;
    }

    print_error("Unsupported shell. Use: bash, zsh, or fish");
    return -1;
}
