#include "../../drivers/display.h"
#include <stdbool.h>
#include <stdint.h>
#include "../../libs/util/io.h"
#include "../../libs/util/stdtypes.h"
#include "../../libs/util/utils.h"
#include "../../libs/util/log.h"
#include "../../libs/gfs/gfs.h"
#include "shell.h"
#include "../programs.h"

// programs
#include "misc/reactor.h"
#include "util/fetch.h"
#include "util/director.h"
#include "util/file/editor.h"
static Program fetch = {
    .init = fetch_init,
    .input = pr_empty_input,
    .update = pr_empty_update,
};
static Program director = {
    .init = director_init,
    .input = director_input,
    .update = director_update,
};
static Program editor = {
    .init = editor_init,
    .input = editor_input,
    .update = editor_update,
};
static Program reactor = {
    .init = reactor_init,
    .input = reactor_input,
    .update = reactor_update,
};
bool vis = true;
String buf;
char one_char[2] = {0, 0};
int cursorpo=0;
int promptposx=0;
int promptposy=0;
int longest=0;
String current_path;

void draw_prompt(){
    print("\n[/", "", 0x0E, 0x0F);
    print_string(&current_path, 0x0E);
    print(" ]> ", "", 0x0E, 0x0F);
    promptposx = get_cursor_x();
    promptposy = get_cursor_y();
}

bool shell_init(ProgramArgs args) {
    log_str("[shell] starting shell\n");
    vis = true;

    if (!string_init(&buf, 256))
        return false;
    if (!string_init(&current_path, 1024))
        return false;
    if (vis) {
        log_str("[shell] starting visual systems\n");
        clear(0x07);
        draw_prompt();

        promptposx = get_cursor_x();
        promptposy = get_cursor_y();
    }

    return true;
}

static void shell_set_path(const char *p) {
    string_clear(&current_path);
    while (*p)
        string_append_char(&current_path, *p++);
}

static void shell_resolve_path(char *out, size_t cap, const char *arg) {
    char scratch[1600];
    size_t si = 0;

    if (arg[0] != '/') {
        const char *cp = current_path.data;
        while (*cp && si + 1 < sizeof(scratch)) scratch[si++] = *cp++;
        if (si > 0 && si + 1 < sizeof(scratch)) scratch[si++] = '/';
    }
    const char *ap = arg;
    while (*ap && si + 1 < sizeof(scratch)) scratch[si++] = *ap++;
    scratch[si] = '\0';

    const char *stack[32];
    size_t stack_n = 0;

    char *p = scratch;
    while (*p) {
        char *slash = p;
        while (*slash && *slash != '/') slash++;
        size_t len = (size_t)(slash - p);
        int is_slash = (*slash == '/');

        *slash = '\0';

        if (len == 0 || (len == 1 && p[0] == '.')) {
            // skip
        } else if (len == 2 && p[0] == '.' && p[1] == '.') {
            if (stack_n > 0) stack_n--;
        } else {
            if (stack_n < 32) stack[stack_n++] = p;
        }

        if (is_slash) p = slash + 1;
        else break;
    }

    size_t oi = 0;
    for (size_t i = 0; i < stack_n; i++) {
        const char *c = stack[i];
        while (*c && oi + 1 < cap) out[oi++] = *c++;
        if (i < stack_n - 1 && oi + 1 < cap) out[oi++] = '/';
    }
    out[oi] = '\0';
}

static void shell_cmd_ls(int argc, char **argv) {
    char path[1024];
    shell_resolve_path(path, sizeof(path), argc >= 2 ? argv[1] : "");

    GFSDirectoryEntry entries[32];
    size_t count = 0;

    if (!gfs_list_dir(path, entries, 32, &count)) {
        print("\n", "ls: cannot list", 0x0F, 0x04);
        return;
    }

    print("\n", "", 0x0F, 0x0F);
    if (count == 0) {
        print("", "(empty)", 0x08, 0x0F);
        return;
    }

    for (size_t i = 0; i < count; i++) {
        if (entries[i].is_directory)
            print("", entries[i].name, 0x0B, 0x0B);
        else
            print("", entries[i].name, 0x0F, 0x0F);
        print("", "  ", 0x0F, 0x0F);
    }
}

static void shell_cmd_mkdir(int argc, char **argv) {
    if (argc < 2) {
        print("\n", "mkdir: missing operand", 0x0F, 0x04);
        return;
    }
    char path[1024];
    shell_resolve_path(path, sizeof(path), argv[1]);
    if (path[0] == '\0') {
        print("\n", "mkdir: cannot create root", 0x0F, 0x04);
        return;
    }
    if (!gfs_create(path, true)) {
        print("\n", "mkdir: failed (missing parent, exists, or fs error)", 0x0F, 0x04);
        return;
    }
    print("\n", "created /", 0x0A, 0x0F);
    print("", path, 0x0A, 0x0F);
}

static void shell_cmd_touch(int argc, char **argv) {
    if (argc < 2) {
        print("\n", "touch: missing operand", 0x0F, 0x04);
        return;
    }
    char path[1024];
    shell_resolve_path(path, sizeof(path), argv[1]);
    if (path[0] == '\0') {
        print("\n", "touch: cannot create at root", 0x0F, 0x04);
        return;
    }
    if (!gfs_create(path, false)) {
        print("\n", "touch: failed", 0x0F, 0x04);
        return;
    }
    print("\n", "created /", 0x0A, 0x0F);
    print("", path, 0x0A, 0x0F);
}
static void shell_cmd_cat(int argc, char **argv) {
    if (argc < 2) {
        print("\n", "cat: missing operand", 0x0F, 0x04);
        return;
    }
    char path[1024];
    shell_resolve_path(path, sizeof(path), argv[1]);
    if (path[0] == '\0') {
        print("\n", "cat: cannot read root", 0x0F, 0x04);
        return;
    }
    char rebuffer[4096];
    size_t bytes_read = 0;
    memset(rebuffer, 0, sizeof(rebuffer));
    if (!gfs_readfile(path, rebuffer, sizeof(rebuffer) - 1, &bytes_read)) {
        print("\ncat: ", "file read failed\n", 0x0C, 0x0F);
        return;
    }   
    print("\n", rebuffer, 0x0A, 0x0F);
    print("", "\n", 0x0F, 0x0F);
    //print("", path, 0x0A, 0x0F);
}
static void shell_cmd_cd(int argc, char **argv) {
    if (argc < 2) {
        shell_set_path("");
        return;
    }
    char path[1024];
    shell_resolve_path(path, sizeof(path), argv[1]);
    if (path[0] == '\0') {
        shell_set_path("");
        return;
    }
    GFSDirectoryEntry e;
    if (!gfs_find(path, &e)) {
        print("\n", "cd: no such entry", 0x0F, 0x04);
        return;
    }
    if (!e.is_directory) {
        print("\n", "cd: not a directory", 0x0F, 0x04);
        return;
    }
    shell_set_path(path);
}
// very bare bones function that works basically only on emulators
void shutdown(void)
{
    outw(0x604, 0x2000);
    cli();
    for (;;) {
        hlt();
    }
}
void shell_execute() {
    char *argv[MAX_ARGS];
    int argc = 0;
    char *input = buf.data;
    size_t len = string_length(&buf);
    size_t i = 0;
    while (i < len && argc < MAX_ARGS) {
        while (i < len && input[i] == ' ')
            i++;
        if (i >= len)
            break;
        argv[argc++] = &input[i];
        while (i < len && input[i] != ' ')
            i++;
        if (i < len)
            input[i++] = '\0';
    }

    if (argc == 0)
        goto cleanup;

    ProgramArgs args = { .argc = argc };
    for (int j = 0; j < argc; j++)
        args.argv[j] = argv[j];

    if (string_compare_cstr(&STRING("echo"), argv[0]) == 0) {
        print("\n", "", 0x0F, 0x04);
        for (int j = 1; j < argc; j++) {
            print("", argv[j], 0x0F, 0x0F);
            if (j < argc - 1)
                print("", " ", 0x0F, 0x0F);
        }
        log_str("[ECHO] echoing\n");
    } else if (string_compare_cstr(&STRING("fetch"), argv[0]) == 0) {
        log_str("[shell] started fetch\n");
        program_start(fetch, args);
    } else if (string_compare_cstr(&STRING("ls"), argv[0]) == 0) {
        log_str("[shell] ls\n");
        shell_cmd_ls(argc, argv);
    } else if (string_compare_cstr(&STRING("cd"), argv[0]) == 0) {
        log_str("[shell] cd\n");
        shell_cmd_cd(argc, argv);
    } else if (string_compare_cstr(&STRING("mkdir"), argv[0]) == 0) {
        log_str("[shell] mkdir\n");
        shell_cmd_mkdir(argc, argv);
    } else if (string_compare_cstr(&STRING("touch"), argv[0]) == 0) {
        log_str("[shell] touch\n");
        shell_cmd_touch(argc, argv);
    }else if (string_compare_cstr(&STRING("cat"), argv[0]) == 0) {
        log_str("[shell] cat\n");
        shell_cmd_cat(argc, argv);
    } else if (string_compare_cstr(&STRING("pwd"), argv[0]) == 0) {
        print("\n/", "", 0x0F, 0x0F);
        print_string(&current_path, 0x0F);
    }else if (string_compare_cstr(&STRING("exit"), argv[0]) == 0) {
        print("\n", "SHUTTING DOWN", 0x0F, 0x04);
        shutdown();

        
    }else if (string_compare_cstr(&STRING("direct"), argv[0]) == 0) {
        log_str("[shell] started director\n");
        program_start(director, args);
    }else if (string_compare_cstr(&STRING("edit"), argv[0]) == 0) {
        log_str("[shell] starting editor\n");
        program_start(editor, args);
    }  else if (string_compare_cstr(&STRING("help"), argv[0]) == 0) {
        print("\n", "Glorious OS help", 0x0F, 0x0F);
        print("\n", "Some helpful commands:", 0x0F, 0x0F);
        print("\n", "ls - lists all the stuff in current directory", 0x0F, 0x0F);
        print("\n", "mkdir - creates a directory", 0x0F, 0x0F);
        print("\n", "cd - goes to directory specified", 0x0F, 0x0F);
        print("\n", "direct - launches a direct drawing demo, you cannot quit out of it", 0x0F, 0x0F);
        print("\n", "edit - edits the supplied file eg: 'edit bob.txt'", 0x0F, 0x0F);
        print("\n", "exit - turns off the os", 0x0F, 0x0F);
    } else if (string_compare_cstr(&STRING("reactor"), argv[0]) == 0){
        program_start(reactor, args);
    }
    else {
        print("\n", "error: command not found", 0x0F, 0x04);
    }

cleanup:

    string_clear(&buf);
    draw_prompt();
    cursorpo = 0;
    longest = 0;
}
static void shell_insert_char(char c) {
    size_t len = string_length(&buf);
    
    if (len >= 255)
        return;

    string_append_char(&buf, '\0');

    for (size_t i = len; i > (size_t)cursorpo; i--) {
        buf.data[i] = buf.data[i - 1];
    }

    buf.data[cursorpo] = c;
    cursorpo++;
}
// ts handles the grand input gets passed a keyevent by the programs handler, which intakes it from kernel 
void shell_input(KeyEvent event) {
    switch (event.code) {
        case KEY_CHAR:
            shell_insert_char(event.ch);
            break;
        case KEY_BACKSPACE:
            if (cursorpo > 0) {
                cursorpo--;
                string_rem(&buf, cursorpo, cursorpo);
            }
            break;
        case KEY_ENTER:
            shell_execute();
            break;
        case KEY_LEFT:
            if (cursorpo > 0)
                cursorpo--;
            break;

        case KEY_RIGHT:
            if (cursorpo < string_length(&buf))
                cursorpo++;
            break;
        default:
            break;
    }
    if (vis) {
        int len = string_length(&buf);
        set_cursor(promptposx, promptposy);
        for (int i = 0; i < longest; i++) {
            print("", " ", 0x0F, 0x0F);
        }
        set_cursor(promptposx, promptposy);
        print_string(&buf, 0x0F);
        longest = len;
        set_cursor(promptposx + cursorpo, promptposy);
    }
}

void shell_run(){
}