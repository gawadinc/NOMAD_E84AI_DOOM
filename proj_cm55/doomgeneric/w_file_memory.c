#include <string.h>
#include <stdint.h>

#include "w_file.h"
#include "z_zone.h"

extern const unsigned char doom_wad[];
extern const unsigned int doom_wad_len;
extern wad_file_class_t mem_wad_file;

typedef struct
{
    wad_file_t wad;
} mem_wad_file_t;

static mem_wad_file_t mem_wad_instance;

static wad_file_t *MEM_OpenFile(char *path)
{
	printf("MEM_OpenFile(%s), len=%u\n", path, doom_wad_len);
    (void)path;

    mem_wad_instance.wad.file_class = &mem_wad_file;
    mem_wad_instance.wad.mapped = (byte *)doom_wad;
    mem_wad_instance.wad.length = doom_wad_len;

    return &mem_wad_instance.wad;
}

static void MEM_CloseFile(wad_file_t *wad)
{
    (void)wad;
}

static size_t MEM_Read(wad_file_t *wad, unsigned int offset,
                       void *buffer, size_t buffer_len)
{
    if (offset >= wad->length)
    {
        return 0;
    }

    size_t remaining = wad->length - offset;
    size_t to_copy = (buffer_len < remaining) ? buffer_len : remaining;

    memcpy(buffer, doom_wad + offset, to_copy);
    return to_copy;
}

wad_file_class_t mem_wad_file =
{
    MEM_OpenFile,
    MEM_CloseFile,
    MEM_Read,
};