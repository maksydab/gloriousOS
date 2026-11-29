
#ifndef GLORIOUS_DISPLAY_H
#define GLORIOUS_DISPLAY_H
#include "../libs/util/stdtypes.h"
#define DISPLAY_TEXT   0
#define DISPLAY_DIRECT 1
#define GFX_WIDTH 320
#define GFX_HEIGHT 200
static int display_mode = DISPLAY_TEXT;
void display_init(void);

void clear(unsigned char attr);

void print(const char *n, const char *msg,
           unsigned char stat, unsigned char msgc);
void set_cursor(int x, int y);
int get_cursor_x(void);
int get_cursor_y(void);
void print_string(const String *s, unsigned char attr);
void switch_text(void);
void switch_direct(void);
void draw_pixel(int x, int y, uint8_t color);
void draw_rect(int x1, int y1,int w, int h, uint8_t color);
void draw_line(int x0, int y0, int x1, int y1, uint8_t color);
#endif
