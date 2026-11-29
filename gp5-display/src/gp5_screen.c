#include "../include/gp5_screen.h"
#include "../include/gp5_protocol.h"

#include <errno.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/display.h>

#define SCREEN_WIDTH 128U
#define SCREEN_HEIGHT 32U
#define SCREEN_BUFFER_SIZE (SCREEN_WIDTH * SCREEN_HEIGHT / 8U)
#define STATUS_LENGTH 21U
#define NAME_LENGTH 12U

static const struct device *screen_device;
static uint8_t pixels[SCREEN_BUFFER_SIZE];
static bool screen_ready;
static uint8_t screen_info;
static bool previous_valid;
static char previous_status[STATUS_LENGTH + 1U];
static char previous_name[GP5_NAME_LENGTH + 1U];

struct glyph {
    char character;
    uint8_t columns[5];
};

static const struct glyph font[] = {
    {' ', {0x00, 0x00, 0x00, 0x00, 0x00}},
    {'!', {0x00, 0x00, 0x5f, 0x00, 0x00}},
    {'-', {0x08, 0x08, 0x08, 0x08, 0x08}},
    {'.', {0x00, 0x60, 0x60, 0x00, 0x00}},
    {'/', {0x20, 0x10, 0x08, 0x04, 0x02}},
    {':', {0x00, 0x36, 0x36, 0x00, 0x00}},
    {'0', {0x3e, 0x51, 0x49, 0x45, 0x3e}},
    {'1', {0x00, 0x42, 0x7f, 0x40, 0x00}},
    {'2', {0x42, 0x61, 0x51, 0x49, 0x46}},
    {'3', {0x21, 0x41, 0x45, 0x4b, 0x31}},
    {'4', {0x18, 0x14, 0x12, 0x7f, 0x10}},
    {'5', {0x27, 0x45, 0x45, 0x45, 0x39}},
    {'6', {0x3c, 0x4a, 0x49, 0x49, 0x30}},
    {'7', {0x01, 0x71, 0x09, 0x05, 0x03}},
    {'8', {0x36, 0x49, 0x49, 0x49, 0x36}},
    {'9', {0x06, 0x49, 0x49, 0x29, 0x1e}},
    {'?', {0x02, 0x01, 0x51, 0x09, 0x06}},
    {'A', {0x7e, 0x11, 0x11, 0x11, 0x7e}},
    {'B', {0x7f, 0x49, 0x49, 0x49, 0x36}},
    {'C', {0x3e, 0x41, 0x41, 0x41, 0x22}},
    {'D', {0x7f, 0x41, 0x41, 0x22, 0x1c}},
    {'E', {0x7f, 0x49, 0x49, 0x49, 0x41}},
    {'F', {0x7f, 0x09, 0x09, 0x09, 0x01}},
    {'G', {0x3e, 0x41, 0x49, 0x49, 0x7a}},
    {'H', {0x7f, 0x08, 0x08, 0x08, 0x7f}},
    {'I', {0x00, 0x41, 0x7f, 0x41, 0x00}},
    {'J', {0x20, 0x40, 0x41, 0x3f, 0x01}},
    {'K', {0x7f, 0x08, 0x14, 0x22, 0x41}},
    {'L', {0x7f, 0x40, 0x40, 0x40, 0x40}},
    {'M', {0x7f, 0x02, 0x0c, 0x02, 0x7f}},
    {'N', {0x7f, 0x04, 0x08, 0x10, 0x7f}},
    {'O', {0x3e, 0x41, 0x41, 0x41, 0x3e}},
    {'P', {0x7f, 0x09, 0x09, 0x09, 0x06}},
    {'Q', {0x3e, 0x41, 0x51, 0x21, 0x5e}},
    {'R', {0x7f, 0x09, 0x19, 0x29, 0x46}},
    {'S', {0x46, 0x49, 0x49, 0x49, 0x31}},
    {'T', {0x01, 0x01, 0x7f, 0x01, 0x01}},
    {'U', {0x3f, 0x40, 0x40, 0x40, 0x3f}},
    {'V', {0x1f, 0x20, 0x40, 0x20, 0x1f}},
    {'W', {0x3f, 0x40, 0x38, 0x40, 0x3f}},
    {'X', {0x63, 0x14, 0x08, 0x14, 0x63}},
    {'Y', {0x07, 0x08, 0x70, 0x08, 0x07}},
    {'Z', {0x61, 0x51, 0x49, 0x45, 0x43}},
};

static const uint8_t *glyph_columns(char character)
{
    if (character >= 'a' && character <= 'z') {
        character = (char)(character - 'a' + 'A');
    }

    for (size_t i = 0; i < sizeof(font) / sizeof(font[0]); ++i) {
        if (font[i].character == character) {
            return font[i].columns;
        }
    }
    return font[sizeof(font) / sizeof(font[0]) - 1U].columns;
}

static void set_pixel(unsigned x, unsigned y)
{
    size_t byte = (size_t)(y / 8U) * SCREEN_WIDTH + x;
    unsigned bit = y % 8U;
    if ((screen_info & SCREEN_INFO_MONO_MSB_FIRST) != 0U) {
        bit = 7U - bit;
    }
    pixels[byte] |= (uint8_t)(1U << bit);
}

static void draw_text(const char *text, unsigned x, unsigned y, unsigned scale,
                      unsigned max_characters)
{
    for (unsigned character_index = 0;
         character_index < max_characters && text[character_index] != '\0';
         ++character_index) {
        const uint8_t *columns = glyph_columns(text[character_index]);
        for (unsigned column = 0; column < 5U; ++column) {
            for (unsigned row = 0; row < 7U; ++row) {
                if ((columns[column] & (1U << row)) == 0U) {
                    continue;
                }
                for (unsigned dx = 0; dx < scale; ++dx) {
                    for (unsigned dy = 0; dy < scale; ++dy) {
                        unsigned px = x + character_index * 6U * scale +
                                      column * scale + dx;
                        unsigned py = y + row * scale + dy;
                        if (px < SCREEN_WIDTH && py < SCREEN_HEIGHT) {
                            set_pixel(px, py);
                        }
                    }
                }
            }
        }
    }
}

static void copy_bounded(char *destination, size_t destination_size,
                         const char *source)
{
    size_t length = 0;
    if (source != NULL) {
        while (length + 1U < destination_size && source[length] != '\0') {
            destination[length] = source[length];
            ++length;
        }
    }
    destination[length] = '\0';
}

bool gp5_screen_available(void)
{
    return screen_ready;
}

int gp5_screen_init(void)
{
#if DT_HAS_CHOSEN(zephyr_display)
    screen_device = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
    if (!device_is_ready(screen_device)) {
        return -ENODEV;
    }

    struct display_capabilities capabilities;
    display_get_capabilities(screen_device, &capabilities);
    if (capabilities.x_resolution != SCREEN_WIDTH ||
        capabilities.y_resolution != SCREEN_HEIGHT ||
        (capabilities.supported_pixel_formats & PIXEL_FORMAT_MONO01) == 0U ||
        (capabilities.screen_info & SCREEN_INFO_MONO_VTILED) == 0U) {
        return -ENOTSUP;
    }
    screen_info = capabilities.screen_info;

    int err = display_set_pixel_format(screen_device, PIXEL_FORMAT_MONO01);
    if (err != 0) {
        return err;
    }
    err = display_blanking_off(screen_device);
    if (err != 0) {
        return err;
    }
    screen_ready = true;
    return 0;
#else
    return -ENODEV;
#endif
}

int gp5_screen_render(const char *status, const char *name)
{
    if (!screen_ready) {
        return -ENODEV;
    }

    char bounded_status[STATUS_LENGTH + 1U];
    char bounded_name[GP5_NAME_LENGTH + 1U];
    copy_bounded(bounded_status, sizeof(bounded_status), status);
    gp5_sanitize_name(name, bounded_name);
    if (previous_valid && strcmp(previous_status, bounded_status) == 0 &&
        strcmp(previous_name, bounded_name) == 0) {
        return 0;
    }

    memset(pixels, 0, sizeof(pixels));
    draw_text(bounded_status, 0, 0, 1, STATUS_LENGTH);
    if (bounded_name[0] != '\0') {
        unsigned visible = (unsigned)strlen(bounded_name);
        if (visible > NAME_LENGTH) {
            visible = NAME_LENGTH;
        }
        unsigned x = bounded_status[0] == '\0'
                         ? (SCREEN_WIDTH - (visible * 12U - 2U)) / 2U
                         : 0U;
        draw_text(bounded_name, x, 9, 2, visible);
    }

    struct display_buffer_descriptor descriptor = {
        .buf_size = sizeof(pixels),
        .width = SCREEN_WIDTH,
        .height = SCREEN_HEIGHT,
        .pitch = SCREEN_WIDTH,
    };
    int err = display_write(screen_device, 0, 0, &descriptor, pixels);
    if (err != 0) {
        previous_valid = false;
        return err;
    }

    memcpy(previous_status, bounded_status, sizeof(previous_status));
    memcpy(previous_name, bounded_name, sizeof(previous_name));
    previous_valid = true;
    return 0;
}
