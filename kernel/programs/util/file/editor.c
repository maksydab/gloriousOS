
#include "editor.h"

#include "../../../../drivers/display.h"
#include "../../../../libs/gfs/gfs.h"
#include "../../../../libs/util/stdtypes.h"
#include "../../../../kernel/programs.h"

#include <stdbool.h>
#include <stdint.h>

#define EDITOR_WIDTH 80
#define EDITOR_HEIGHT 23
#define EDITOR_MAX_SIZE 4095

static char buffer[EDITOR_MAX_SIZE + 1];
static char filename[128];

static size_t length = 0;
static size_t cursor = 0;

static int top_line = 0;
static int cursor_line = 0;
static int cursor_col = 0;

static bool escape_mode = false;
static bool dirty = false;

static char status[80] = "welcome to glorious editor";

static void copy_string(char *dst, const char *src, size_t max){
    size_t i = 0;

    while (src[i] && i + 1 < max) {
        dst[i] = src[i];
        i++;
    }

    dst[i] = '\0';
}

static void draw_at(int x, int y, const char *str,
                    uint8_t fg, uint8_t bg){
    set_cursor(x, y);
    print("", str, bg, fg);
}

static size_t line_start(size_t pos){
    while (pos > 0 && buffer[pos - 1] != '\n')
        pos--;
    return pos;
}

static size_t line_end(size_t pos){
    while (pos < length && buffer[pos] != '\n')
        pos++;

    return pos;
}

static int get_line_number(size_t pos){
    int line = 0;

    for (size_t i = 0; i < pos; i++) {
        if (buffer[i] == '\n')
            line++;
    }

    return line;
}

static size_t get_line_start(int wanted){
    int line = 0;
    size_t pos = 0;

    while (pos < length && line < wanted) {
        if (buffer[pos] == '\n')
            line++;

        pos++;
    }

    return pos;
}

static void update_cursor_position(void){
    cursor_line = get_line_number(cursor);
    size_t start = line_start(cursor);
    cursor_col = (int)(cursor - start);
    if (cursor_col >= EDITOR_WIDTH)
        cursor_col = EDITOR_WIDTH - 1;
    if (cursor_line < top_line)
        top_line = cursor_line;
    if (cursor_line >= top_line + EDITOR_HEIGHT)
        top_line = cursor_line - EDITOR_HEIGHT + 1;
}

static void editor_draw(void){
    char linebuf[EDITOR_WIDTH + 1];
    clear(0x07);

    draw_at(0, 0, " GLORIOUS EDITOR", 0x0F, 0x01);
    draw_at(EDITOR_WIDTH - 12, 0, "TEXT MODE ", 0x0F, 0x01);

    for (int row = 0; row < EDITOR_HEIGHT; row++) {

        int current_line = top_line + row;
        size_t start = get_line_start(current_line);

        if (start > length)
            continue;

        size_t end = line_end(start);
        size_t count = end - start;

        if (count > EDITOR_WIDTH)
            count = EDITOR_WIDTH;

        for (size_t i = 0; i < count; i++)
            linebuf[i] = buffer[start + i];

        linebuf[count] = '\0';

        draw_at(0, row + 1, linebuf, 0x0F, 0x00);
    }

    draw_at(0, 24, status, 0x0F, 0x01);
    draw_at(0, 23,
        " ESC+S: SAVE     ESC+X: SAVE & EXIT ",
        0x0E, 0x00);
    set_cursor(cursor_col, cursor_line - top_line + 1);
}


static bool editor_save(void){
    GFSDirectoryEntry entry;
    if (!gfs_find(filename, &entry)) {
        if (!gfs_create(filename, false)) {
            copy_string(status, "ERROR: could not create file", sizeof(status));
            return false;
        }
    }
    if (!gfs_writefile(filename, buffer, length)) {
        copy_string(status, "ERROR: could not save file", sizeof(status));
        return false;
    }

    dirty = false;

    copy_string(status, "saved successfully!", sizeof(status));

    return true;
}

static void editor_insert(char c)
{
    if (length >= EDITOR_MAX_SIZE)
        return;
    if (c != '\n') {
        size_t start = line_start(cursor);

        if (cursor - start >= EDITOR_WIDTH - 1)
            return;
    }

    for (size_t i = length; i > cursor; i--)
        buffer[i] = buffer[i - 1];

    buffer[cursor] = c;

    cursor++;
    length++;

    buffer[length] = '\0';

    dirty = true;
}

static void editor_backspace(void){
    if (cursor == 0)
        return;

    for (size_t i = cursor - 1; i < length - 1; i++)
        buffer[i] = buffer[i + 1];

    cursor--;
    length--;

    buffer[length] = '\0';

    dirty = true;
}

static void editor_move_up(void){
    if (cursor_line <= 0)
        return;

    size_t old_start = line_start(cursor);
    int column = (int)(cursor - old_start);

    size_t new_start = get_line_start(cursor_line - 1);
    size_t new_end = line_end(new_start);

    size_t new_length = new_end - new_start;

    if ((size_t)column > new_length)
        column = (int)new_length;

    cursor = new_start + column;
}

static void editor_move_down(void){
    size_t old_start = line_start(cursor);
    int column = (int)(cursor - old_start);

    size_t end = line_end(cursor);

    if (end >= length)
        return;

    size_t new_start = end + 1;
    size_t new_end = line_end(new_start);

    size_t new_length = new_end - new_start;

    if ((size_t)column > new_length)
        column = (int)new_length;

    cursor = new_start + column;
}
bool editor_init(ProgramArgs args){
    switch_text();

    length = 0;
    cursor = 0;
    top_line = 0;

    dirty = false;
    escape_mode = false;

    buffer[0] = '\0';

    copy_string(filename,
        args.argc >= 2 ? args.argv[1] : "untitled.txt",
        sizeof(filename));

    size_t bytes_read = 0;

    if (gfs_readfile(filename, buffer,
                     EDITOR_MAX_SIZE, &bytes_read)) {

        if (bytes_read > EDITOR_MAX_SIZE)
            bytes_read = EDITOR_MAX_SIZE;

        length = bytes_read;
        buffer[length] = '\0';
    }

    copy_string(status, filename, sizeof(status));

    update_cursor_position();
    editor_draw();

    return true;
}

void editor_update(void){
}

void editor_input(KeyEvent event){
    if (escape_mode) {

        escape_mode = false;

        if (event.code == KEY_CHAR) {

            if (event.ch == 's' || event.ch == 'S') {
                editor_save();
                editor_draw();
                return;
            }

            if (event.ch == 'x' || event.ch == 'X') {
                if (editor_save()) {
                    switch_text();
                    program_current_kill();
                }
                return;
            }
        }
        copy_string(status, "unknown ESC command", sizeof(status));
        editor_draw();
        return;
    }
    switch (event.code) {

        case KEY_ESCAPE:
            escape_mode = true;
            copy_string(status, "ESC pressed - S: save, X: exit",
                        sizeof(status));
            break;

        case KEY_CHAR:
            if (event.ch >= 32 && event.ch <= 126)
                editor_insert(event.ch);
            break;

        case KEY_ENTER:
            editor_insert('\n');
            break;

        case KEY_BACKSPACE:
            editor_backspace();
            break;

        case KEY_LEFT:
            if (cursor > 0)
                cursor--;
            break;

        case KEY_RIGHT:
            if (cursor < length)
                cursor++;
            break;

        case KEY_UP:
            update_cursor_position();
            editor_move_up();
            break;

        case KEY_DOWN:
            update_cursor_position();
            editor_move_down();
            break;

        default:
            break;
    }

    update_cursor_position();
    editor_draw();
}
