/* ctypes entry points for tests/test_screen.py: drive the screen editor model
 * the same way the ROM oracle is driven. */
#include <string.h>
#include "../src/core/screen.h"

int shim_size(void) { return (int)sizeof(screen_t); }

void shim_init(screen_t *s) { screen_init(s); }

void shim_write(screen_t *s, const unsigned char *buf, int n)
{
    screen_write(s, buf, (size_t)n);
}

void shim_poke(screen_t *s, int addr, int v) { screen_poke(s, (uint16_t)addr, (uint8_t)v); }

/* out: lo[0x300], screen[506], colour[506], $9005. Returns the stray count. */
int shim_dump(const screen_t *s, unsigned char *out)
{
    memcpy(out, s->lo, sizeof s->lo);
    memcpy(out + 0x300, screen_chars(s), SCR_SIZE);
    memcpy(out + 0x300 + SCR_SIZE, screen_colours(s), SCR_SIZE);
    out[0x300 + 2 * SCR_SIZE] = screen_peek(s, SCR_VIC_CHARSET);
    return (int)s->stray;
}
