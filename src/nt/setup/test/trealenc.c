/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <string.h>
#include "realenc.h"

int main(void)
{
    static const char hidi[] =
        "\1\1\1HID over I2C Device (RDC)\0Pointer Port\0"
        "System32\\drivers\\rdchidi.sys\0plati2c\0";
    static const char no_dependencies[] = "\4\1\1Display\0Group\0Image\0\0";
    struct real_service_data service = {
        1, 1, 1, "HID over I2C Device (RDC)", "Pointer Port",
        "System32\\drivers\\rdchidi.sys", "plati2c\0"
    };
    struct real_service_data decoded;
    struct setup_snapshot snapshot;
    char long_name[SETUP_DATA + 1];

    assert(real_encode_service(&snapshot, &service));
    assert(snapshot.type == SETUP_SERVICE_DATA && snapshot.presence == STATE_PRESENT);
    assert(snapshot.length == sizeof(hidi) && !memcmp(snapshot.bytes, hidi, sizeof(hidi)));
    assert(real_decode_service(&snapshot, &decoded));
    assert(decoded.start == 1 && decoded.type == 1 && decoded.error == 1);
    assert(!strcmp(decoded.display, service.display) && !strcmp(decoded.group, service.group));
    assert(!strcmp(decoded.image, service.image) && !strcmp(decoded.dependencies, "plati2c"));
    --snapshot.length;
    assert(!real_decode_service(&snapshot, &decoded));

    service.start = 4;
    service.display = "Display";
    service.group = "Group";
    service.image = "Image";
    service.dependencies = "";
    assert(real_encode_service(&snapshot, &service));
    assert(snapshot.length == sizeof(no_dependencies));
    assert(!memcmp(snapshot.bytes, no_dependencies, sizeof(no_dependencies)));
    assert(real_decode_service(&snapshot, &decoded));
    assert(!decoded.dependencies[0] && !decoded.dependencies[1]);
    ++snapshot.length;
    assert(!real_decode_service(&snapshot, &decoded));

    service.dependencies = "one\0+two\0";
    assert(real_encode_service(&snapshot, &service));
    assert(real_decode_service(&snapshot, &decoded));
    assert(!memcmp(decoded.dependencies, "one\0+two\0", sizeof("one\0+two\0")));

    memset(long_name, 'x', sizeof(long_name) - 1);
    long_name[sizeof(long_name) - 1] = 0;
    service.display = long_name;
    assert(!real_encode_service(&snapshot, &service));
    assert(snapshot.presence == STATE_UNKNOWN);

    real_encode_dword(&snapshot, 0x78563412UL);
    assert(snapshot.presence == STATE_PRESENT && snapshot.type == SETUP_DWORD);
    assert(snapshot.length == 4 && !memcmp(snapshot.bytes, "\x12\x34\x56\x78", 4));
    return 0;
}
