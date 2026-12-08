#include "display_rlcd.h"

#include <string.h>

void st7305_canvas_init(display_canvas_t *c, uint8_t *buf, size_t buf_size)
{
    if (c == NULL) {
        return;
    }
    c->buf = buf;
    c->buf_size = (buf != NULL && buf_size >= DISPLAY_FB_SIZE) ? DISPLAY_FB_SIZE : 0U;
    c->width = DISPLAY_WIDTH;
    c->height = DISPLAY_HEIGHT;
    c->dirty = false;
}

void st7305_canvas_clear(display_canvas_t *c, uint8_t fill_byte)
{
    if (c == NULL || c->buf == NULL || c->buf_size < DISPLAY_FB_SIZE) {
        return;
    }
    memset(c->buf, fill_byte, DISPLAY_FB_SIZE);
    c->dirty = true;
}

void st7305_canvas_set_pixel(display_canvas_t *c, int32_t x, int32_t y, uint8_t color)
{
    if (c == NULL || c->buf == NULL || c->buf_size < DISPLAY_FB_SIZE) {
        return;
    }
    if (x < 0 || y < 0 || x >= (int32_t)DISPLAY_WIDTH || y >= (int32_t)DISPLAY_HEIGHT) {
        return;
    }

    uint16_t ux = (uint16_t)x;
    uint16_t uy = (uint16_t)y;

    /* Osptek ST7305 4.2" landscape 400x300 2x4 pixel packing */
    uint16_t byte_x = (uint16_t)(ux >> 1U);
    uint16_t inv_y = (uint16_t)((DISPLAY_HEIGHT - 1U) - uy);
    uint16_t block_y = (uint16_t)(inv_y >> 2U);
    uint32_t idx = (uint32_t)byte_x * DISPLAY_DATA_HEIGHT + block_y;

    uint8_t local_x = (uint8_t)(ux & 1U);
    uint8_t local_y = (uint8_t)(inv_y & 3U);
    uint8_t bit = (uint8_t)(7U - ((local_y << 1U) | local_x));
    uint8_t mask = (uint8_t)(1U << bit);

    if (color != DISPLAY_COLOR_WHITE) {
        c->buf[idx] |= mask;
    } else {
        c->buf[idx] &= (uint8_t)(~mask);
    }
    c->dirty = true;
}

uint8_t st7305_canvas_get_pixel(const display_canvas_t *c, int32_t x, int32_t y)
{
    if (c == NULL || c->buf == NULL || c->buf_size < DISPLAY_FB_SIZE) {
        return DISPLAY_COLOR_WHITE;
    }
    if (x < 0 || y < 0 || x >= (int32_t)DISPLAY_WIDTH || y >= (int32_t)DISPLAY_HEIGHT) {
        return DISPLAY_COLOR_WHITE;
    }

    uint16_t ux = (uint16_t)x;
    uint16_t uy = (uint16_t)y;

    uint16_t byte_x = (uint16_t)(ux >> 1U);
    uint16_t inv_y = (uint16_t)((DISPLAY_HEIGHT - 1U) - uy);
    uint16_t block_y = (uint16_t)(inv_y >> 2U);
    uint32_t idx = (uint32_t)byte_x * DISPLAY_DATA_HEIGHT + block_y;

    uint8_t local_x = (uint8_t)(ux & 1U);
    uint8_t local_y = (uint8_t)(inv_y & 3U);
    uint8_t bit = (uint8_t)(7U - ((local_y << 1U) | local_x));

    return ((c->buf[idx] >> bit) & 1U) ? DISPLAY_COLOR_BLACK : DISPLAY_COLOR_WHITE;
}

void st7305_canvas_fill_rect(display_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h, uint8_t color)
{
    if (c == NULL || c->buf == NULL || c->buf_size < DISPLAY_FB_SIZE || w <= 0 || h <= 0) {
        return;
    }

    int32_t x0 = (x < 0) ? 0 : x;
    int32_t y0 = (y < 0) ? 0 : y;
    int32_t x1 = x + w;
    int32_t y1 = y + h;
    if (x1 > (int32_t)DISPLAY_WIDTH) {
        x1 = (int32_t)DISPLAY_WIDTH;
    }
    if (y1 > (int32_t)DISPLAY_HEIGHT) {
        y1 = (int32_t)DISPLAY_HEIGHT;
    }
    if (x0 >= x1 || y0 >= y1) {
        return;
    }

    for (int32_t py = y0; py < y1; ++py) {
        for (int32_t px = x0; px < x1; ++px) {
            st7305_canvas_set_pixel(c, px, py, color);
        }
    }
}

void st7305_canvas_invert_rect(display_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h)
{
    if (c == NULL || c->buf == NULL || c->buf_size < DISPLAY_FB_SIZE || w <= 0 || h <= 0) {
        return;
    }

    int32_t x0 = (x < 0) ? 0 : x;
    int32_t y0 = (y < 0) ? 0 : y;
    int32_t x1 = x + w;
    int32_t y1 = y + h;
    if (x1 > (int32_t)DISPLAY_WIDTH) {
        x1 = (int32_t)DISPLAY_WIDTH;
    }
    if (y1 > (int32_t)DISPLAY_HEIGHT) {
        y1 = (int32_t)DISPLAY_HEIGHT;
    }
    if (x0 >= x1 || y0 >= y1) {
        return;
    }

    for (int32_t py = y0; py < y1; ++py) {
        for (int32_t px = x0; px < x1; ++px) {
            uint8_t cur = st7305_canvas_get_pixel(c, px, py);
            st7305_canvas_set_pixel(c, px, py, (cur == DISPLAY_COLOR_WHITE) ? DISPLAY_COLOR_BLACK : DISPLAY_COLOR_WHITE);
        }
    }
}
