#ifndef GFS_H
#define GFS_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define GFS_BLOCK_SIZE 4096u
#define GFS_SECTOR_SIZE 512u
#define GFS_SECTORS_PER_BLOCK (GFS_BLOCK_SIZE / GFS_SECTOR_SIZE)
#define GFS_MAGIC 0x47465331u
#define GFS_VERSION 1u
#define GFS_END_BLOCK 0xFFFFFFFFu
#define GFS_NAME_MAX 64u
#define GFS_BITMAP_CAPACITY (GFS_BLOCK_SIZE * 8u)
#define GFS_BLOCK_DATA_SIZE (GFS_BLOCK_SIZE - 8u)

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t block_size;
    uint32_t root_block;
    uint32_t total_blocks;
} GFSHeader;

typedef struct {
    uint32_t next_block;
    uint32_t used_bytes;
    uint8_t data[GFS_BLOCK_DATA_SIZE];
} GFSBlock;

typedef struct {
    char name[GFS_NAME_MAX];
    uint32_t first_block;
    uint32_t size;
    uint8_t is_directory;
    uint8_t reserved[3];
} GFSDirectoryEntry;

bool gfs_init(void);
bool gfs_format(void);
bool gfs_read_block(uint32_t block, uint8_t *buffer);
bool gfs_write_block(uint32_t block, const uint8_t *buffer);
bool gfs_create(const char *name, bool directory);
bool gfs_delete(const char *name);
bool gfs_list(GFSDirectoryEntry *entries,size_t capacity,size_t *count);
bool gfs_list_dir(const char *path, GFSDirectoryEntry *entries, size_t capacity, size_t *count);
bool gfs_move(const char *old_name, const char *new_name);
bool gfs_find(const char *name,GFSDirectoryEntry *entry);
bool gfs_readfile(const char *name,void *buffer,size_t capacity,size_t *bytes_read);
bool gfs_writefile(const char *name,const void *data,size_t size);

#endif