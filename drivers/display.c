
#include <stdint.h>
#include "../libs/util/io.h"
#include "display.h"

#define VGA_WIDTH 80
#define VGA_HEIGHT 25
#define VGA_SIZE (VGA_WIDTH * VGA_HEIGHT)
static uint8_t saved_text_mode[61];
static int text_mode_saved = 0;
volatile unsigned short *vga = (volatile unsigned short *)0xB8000;
int cursor = 0;
static volatile uint8_t *framebuffer =
    (volatile uint8_t *)0xA0000;
static void vga_write_reg(const uint8_t *regs)
{
    unsigned i;
    outb(0x3C4, 0x00);
    outb(0x3C5, 0x01);

    outb(0x3C2, regs[0]);
    for (i = 1; i < 5; i++) {
        outb(0x3C4, i);
        outb(0x3C5, regs[1 + i]);
    }
    outb(0x3D4, 0x11);
    outb(0x3D5, inb(0x3D5) & ~0x80);

    for (i = 0; i < 25; i++) {
        outb(0x3D4, i);
        outb(0x3D5, regs[6 + i]);
    }
    for (i = 0; i < 9; i++) {
        outb(0x3CE, i);
        outb(0x3CF, regs[31 + i]);
    }
    for (i = 0; i < 21; i++) {
        (void)inb(0x3DA);
        outb(0x3C0, i);
        outb(0x3C0, regs[40 + i]);
    }
    (void)inb(0x3DA);
    outb(0x3C0, 0x20);
    outb(0x3C4, 0x00);
    outb(0x3C5, 0x03);
}
static void vga_read_regs(uint8_t *regs)
{
    unsigned i;

    regs[0] = inb(0x3CC);

    for (i = 1; i < 5; i++) {
        outb(0x3C4, i);
        regs[i] = inb(0x3C5);
    }

    for (i = 0; i < 25; i++) {
        outb(0x3D4, i);
        regs[6 + i] = inb(0x3D5);
    }

    for (i = 0; i < 9; i++) {
        outb(0x3CE, i);
        regs[31 + i] = inb(0x3CF);
    }

    for (i = 0; i < 21; i++) {
        (void)inb(0x3DA);
        outb(0x3C0, i);
        regs[40 + i] = inb(0x3C1);
    }

    (void)inb(0x3DA);
    outb(0x3C0, 0x20);
}
void switch_direct(void){
    static const uint8_t mode13[] = {
        0x63,
        0x03, 0x01, 0x0F, 0x00, 0x0E,
        0x5F, 0x4F, 0x50, 0x82, 0x54,
        0x80, 0xBF, 0x1F, 0x00, 0x41,
        0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x9C, 0x0E, 0x8F, 0x28,
        0x40, 0x96, 0xB9, 0xA3, 0xFF,
        0x00, 0x00, 0x00, 0x00, 0x00,
        0x40, 0x05, 0x0F, 0xFF,
        0x00, 0x01, 0x02, 0x03,
        0x04, 0x05, 0x06, 0x07,
        0x08, 0x09, 0x0A, 0x0B,
        0x0C, 0x0D, 0x0E, 0x0F,
        0x41, 0x00, 0x0F, 0x00,
        0x00
    };

    if (!text_mode_saved) {
        vga_read_regs(saved_text_mode);
        text_mode_saved = 1;
    }

    vga_write_reg(mode13);
    display_mode = DISPLAY_DIRECT;
}
void draw_pixel(int x, int y, uint8_t color)
{
    if (display_mode != DISPLAY_DIRECT)
        return;

    if (x < 0 || x >= GFX_WIDTH ||
        y < 0 || y >= GFX_HEIGHT)
        return;

    framebuffer[y * GFX_WIDTH + x] = color;
}
static void update_hw_cursor(void) {
    uint16_t pos = (uint16_t)cursor;

    outb(0x3D4, 0x0F);
    outb(0x3D5, (uint8_t)(pos & 0xFF));

    outb(0x3D4, 0x0E);
    outb(0x3D5, (uint8_t)((pos >> 8) & 0xFF));
}
void switch_text(void){
    if (text_mode_saved) {
        vga_write_reg(saved_text_mode);
    }

    display_mode = DISPLAY_TEXT;

    vga = (volatile unsigned short *)0xB8000;
    cursor = 0;

    clear(0x07);
    update_hw_cursor();
}
void set_cursor(int x, int y) {
  if (x < 0) x = 0;
  if (x >= VGA_WIDTH) x = VGA_WIDTH - 1;
  if (y < 0) y = 0;
  if (y >= VGA_HEIGHT) y = VGA_HEIGHT - 1;
  cursor = y * VGA_WIDTH + x;
  update_hw_cursor();
}
int get_cursor_x(void) {
    return cursor % VGA_WIDTH;
}

int get_cursor_y(void) {
    return cursor / VGA_WIDTH;
}
static void scroll_vga(unsigned char blank_attr) {
    if (cursor < VGA_SIZE)
        return;

    for (int i = 0; i < (VGA_HEIGHT - 1) * VGA_WIDTH; i++)
        vga[i] = vga[i + VGA_WIDTH];

    unsigned short blank =
        ((unsigned short)blank_attr << 8) | (unsigned char)' ';

    for (int i = (VGA_HEIGHT - 1) * VGA_WIDTH; i < VGA_SIZE; i++)
        vga[i] = blank;

    cursor = (VGA_HEIGHT - 1) * VGA_WIDTH;
}

static void putc_vga(char ch, unsigned char attr) {
    if (ch == '\n') {
        cursor = (cursor / VGA_WIDTH + 1) * VGA_WIDTH;
        scroll_vga(attr);
        return;
    }

    if (ch == '\r') {
        cursor = (cursor / VGA_WIDTH) * VGA_WIDTH;
        return;
    }

    if (cursor >= VGA_SIZE)
        scroll_vga(attr);

    vga[cursor] = ((unsigned short)attr << 8) | (unsigned char)ch;
    cursor++;

    scroll_vga(attr);
}

static void puts_colored(const char *s, unsigned char attr) {
    if (!s)
        return;

    for (int i = 0; s[i] != '\0'; i++)
        putc_vga(s[i], attr);
}

void print(const char *n, const char *msg,
           unsigned char stat, unsigned char msgc) {
    puts_colored(n, stat);
    puts_colored(msg, msgc);
    update_hw_cursor();
}

void print_string(const String *s, unsigned char attr) {
    if (!s || !s->data)
        return;

    puts_colored(s->data, attr);
    update_hw_cursor();
}
void display_init(void) {
    vga = (volatile unsigned short *)0xB8000;
    cursor = 0;
    update_hw_cursor();
}
void clear(unsigned char attr) {
    unsigned short blank =
        ((unsigned short)attr << 8) | (unsigned char)' ';

    for (int i = 0; i < VGA_SIZE; i++)
        vga[i] = blank;

    cursor = 0;
    update_hw_cursor();
}
void draw_rect(int x, int y, int w, int h, uint8_t color)
{
    if (w <= 0 || h <= 0)
        return;

    int x2 = x + w;
    int y2 = y + h;

    if (x < 0) x = 0;
    if (y < 0) y = 0;

    if (x2 > GFX_WIDTH) x2 = GFX_WIDTH;
    if (y2 > GFX_HEIGHT) y2 = GFX_HEIGHT;

    for (int py = y; py < y2; py++) {
        for (int px = x; px < x2; px++) {
            draw_pixel(px, py, color);
        }
    }
}
void draw_line(int x0, int y0, int x1, int y1, uint8_t color)
{
    int dx = (x1 > x0) ? (x1 - x0) : (x0 - x1);
    int dy = (y1 > y0) ? (y1 - y0) : (y0 - y1);
    int sx = (x0 < x1) ? 1 : -1;
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;
    while (1) {
        draw_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1)
            break;

        int e2 = 2 * err;
        if (e2 > -dy) {
            err -= dy;
            x0 += sx;
        }
        if (e2 < dx) {
            err += dx;
            y0 += sy;
        }
    }
}