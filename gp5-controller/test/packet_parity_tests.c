#include "../src/preset.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    assert(sizeof(Presets) / sizeof(Presets[0]) == 100);
    for (unsigned i = 0; i < 100; ++i) {
        uint8_t packet[GP5_PACKET_SIZE];
        assert(gp5_packet((uint8_t)i, packet));
        if (memcmp(packet, Presets[i], sizeof(packet)) != 0) {
            fprintf(stderr, "Preset %u differs from ESP32 reference\n", i);
            return 1;
        }
    }
    puts("PASS: all 100 packets match the ESP32 reference");
    return 0;
}
