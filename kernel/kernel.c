#include "idt.h"
#include "pic.h"
#include "pit.h"

#include "../drivers/display.h"
#include "../drivers/keyboard.h"
#include "../drivers/disk/ata.h"

#include "../libs/util/io.h"
#include "../libs/util/utils.h"
#include "../libs/gfs/gfs.h"

#include "../libs/util/log.h"
#include "programs/shell.h"
#include "programs.h"

static uint8_t write_buffer[ATA_SECTOR_SIZE];
static uint8_t read_buffer[ATA_SECTOR_SIZE];
static Program shell = {
    .input = shell_input,
    .update = shell_run,
    .init = shell_init,
};

// for testing if the disc works
static void disk_test(void)
{
    clear(0x07);
    print("[Disk] ", "Starting ATA test...\n", 0x0B, 0x0F);
    log_str("[disk] starting ATA test\n");

    
    cli();

    if (!ata_init()) {
        print("[Disk] ", "ATA init FAILED\n", 0x0C, 0x0F);
        log_str("[disk] ATA init FAILED\n");
        sti();
        return;
    }
    print("[Disk] ", "ATA init OK\n", 0x0A, 0x0F);

    if (ata_sector_count() == 0) {
        print("[Disk] ", "0 sectors\n", 0x0C, 0x0F);
        sti();
        return;
    }
    print("[Disk] ", "Sector count nonzero\n", 0x0A, 0x0F);
    log_str("[Disk] memsets");
    memset(write_buffer, 0, sizeof(write_buffer));
    memset(read_buffer,  0, sizeof(read_buffer));
    memcpy(write_buffer, "funny file contents here", 24);
    log_str("[Disk] write");
    print("[Disk] ", "writing LBA 10...\n", 0x0B, 0x0F);
    if (!ata_write_sector(10, write_buffer)) {
        print("[Disk] ", "write FAILED\n", 0x0C, 0x0F);
        log_str("[disk] write FAILED\n");
        sti();
        return;
    }

    print("[Disk] ", "reading LBA 10...\n", 0x0B, 0x0F);
    if (!ata_read_sector(10, read_buffer)) {
        print("[Disk] ", "read FAILED\n", 0x0C, 0x0F);
        log_str("[disk] read FAILED\n");
        sti();
        return;
    }
    if (memcmp(write_buffer, read_buffer, ATA_SECTOR_SIZE) != 0) {
        print("[Disk] ", "MISMATCH\n", 0x0C, 0x0F);
        log_str("[disk] MISMATCH\n");
        sti();
        return;
    }

    print("[Disk] ", "sector R/W OK\n", 0x0A, 0x0F);
    log_str("[disk] sector R/W OK\n");

    print("[Disk] ", "flushing...\n", 0x0B, 0x0F);
    if (!ata_flush()) {
        print("[Disk] ", "flush FAILED\n", 0x0C, 0x0F);
        log_str("[disk] flush FAILED\n");
        sti();
        return;
    }
    print("[Disk] ", "all disk tests passed\n", 0x0A, 0x0F);
    log_str("[disk] all tests passed\n");

    sti();
}
static void gfs_test(void)
{
    print("[GFS] ", "Starting filesystem test...\n", 0x0B, 0x0F);
    log_str("[gfs] starting filesystem test\n");
    if (!ata_init()) {
        print("[GFS] ", "ATA init failed!\n", 0x0C, 0x0F);
        return;
    }

    print("[GFS] ", "ATA initialized\n", 0x0A, 0x0F);
    if (!gfs_init()) {
        print("[GFS] ", "no valid filesystem formattin...\n", 0x0E, 0x0F);
        if (!gfs_format()) {
            print("[GFS] ", "format failed!\n", 0x0C, 0x0F);
            return;
        }

        print("[GFS] ", "format successful\n", 0x0A, 0x0F);
        if (!gfs_init()) {
            print("[GFS] ", "mount after format failed!\n", 0x0C, 0x0F);
            return;
        }
    }

    print("[GFS] ", "fFilesystem mounted!\n", 0x0A, 0x0F);
    if (!gfs_create("hello.txt", false)) {
        print("[GFS] ", "could not create hello.txt\n", 0x0C, 0x0F);
        return;
    }

    print("[GFS] ", "created hello.txt\n", 0x0A, 0x0F);
    const char message[] = "THIS IS THE MOST GLORIOUS OS\nTo get to know how to use this shell you may type in help";
    if (!gfs_writefile("hello.txt", message, sizeof(message))) {
        print("[GFS] ", "file write failin\n", 0x0C, 0x0F);
        return;
    }
    print("[GFS] ", "file was written\n", 0x0A, 0x0F);
    char buffer[128];
    size_t bytes_read = 0;
    memset(buffer, 0, sizeof(buffer));

    if (!gfs_readfile("hello.txt", buffer, sizeof(buffer) - 1, &bytes_read)) {
        print("[GFS] ", "file read failed!\n", 0x0C, 0x0F);
        return;
    }

    buffer[bytes_read] = '\0';

    print("[GFS] ", "read contents: ", 0x0B, 0x0F);
    print("", buffer, 0x0A, 0x0F);
    print("", "\n", 0x0F, 0x0F);
    GFSDirectoryEntry entries[16];
    size_t count = 0;

    if (!gfs_list(entries, 16, &count)) {
        print("[GFS] ", "dirctory listing failed\n", 0x0C, 0x0F);
        return;
    }

    print("[GFS] ", "root directory:\n", 0x0B, 0x0F);

    for (size_t i = 0; i < count; i++) {
        print("[GFS] ", entries[i].name, 0x0A, 0x0F);
        print("", "\n", 0x0F, 0x0F);
    }

    if (!ata_flush()) {
        print("[GFS] ", "Disk flush failed!\n", 0x0C, 0x0F);
        return;
    }

    print("[GFS] ", "all filesystem tests passed :]\n", 0x0A, 0x0F);
    log_str("[gfs] all tests passed\n");
}
void kmain(void)
{
    log_init();
    log_str("\n[boot] kmain entered\n");

    display_init();
    print("[Boot] ", "booting sequence started\n", 0x0B, 0x0F);

    log_str("[boot] idt_init\n");
    idt_init();

    log_str("[boot] pic_remap\n");
    pic_remap(0x20, 0x28);

    log_str("[boot] pit_init\n");
    pit_init(1000);

    log_str("[boot] keyboard_init\n");
    keyboard_init();

    log_str("[boot] unmask IRQ0 and IRQ1\n");
    pic_clear_mask(0);
    pic_clear_mask(1);

    log_str("[boot] sti\n");
    sti();

    log_str("[boot] entering disk_test\n");
    disk_test();
    gfs_test();
    log_str("[boot] disk_test returned\n");

    uint32_t last_hb = get_ticks();
    KeyEvent event;


    log_str("[boot] launching shell\n");

    //shell_init(true);
    log_str("[boot] main loop\n");
    programs_init();
    program_start(shell, pr_get_empty_args());
    for (;;) {
        while (kbd_pop_event(&event)) {
            //print("", one_char, 0x0F, 0x0F);
            programs_input(event);
        }
        programs_update();
        uint32_t now = get_ticks();
        if ((uint32_t)(now - last_hb) >= 5000U) {
            last_hb = now;
            //print("\n[kernel] ", "heartbeat\n", 0x0A, 0x0F);
            log_str("[kernel] heartbeat\n");
        }
        hlt();
    }
}