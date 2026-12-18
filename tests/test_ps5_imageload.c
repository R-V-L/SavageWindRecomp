// PS5 rt_save_png encodes in memory and writes through the storage broker's relative path.
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "../runtime/imageload.h"
#include "ps5_storage_mock.h"

int main(void) {
    unsigned char rgba[2 * 2 * 4];
    for (int i = 0; i < 2 * 2 * 4; i++) rgba[i] = (unsigned char)(i * 17);
    rgba[3] = 0;  // alpha is forced opaque by rt_save_png

    ps5_mock_reset();
    assert(rt_save_png("screenshots/frame.png", rgba, 2, 2));

    const Ps5MockCall *call = ps5_mock_find(PS5_MOCK_REPLACE, "screenshots/frame.png");
    assert(call && call->len > 8);
    static const unsigned char png_magic[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    assert(!memcmp(call->data, png_magic, sizeof png_magic));
    assert(ps5_mock_calls() == 1);

    ps5_mock_reset();
    assert(!rt_save_png("screenshots/bad.png", rgba, 0, 2));
    assert(ps5_mock_calls() == 0);

    puts("ps5 imageload storage test passed");
    return 0;
}
