#include "gfs.h"
#include "../../drivers/disk/ata.h"

#include <string.h>

#define GFS_BITMAP_MAGIC 0x4746424Du
#define GFS_BITMAP_HEADER_SIZE 32u
#define GFS_BITMAP_DATA_SIZE (GFS_BLOCK_SIZE - GFS_BITMAP_HEADER_SIZE)
#define GFS_BITMAP_BITS_PER_BLOCK (GFS_BITMAP_DATA_SIZE * 8u)

typedef struct {
    uint32_t magic;
    uint32_t index;
    uint32_t first_block;
    uint32_t bit_count;
    uint32_t reserved[4];
    uint8_t bits[GFS_BITMAP_DATA_SIZE];
} GFSBitmapBlock;

static GFSHeader gfs_header;
static bool gfs_mounted = false;

static uint32_t gfs_bitmap_count(void)
{
    return (gfs_header.total_blocks + GFS_BITMAP_BITS_PER_BLOCK - 1u)
        / GFS_BITMAP_BITS_PER_BLOCK;
}

static uint32_t gfs_root_block(void)
{
    return 1u + gfs_bitmap_count();
}

static bool gfs_valid_block(uint32_t block)
{
    return block < gfs_header.total_blocks;
}

static int gfs_string_compare(const char *a, const char *b)
{
    while (*a && *b && *a == *b) {
        a++;
        b++;
    }

    return (unsigned char)*a - (unsigned char)*b;
}

static int gfs_string_ncompare(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        unsigned char ca = (unsigned char)a[i];
        unsigned char cb = (unsigned char)b[i];

        if (ca != cb)
            return ca - cb;

        if (ca == '\0')
            return 0;
    }

    return 0;
}

static size_t gfs_string_length(const char *s)
{
    size_t length = 0;

    while (s[length])
        length++;

    return length;
}

static bool gfs_read_bitmap(uint32_t index, GFSBitmapBlock *bitmap)
{
    if (index >= gfs_bitmap_count())
        return false;

    static uint8_t buffer[GFS_BLOCK_SIZE];

    if (!gfs_read_block(1u + index, buffer))
        return false;

    memcpy(bitmap, buffer, sizeof(GFSBitmapBlock));

    uint32_t first = index * GFS_BITMAP_BITS_PER_BLOCK;
    uint32_t remaining = gfs_header.total_blocks - first;
    uint32_t expected = remaining > GFS_BITMAP_BITS_PER_BLOCK
        ? GFS_BITMAP_BITS_PER_BLOCK
        : remaining;

    if (bitmap->magic != GFS_BITMAP_MAGIC)
        return false;

    if (bitmap->index != index)
        return false;

    if (bitmap->first_block != first)
        return false;

    if (bitmap->bit_count != expected)
        return false;

    return true;
}

static bool gfs_write_bitmap(uint32_t index, GFSBitmapBlock *bitmap)
{
    if (index >= gfs_bitmap_count())
        return false;

    static uint8_t buffer[GFS_BLOCK_SIZE];

    memcpy(buffer, bitmap, sizeof(GFSBitmapBlock));

    return gfs_write_block(1u + index, buffer);
}

static bool gfs_bitmap_get(uint32_t block, bool *allocated)
{
    if (block >= gfs_header.total_blocks)
        return false;

    uint32_t bitmap_index = block / GFS_BITMAP_BITS_PER_BLOCK;
    uint32_t bit_index = block % GFS_BITMAP_BITS_PER_BLOCK;

    GFSBitmapBlock bitmap;

    if (!gfs_read_bitmap(bitmap_index, &bitmap))
        return false;

    *allocated = (bitmap.bits[bit_index / 8u] &
        (1u << (bit_index % 8u))) != 0;

    return true;
}

static bool gfs_bitmap_set(uint32_t block, bool allocated)
{
    if (block >= gfs_header.total_blocks)
        return false;

    uint32_t bitmap_index = block / GFS_BITMAP_BITS_PER_BLOCK;
    uint32_t bit_index = block % GFS_BITMAP_BITS_PER_BLOCK;

    GFSBitmapBlock bitmap;

    if (!gfs_read_bitmap(bitmap_index, &bitmap))
        return false;

    uint8_t mask = (uint8_t)(1u << (bit_index % 8u));

    if (allocated)
        bitmap.bits[bit_index / 8u] |= mask;
    else
        bitmap.bits[bit_index / 8u] &= (uint8_t)~mask;

    return gfs_write_bitmap(bitmap_index, &bitmap);
}

static bool gfs_allocate_block(uint32_t *result)
{
    uint32_t first = gfs_root_block() + 1u;

    for (uint32_t block = first; block < gfs_header.total_blocks; block++) {
        bool allocated;

        if (!gfs_bitmap_get(block, &allocated))
            return false;

        if (!allocated) {
            if (!gfs_bitmap_set(block, true))
                return false;

            GFSBlock data;
            memset(&data, 0, sizeof(data));
            data.next_block = GFS_END_BLOCK;

            if (!gfs_write_block(block, (uint8_t *)&data)) {
                gfs_bitmap_set(block, false);
                return false;
            }

            *result = block;
            return true;
        }
    }

    return false;
}

static bool gfs_free_block(uint32_t block)
{
    if (!gfs_valid_block(block))
        return false;

    if (block <= gfs_root_block())
        return false;

    return gfs_bitmap_set(block, false);
}

static bool gfs_free_chain(uint32_t first_block)
{
    uint32_t current = first_block;
    uint32_t steps = 0;

    while (current != GFS_END_BLOCK) {
        if (!gfs_valid_block(current))
            return false;

        if (current <= gfs_root_block())
            return false;

        if (++steps > gfs_header.total_blocks)
            return false;

        GFSBlock block;

        if (!gfs_read_block(current, (uint8_t *)&block))
            return false;

        uint32_t next = block.next_block;

        if (!gfs_free_block(current))
            return false;

        current = next;
    }

    return true;
}

static bool gfs_find_entry_in(uint32_t dir_block, const char *name,
                              GFSDirectoryEntry *entry,
                              uint32_t *entry_block, uint32_t *entry_offset)
{
    if (!name)
        return false;

    uint32_t current = dir_block;
    uint32_t steps = 0;

    while (current != GFS_END_BLOCK) {
        if (!gfs_valid_block(current))
            return false;

        if (++steps > gfs_header.total_blocks)
            return false;

        GFSBlock block;

        if (!gfs_read_block(current, (uint8_t *)&block))
            return false;

        if (block.used_bytes > GFS_BLOCK_DATA_SIZE)
            return false;

        if (block.used_bytes % sizeof(GFSDirectoryEntry) != 0)
            return false;

        for (uint32_t offset = 0;
             offset + sizeof(GFSDirectoryEntry) <= block.used_bytes;
             offset += sizeof(GFSDirectoryEntry)) {

            GFSDirectoryEntry current_entry;

            memcpy(&current_entry, block.data + offset,
                   sizeof(GFSDirectoryEntry));

            if (current_entry.name[0] == '\0')
                continue;

            if (gfs_string_ncompare(current_entry.name, name,
                                    GFS_NAME_MAX) == 0) {
                if (entry)
                    *entry = current_entry;

                if (entry_block)
                    *entry_block = current;

                if (entry_offset)
                    *entry_offset = offset;

                return true;
            }
        }

        current = block.next_block;
    }

    return false;
}

static bool gfs_directory_insert_in(uint32_t dir_block,
                                    const GFSDirectoryEntry *entry)
{
    uint32_t current = dir_block;
    uint32_t steps = 0;

    while (current != GFS_END_BLOCK) {
        if (!gfs_valid_block(current))
            return false;

        if (++steps > gfs_header.total_blocks)
            return false;

        GFSBlock block;

        if (!gfs_read_block(current, (uint8_t *)&block))
            return false;

        if (block.used_bytes > GFS_BLOCK_DATA_SIZE)
            return false;

        if (block.used_bytes % sizeof(GFSDirectoryEntry) != 0)
            return false;

        for (uint32_t offset = 0;
             offset + sizeof(GFSDirectoryEntry) <= block.used_bytes;
             offset += sizeof(GFSDirectoryEntry)) {

            GFSDirectoryEntry old_entry;

            memcpy(&old_entry, block.data + offset,
                   sizeof(GFSDirectoryEntry));

            if (old_entry.name[0] == '\0') {
                memcpy(block.data + offset, entry,
                       sizeof(GFSDirectoryEntry));

                return gfs_write_block(current, (uint8_t *)&block);
            }
        }

        if (block.used_bytes + sizeof(GFSDirectoryEntry)
            <= GFS_BLOCK_DATA_SIZE) {

            memcpy(block.data + block.used_bytes, entry,
                   sizeof(GFSDirectoryEntry));

            block.used_bytes += sizeof(GFSDirectoryEntry);

            return gfs_write_block(current, (uint8_t *)&block);
        }

        if (block.next_block == GFS_END_BLOCK) {
            uint32_t new_block;

            if (!gfs_allocate_block(&new_block))
                return false;

            GFSBlock next;
            memset(&next, 0, sizeof(next));
            next.next_block = GFS_END_BLOCK;
            next.used_bytes = sizeof(GFSDirectoryEntry);

            memcpy(next.data, entry, sizeof(GFSDirectoryEntry));

            if (!gfs_write_block(new_block, (uint8_t *)&next)) {
                gfs_free_block(new_block);
                return false;
            }

            block.next_block = new_block;

            if (!gfs_write_block(current, (uint8_t *)&block)) {
                gfs_free_block(new_block);
                return false;
            }

            return true;
        }

        current = block.next_block;
    }

    return false;
}

static bool gfs_resolve(const char *path, uint32_t *parent_out, char *leaf_out)
{
    if (!path || !parent_out || !leaf_out)
        return false;

    while (*path == '/')
        path++;

    if (*path == '\0')
        return false;

    uint32_t current = gfs_root_block();
    const char *p = path;

    for (;;) {
        const char *slash = NULL;

        for (const char *q = p; *q; q++) {
            if (*q == '/') {
                slash = q;
                break;
            }
        }

        if (!slash) {
            size_t len = gfs_string_length(p);

            if (len == 0 || len >= GFS_NAME_MAX)
                return false;

            memcpy(leaf_out, p, len);
            leaf_out[len] = '\0';
            *parent_out = current;
            return true;
        }

        size_t len = (size_t)(slash - p);

        if (len == 0 || len >= GFS_NAME_MAX)
            return false;

        char comp[GFS_NAME_MAX];
        memcpy(comp, p, len);
        comp[len] = '\0';

        GFSDirectoryEntry e;

        if (!gfs_find_entry_in(current, comp, &e, NULL, NULL))
            return false;

        if (!e.is_directory)
            return false;

        if (e.first_block == GFS_END_BLOCK)
            return false;

        current = e.first_block;
        p = slash + 1;
    }
}

static bool gfs_find_entry(const char *path, GFSDirectoryEntry *entry,
                           uint32_t *entry_block, uint32_t *entry_offset)
{
    uint32_t parent;
    char leaf[GFS_NAME_MAX];

    if (!gfs_resolve(path, &parent, leaf))
        return false;

    return gfs_find_entry_in(parent, leaf, entry, entry_block, entry_offset);
}

static bool gfs_directory_update(uint32_t block_number,
                                 uint32_t offset,
                                 const GFSDirectoryEntry *entry)
{
    GFSBlock block;

    if (!gfs_read_block(block_number, (uint8_t *)&block))
        return false;

    if (offset + sizeof(GFSDirectoryEntry) > block.used_bytes)
        return false;

    memcpy(block.data + offset, entry, sizeof(GFSDirectoryEntry));

    return gfs_write_block(block_number, (uint8_t *)&block);
}

bool gfs_read_block(uint32_t block, uint8_t *buffer)
{
    if (!buffer)
        return false;

    uint32_t total_blocks = ata_sector_count() / GFS_SECTORS_PER_BLOCK;

    if (block >= total_blocks)
        return false;

    uint32_t first_sector = block * GFS_SECTORS_PER_BLOCK;

    for (uint32_t i = 0; i < GFS_SECTORS_PER_BLOCK; i++) {
        if (!ata_read_sector(first_sector + i,
                             buffer + i * GFS_SECTOR_SIZE))
            return false;
    }

    return true;
}

bool gfs_write_block(uint32_t block, const uint8_t *buffer)
{
    if (!buffer)
        return false;

    uint32_t total_blocks = ata_sector_count() / GFS_SECTORS_PER_BLOCK;

    if (block >= total_blocks)
        return false;

    uint32_t first_sector = block * GFS_SECTORS_PER_BLOCK;

    for (uint32_t i = 0; i < GFS_SECTORS_PER_BLOCK; i++) {
        if (!ata_write_sector(first_sector + i,
                              buffer + i * GFS_SECTOR_SIZE))
            return false;
    }

    return true;
}

bool gfs_format(void)
{
    gfs_mounted = false;

    uint32_t sectors = ata_sector_count();
    uint32_t total_blocks = sectors / GFS_SECTORS_PER_BLOCK;

    if (total_blocks < 4)
        return false;

    memset(&gfs_header, 0, sizeof(gfs_header));

    gfs_header.magic = GFS_MAGIC;
    gfs_header.version = GFS_VERSION;
    gfs_header.block_size = GFS_BLOCK_SIZE;
    gfs_header.total_blocks = total_blocks;

    uint32_t bitmap_count =
        (total_blocks + GFS_BITMAP_BITS_PER_BLOCK - 1u)
        / GFS_BITMAP_BITS_PER_BLOCK;

    gfs_header.root_block = 1u + bitmap_count;

    if (gfs_header.root_block >= total_blocks)
        return false;

    static uint8_t header_buffer[GFS_BLOCK_SIZE];

    memset(header_buffer, 0, sizeof(header_buffer));
    memcpy(header_buffer, &gfs_header, sizeof(gfs_header));

    if (!gfs_write_block(0, header_buffer))
        return false;

    if (!ata_flush())
        return false;

    for (uint32_t i = 0; i < bitmap_count; i++) {
        static GFSBitmapBlock bitmap;

        memset(&bitmap, 0, sizeof(bitmap));

        bitmap.magic = GFS_BITMAP_MAGIC;
        bitmap.index = i;
        bitmap.first_block = i * GFS_BITMAP_BITS_PER_BLOCK;

        uint32_t remaining =
            total_blocks - bitmap.first_block;

        bitmap.bit_count =
            remaining > GFS_BITMAP_BITS_PER_BLOCK
                ? GFS_BITMAP_BITS_PER_BLOCK
                : remaining;

        for (uint32_t block = 0;
             block <= gfs_header.root_block;
             block++) {

            if (block < bitmap.first_block)
                continue;

            if (block >= bitmap.first_block + bitmap.bit_count)
                continue;

            uint32_t local_bit = block - bitmap.first_block;

            bitmap.bits[local_bit / 8u] |=
                (uint8_t)(1u << (local_bit % 8u));
        }

        if (!gfs_write_bitmap(i, &bitmap))
            return false;

        if (!ata_flush())
            return false;
    }

    static GFSBlock root;

    memset(&root, 0, sizeof(root));

    root.next_block = GFS_END_BLOCK;
    root.used_bytes = 0;

    if (!gfs_write_block(gfs_header.root_block, (uint8_t *)&root))
        return false;

    if (!ata_flush())
        return false;

    static uint8_t verify_buffer[GFS_BLOCK_SIZE];

    if (!gfs_read_block(0, verify_buffer))
        return false;

    GFSHeader verify_header;

    memcpy(&verify_header, verify_buffer, sizeof(verify_header));

    if (verify_header.magic != GFS_MAGIC)
        return false;

    if (verify_header.version != GFS_VERSION)
        return false;

    if (verify_header.total_blocks != total_blocks)
        return false;

    for (uint32_t i = 0; i < bitmap_count; i++) {
        static GFSBitmapBlock verify_bitmap;

        if (!gfs_read_bitmap(i, &verify_bitmap))
            return false;

        if (verify_bitmap.magic != GFS_BITMAP_MAGIC)
            return false;
    }

    if (!ata_flush())
        return false;

    return true;
}

bool gfs_init(void)
{
    static uint8_t buffer[GFS_BLOCK_SIZE];

    gfs_mounted = false;

    if (!gfs_read_block(0, buffer))
        return false;

    memcpy(&gfs_header, buffer, sizeof(gfs_header));

    if (gfs_header.magic != GFS_MAGIC)
        return false;

    if (gfs_header.version != GFS_VERSION)
        return false;

    if (gfs_header.block_size != GFS_BLOCK_SIZE)
        return false;

    uint32_t available_blocks =
        ata_sector_count() / GFS_SECTORS_PER_BLOCK;

    if (gfs_header.total_blocks > available_blocks)
        return false;

    uint32_t expected_bitmap_count =
        (gfs_header.total_blocks + GFS_BITMAP_BITS_PER_BLOCK - 1u)
        / GFS_BITMAP_BITS_PER_BLOCK;

    if (gfs_header.root_block != 1u + expected_bitmap_count)
        return false;

    if (gfs_header.root_block >= gfs_header.total_blocks)
        return false;

    for (uint32_t i = 0; i < expected_bitmap_count; i++) {
        static GFSBitmapBlock bitmap;

        if (!gfs_read_bitmap(i, &bitmap))
            return false;
    }

    static GFSBlock root;

    if (!gfs_read_block(gfs_header.root_block, (uint8_t *)&root))
        return false;

    if (root.used_bytes > GFS_BLOCK_DATA_SIZE)
        return false;

    gfs_mounted = true;

    return true;
}

bool gfs_create(const char *path, bool directory)
{
    if (!gfs_mounted || !path)
        return false;

    uint32_t parent;
    char leaf[GFS_NAME_MAX];

    if (!gfs_resolve(path, &parent, leaf))
        return false;

    if (gfs_find_entry_in(parent, leaf, NULL, NULL, NULL))
        return false;

    GFSDirectoryEntry entry;
    memset(&entry, 0, sizeof(entry));

    size_t length = gfs_string_length(leaf);

    memcpy(entry.name, leaf, length);
    entry.name[length] = '\0';

    entry.first_block = GFS_END_BLOCK;
    entry.size = 0;
    entry.is_directory = directory ? 1 : 0;

    uint32_t first_block;

    if (!gfs_allocate_block(&first_block))
        return false;

    entry.first_block = first_block;

    if (!gfs_directory_insert_in(parent, &entry)) {
        gfs_free_block(first_block);
        return false;
    }

    return true;
}

bool gfs_delete(const char *name)
{
    if (!gfs_mounted || !name)
        return false;

    GFSDirectoryEntry entry;
    uint32_t entry_block;
    uint32_t entry_offset;

    if (!gfs_find_entry(name, &entry, &entry_block, &entry_offset))
        return false;

    if (entry.is_directory) {
        uint32_t current = entry.first_block;
        uint32_t steps = 0;

        while (current != GFS_END_BLOCK) {
            if (!gfs_valid_block(current))
                return false;

            if (++steps > gfs_header.total_blocks)
                return false;

            GFSBlock block;

            if (!gfs_read_block(current, (uint8_t *)&block))
                return false;

            if (block.used_bytes != 0)
                return false;

            current = block.next_block;
        }
    }

    if (entry.first_block != GFS_END_BLOCK) {
        if (!gfs_free_chain(entry.first_block))
            return false;
    }

    memset(&entry, 0, sizeof(entry));
    entry.first_block = GFS_END_BLOCK;

    return gfs_directory_update(entry_block, entry_offset, &entry);
}

bool gfs_list_dir(const char *path, GFSDirectoryEntry *entries,
                  size_t capacity, size_t *count)
{
    if (!gfs_mounted || !count)
        return false;

    uint32_t dir_block;

    if (path == NULL || path[0] == '\0') {
        dir_block = gfs_root_block();
    } else {
        uint32_t parent;
        char leaf[GFS_NAME_MAX];

        if (!gfs_resolve(path, &parent, leaf))
            return false;

        GFSDirectoryEntry e;

        if (!gfs_find_entry_in(parent, leaf, &e, NULL, NULL))
            return false;

        if (!e.is_directory)
            return false;

        dir_block = e.first_block;
    }

    *count = 0;

    uint32_t current = dir_block;
    uint32_t steps = 0;

    while (current != GFS_END_BLOCK) {
        if (!gfs_valid_block(current))
            return false;

        if (++steps > gfs_header.total_blocks)
            return false;

        GFSBlock block;

        if (!gfs_read_block(current, (uint8_t *)&block))
            return false;

        if (block.used_bytes > GFS_BLOCK_DATA_SIZE)
            return false;

        if (block.used_bytes % sizeof(GFSDirectoryEntry) != 0)
            return false;

        for (uint32_t offset = 0;
             offset + sizeof(GFSDirectoryEntry) <= block.used_bytes;
             offset += sizeof(GFSDirectoryEntry)) {

            GFSDirectoryEntry entry;

            memcpy(&entry, block.data + offset, sizeof(entry));

            if (entry.name[0] == '\0')
                continue;

            if (entries && *count < capacity)
                entries[*count] = entry;

            (*count)++;
        }

        current = block.next_block;
    }

    return true;
}

bool gfs_list(GFSDirectoryEntry *entries, size_t capacity, size_t *count)
{
    return gfs_list_dir(NULL, entries, capacity, count);
}

bool gfs_find(const char *name, GFSDirectoryEntry *entry)
{
    if (!gfs_mounted || !name || !entry)
        return false;

    return gfs_find_entry(name, entry, NULL, NULL);
}

bool gfs_move(const char *old_name, const char *new_name)
{
    if (!gfs_mounted || !old_name || !new_name)
        return false;

    size_t length = gfs_string_length(new_name);

    if (length == 0 || length >= GFS_NAME_MAX)
        return false;

    GFSDirectoryEntry existing;

    if (gfs_find_entry(new_name, &existing, NULL, NULL))
        return false;

    GFSDirectoryEntry entry;
    uint32_t block;
    uint32_t offset;

    if (!gfs_find_entry(old_name, &entry, &block, &offset))
        return false;

    memset(entry.name, 0, sizeof(entry.name));
    memcpy(entry.name, new_name, length);

    return gfs_directory_update(block, offset, &entry);
}

bool gfs_readfile(const char *name, void *buffer,
                  size_t capacity, size_t *bytes_read)
{
    if (!gfs_mounted || !name || !bytes_read)
        return false;

    if (!buffer && capacity != 0)
        return false;

    *bytes_read = 0;

    GFSDirectoryEntry entry;

    if (!gfs_find_entry(name, &entry, NULL, NULL))
        return false;

    if (entry.is_directory)
        return false;

    if (capacity < entry.size)
        return false;

    uint32_t current = entry.first_block;
    size_t remaining = entry.size;
    uint8_t *destination = (uint8_t *)buffer;
    uint32_t steps = 0;

    while (remaining > 0) {
        if (current == GFS_END_BLOCK || !gfs_valid_block(current))
            return false;

        if (current <= gfs_root_block())
            return false;

        if (++steps > gfs_header.total_blocks)
            return false;

        GFSBlock block;

        if (!gfs_read_block(current, (uint8_t *)&block))
            return false;

        if (block.used_bytes > GFS_BLOCK_DATA_SIZE)
            return false;

        if (block.used_bytes == 0 || block.used_bytes > remaining)
            return false;

        memcpy(destination, block.data, block.used_bytes);

        destination += block.used_bytes;
        remaining -= block.used_bytes;
        *bytes_read += block.used_bytes;

        current = block.next_block;
    }

    return true;
}

bool gfs_writefile(const char *name, const void *data, size_t size)
{
    if (!gfs_mounted || !name)
        return false;

    if (!data && size != 0)
        return false;

    GFSDirectoryEntry entry;
    uint32_t entry_block;
    uint32_t entry_offset;

    if (!gfs_find_entry(name, &entry, &entry_block, &entry_offset))
        return false;

    if (entry.is_directory)
        return false;

    uint32_t new_first = GFS_END_BLOCK;
    uint32_t previous = GFS_END_BLOCK;
    size_t written = 0;

    while (written < size) {
        uint32_t new_block;

        if (!gfs_allocate_block(&new_block)) {
            if (new_first != GFS_END_BLOCK)
                gfs_free_chain(new_first);

            return false;
        }

        GFSBlock block;
        memset(&block, 0, sizeof(block));

        size_t chunk = size - written;

        if (chunk > GFS_BLOCK_DATA_SIZE)
            chunk = GFS_BLOCK_DATA_SIZE;

        memcpy(block.data, (const uint8_t *)data + written, chunk);

        block.used_bytes = (uint32_t)chunk;
        block.next_block = GFS_END_BLOCK;

        if (!gfs_write_block(new_block, (uint8_t *)&block)) {
            gfs_free_block(new_block);

            if (new_first != GFS_END_BLOCK)
                gfs_free_chain(new_first);

            return false;
        }

        if (new_first == GFS_END_BLOCK) {
            new_first = new_block;
        } else {
            GFSBlock previous_block;

            if (!gfs_read_block(previous, (uint8_t *)&previous_block)) {
                gfs_free_block(new_block);
                gfs_free_chain(new_first);
                return false;
            }

            previous_block.next_block = new_block;

            if (!gfs_write_block(previous, (uint8_t *)&previous_block)) {
                gfs_free_block(new_block);
                gfs_free_chain(new_first);
                return false;
            }
        }

        previous = new_block;
        written += chunk;
    }

    uint32_t old_first = entry.first_block;

    entry.first_block = new_first;
    entry.size = (uint32_t)size;

    if (!gfs_directory_update(entry_block, entry_offset, &entry)) {
        if (new_first != GFS_END_BLOCK)
            gfs_free_chain(new_first);

        return false;
    }

    if (old_first != GFS_END_BLOCK) {
        if (!gfs_free_chain(old_first))
            return false;
    }

    return ata_flush();
}