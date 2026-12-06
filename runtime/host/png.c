// SPDX-License-Identifier: Zlib
//
// love-nds host test build: write an RGB555 framebuffer as PNG (libpng).

#include <png.h>
#include <stdio.h>
#include <stdlib.h>

#include "host.h"

bool host_write_png(const char *path, const uint16_t *fb, int w, int h)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL)
        return false;
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop info = png ? png_create_info_struct(png) : NULL;
    uint8_t *row = malloc((size_t)w * 3);
    if (png == NULL || info == NULL || row == NULL || setjmp(png_jmpbuf(png)))
    {
        png_destroy_write_struct(&png, &info);
        free(row);
        fclose(f);
        return false;
    }
    png_init_io(png, f);
    png_set_IHDR(png, info, (png_uint_32)w, (png_uint_32)h, 8, PNG_COLOR_TYPE_RGB,
                 PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png, info);
    for (int y = 0; y < h; y++)
    {
        for (int x = 0; x < w; x++)
        {
            uint16_t c = fb[y * w + x];
            int r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
            // 5 -> 8 bits the way the DS LCD path expands them.
            row[3 * x + 0] = (uint8_t)((r << 3) | (r >> 2));
            row[3 * x + 1] = (uint8_t)((g << 3) | (g >> 2));
            row[3 * x + 2] = (uint8_t)((b << 3) | (b >> 2));
        }
        png_write_row(png, row);
    }
    png_write_end(png, NULL);
    png_destroy_write_struct(&png, &info);
    free(row);
    fclose(f);
    return true;
}
