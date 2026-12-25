#include "damage_renderer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static void write_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFF);
    p[1] = (uint8_t)((v >> 16) & 0xFF);
    p[2] = (uint8_t)((v >> 8) & 0xFF);
    p[3] = (uint8_t)(v & 0xFF);
}

static int write_chunk(FILE *f, const char type[4], const uint8_t *data, uint32_t len) {
    uint8_t hdr[8];
    write_be32(hdr, len);
    memcpy(hdr + 4, type, 4);
    if (fwrite(hdr, 1, 8, f) != 8) return -1;
    if (len > 0 && fwrite(data, 1, len, f) != len) return -1;

    uLong crc = crc32(0L, Z_NULL, 0);
    crc = crc32(crc, (const Bytef *)type, 4);
    if (len > 0) crc = crc32(crc, (const Bytef *)data, len);

    uint8_t crc_be[4];
    write_be32(crc_be, (uint32_t)crc);
    if (fwrite(crc_be, 1, 4, f) != 4) return -1;
    return 0;
}

int sc_write_bgra_png(const char *path, const uint8_t *bgra, int width, int height) {
    if (!path || !bgra || width <= 0 || height <= 0) return -1;

    size_t row_bytes = 1 + (size_t)width * 4;
    size_t raw_size = row_bytes * (size_t)height;
    uint8_t *raw = (uint8_t *)malloc(raw_size);
    if (!raw) return -1;

    for (int y = 0; y < height; y++) {
        uint8_t *dst = raw + (size_t)y * row_bytes;
        const uint8_t *src = bgra + (size_t)y * (size_t)width * 4;
        dst[0] = 0; /* filter: None */
        for (int x = 0; x < width; x++) {
            uint8_t b = src[x * 4 + 0];
            uint8_t g = src[x * 4 + 1];
            uint8_t r = src[x * 4 + 2];
            uint8_t a = src[x * 4 + 3];
            /* Un-premultiply for standard PNG RGBA */
            if (a > 0 && a < 255) {
                int ur = (r * 255 + a / 2) / a;
                int ug = (g * 255 + a / 2) / a;
                int ub = (b * 255 + a / 2) / a;
                r = (uint8_t)(ur > 255 ? 255 : ur);
                g = (uint8_t)(ug > 255 ? 255 : ug);
                b = (uint8_t)(ub > 255 ? 255 : ub);
            }
            dst[1 + x * 4 + 0] = r;
            dst[1 + x * 4 + 1] = g;
            dst[1 + x * 4 + 2] = b;
            dst[1 + x * 4 + 3] = a;
        }
    }

    uLongf comp_bound = compressBound((uLong)raw_size);
    uint8_t *comp = (uint8_t *)malloc((size_t)comp_bound);
    if (!comp) {
        free(raw);
        return -1;
    }

    int zrc = compress2(comp, &comp_bound, raw, (uLong)raw_size, 6);
    free(raw);
    if (zrc != Z_OK) {
        free(comp);
        return -1;
    }

    FILE *f = fopen(path, "wb");
    if (!f) {
        free(comp);
        return -1;
    }

    static const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    int err = (fwrite(sig, 1, 8, f) != 8) ? -1 : 0;

    uint8_t ihdr[13];
    write_be32(ihdr + 0, (uint32_t)width);
    write_be32(ihdr + 4, (uint32_t)height);
    ihdr[8] = 8;  /* bit depth */
    ihdr[9] = 6;  /* RGBA */
    ihdr[10] = 0; /* deflate */
    ihdr[11] = 0; /* standard filter */
    ihdr[12] = 0; /* non-interlaced */

    if (!err) err = write_chunk(f, "IHDR", ihdr, 13);
    if (!err) err = write_chunk(f, "IDAT", comp, (uint32_t)comp_bound);
    if (!err) err = write_chunk(f, "IEND", NULL, 0);

    fclose(f);
    free(comp);
    return err;
}
