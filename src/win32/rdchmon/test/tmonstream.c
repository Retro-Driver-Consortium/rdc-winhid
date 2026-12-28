/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "monstream.h"
#include "calib.h"

static void timing(void)
{
    struct mon_stream s = {0};
    rdch_u32 start = (rdch_u32)0xfffffff0UL;
    const void *owner = &s;

    mon_stream_start(&s, owner, 1, start);
    mon_stream_frame(&s, 2, start + 100);
    mon_stream_frame(&s, 2, start + 200);
    mon_stream_frame(&s, -1, start + 300);
    mon_stream_frame(&s, 2, start + 400);
    assert(mon_stream_running(&s) && s.consecutive == 1);
    mon_stream_frame(&s, 1, start + 450);
    assert(s.consecutive == 1);
    mon_stream_frame(&s, 2, start + 500);
    mon_stream_frame(&s, 2, start + 1999);
    assert(!mon_stream_running(&s) && s.state == RDCH_STREAM_VERIFIED);
    mon_stream_tick(&s, start + 31998);
    assert(s.owner == owner && s.id == 1);
    mon_stream_tick(&s, start + 31999);
    assert(!s.id && !s.owner);

    mon_stream_start(&s, owner, 2, 100);
    mon_stream_tick(&s, 2099);
    assert(mon_stream_running(&s));
    mon_stream_tick(&s, 2100);
    assert(s.id == 2 && s.state == RDCH_STREAM_NO_FRAMES);
    mon_stream_tick(&s, 32100);
    assert(!s.id);

    mon_stream_start(&s, owner, 3, 0);
    mon_stream_cancel(&s, 1);
    mon_stream_frame(&s, 2, 10);
    assert(s.state == RDCH_STREAM_CANCELLED && s.ended == 1);
    mon_stream_tick(&s, 30001);
    assert(!s.id);

    mon_stream_start(&s, owner, 4, 100);
    mon_stream_frame(&s, 2, 200);
    mon_stream_frame(&s, 2, 300);
    mon_stream_frame(&s, 2, 2100);
    assert(s.state == RDCH_STREAM_NO_FRAMES);

    mon_stream_start(&s, owner, 6, 100);
    mon_stream_detected(&s, 2099);
    assert(s.state == RDCH_STREAM_VERIFIED && s.ended == 2099);
    mon_stream_start(&s, owner, 7, 100);
    mon_stream_detected(&s, 2100);
    assert(s.state == RDCH_STREAM_NO_FRAMES);
    mon_stream_cancel(&s, 2200);

    mon_stream_start(&s, owner, 5, 100);
    mon_stream_port_busy(&s, 200);
    assert(s.state == RDCH_STREAM_PORT_BUSY && s.ended == 200);
    mon_stream_tick(&s, 30200);
    assert(!s.id);
}

static void decoders(void)
{
    static const tw_u8 frames[][10] = {
        {'U', 'T', 1, 0xff, 0x0f, 0xff, 0x0f, 0, 0, 0x70},
        {0xc0, 0x7f, 0x7f, 0x7f, 0x7f},
        {0xc0, 0x07, 0x7f, 0x07, 0x7f},
        {0x81, 0x7f, 0x7f, 0x7f, 0x7f}
    };
    tw_u8 bytes[10];
    struct tw_ser decoder;
    struct tw_frame frame;
    unsigned i, j, n;
    int decoded;

    for (i = 0; i < 4; ++i) {
        tw_ser_init(&decoder, (int)i + 1);
        n = i ? 5 : 10;
        memcpy(bytes, frames[i], n);
        if (i == 0) {
            bytes[9] = 0xaa;
            for (j = 0; j < 9; ++j) bytes[9] = (tw_u8)(bytes[9] + bytes[j]);
        }
        assert(mon_serial_byte(&decoder, 0, &frame) == -1);
        for (j = 0; j < n; ++j) {
            decoded = mon_serial_byte(&decoder, bytes[j], &frame);
            assert(decoded == (j + 1 == n ? 2 : 0));
        }
        assert(frame.n == 1 && frame.c[0].x == 65535 && frame.c[0].y == 65535);
    }
}

static void registry_readback(void)
{
    struct rdch_cal_record record, loaded;
    rdch_u8 expected[RDCH_CAL_BYTES], actual[RDCH_CAL_BYTES], seal[RDCH_SEAL_BYTES];

    memset(&record, 0, sizeof record);
    record.mode = 0;
    record.protocol = TW_SER_ELO;
    record.verified = 9600;
    record.revision = 1;
    assert(rdch_cal_encode(expected, sizeof expected, &record));
    assert(rdch_seal_encode(seal, expected));
    assert(mon_serial_start_record(&loaded, expected, sizeof expected, 0, TW_SER_ELO, 9600));
    assert(!mon_serial_start_record(&loaded, expected, sizeof expected, 1, TW_SER_ELO, 9600));
    assert(mon_serial_start_record(&loaded, seal, sizeof seal, 1, TW_SER_ELO, 9600));
    assert(!mon_serial_start_record(&loaded, seal, sizeof seal, 1, TW_SER_ELO, 19200));
    assert(!mon_serial_start_record(&loaded, seal, sizeof seal, 1, TW_SER_MTOUCH, 9600));
    assert(mon_serial_readback(seal, sizeof seal, expected, actual));
    assert(!memcmp(actual, expected, sizeof actual));
    assert(!mon_serial_readback(expected, sizeof expected, expected, actual));
    ++expected[60];
    assert(!mon_serial_readback(seal, sizeof seal, expected, actual));
    --expected[60];
    seal[RDCH_SEAL_BYTES - 1] ^= 1;
    assert(!mon_serial_readback(seal, sizeof seal, expected, actual));
}

static void wire(void)
{
    rdch_u8 p[RDCH_SERIAL_MESSAGE];
    struct rdch_pipe_request r;
    unsigned result, written, port, protocol;
    rdch_u32 baud;

    memset(p, 0, sizeof p);
    rdch_put32(p, 0x8d422050UL);
    rdch_put16(p + 4, 792);
    rdch_put16(p + 6, 796);
    assert(rdch_pipe_request(&r, p, 800) && r.length == 792 && r.capacity == 796 &&
           r.operation == 0x8d422050UL);
    assert(!rdch_pipe_request(&r, p, 801));
    assert(!rdch_pipe_request(&r, p, 799));
    assert(!rdch_pipe_request(&r, p, 7));
    rdch_put16(p + 6, 797);
    assert(!rdch_pipe_request(&r, p, 800));
    rdch_put16(p, 0);
    rdch_put16(p + 2, 796);
    assert(rdch_pipe_reply(p, 800, 796, &result, &written) && written == 796);
    assert(!rdch_pipe_reply(p, 800, 795, &result, &written));
    assert(!rdch_pipe_reply(p, 799, 796, &result, &written));
    assert(!rdch_pipe_reply(p, 801, 796, &result, &written));
    rdch_put16(p + 2, 795);
    assert(!rdch_pipe_reply(p, 800, 796, &result, &written));
    rdch_put16(p + 2, 796);
    rdch_put16(p, 4);
    assert(!rdch_pipe_reply(p, 800, 796, &result, &written));
    rdch_put16(p + 2, 0);
    assert(rdch_pipe_reply(p, 4, 0, &result, &written) && result == 4 && !written);

    assert(rdch_pipe_connection(1, 0, 1) == RDCH_PIPE_DROP);
    assert(rdch_pipe_connection(0, 0, 1) == RDCH_PIPE_ONE_SHOT);
    assert(rdch_pipe_connection(0, 1, 0) == RDCH_PIPE_ONE_SHOT);
    assert(rdch_pipe_connection(0, 1, 1) == RDCH_PIPE_KEEP);
    assert(rdch_pipe_activity(1, 0, 0));
    assert(!rdch_pipe_activity(0, 0, 0));
    assert(!rdch_pipe_activity(1, 3, 4));
    assert(!rdch_pipe_activity(1, (rdch_u32)-1, (rdch_u32)-1));
    assert(rdch_pipe_authority(1, 3, 3, 1));
    assert(!rdch_pipe_authority(1, 3, 3, 0));
    assert(!rdch_pipe_authority(0, 3, 3, 1));
    assert(rdch_pipe_server(0, 0, 0, 1));
    assert(rdch_pipe_server(1, 1, 1, 1));
    assert(!rdch_pipe_server(1, 1, 0, 1));
    assert(!rdch_pipe_server(1, 0, 0, 0));

    assert(rdch_serial_parse("COM256 penmount", &port, &protocol, &baud));
    assert(port == 256 && protocol == TW_SER_PENMOUNT && baud == 19200);
    assert(rdch_serial_parse("com1 19200 ELO ", &port, &protocol, &baud));
    assert(port == 1 && protocol == TW_SER_ELO && baud == 19200);
    assert(rdch_serial_parse("COM2 elo6b", &port, &protocol, &baud));
    assert(port == 2 && protocol == TW_SER_ELO6B && baud == 9600);
    assert(rdch_serial_parse("COM2 ELO4B", &port, &protocol, &baud) && protocol == TW_SER_ELO4B);
    assert(rdch_serial_parse("COM2 elo3b", &port, &protocol, &baud) && protocol == TW_SER_ELO3B);
    assert(rdch_serial_parse("COM2 penmount6000", &port, &protocol, &baud));
    assert(protocol == TW_SER_PM6000 && baud == 19200);
    assert(rdch_serial_parse("COM2 penmount3000", &port, &protocol, &baud));
    assert(protocol == TW_SER_PM3000 && baud == 38400);
    assert(rdch_serial_parse("COM2 9600 penmount3000", &port, &protocol, &baud) && baud == 9600);
    assert(!rdch_serial_parse("COM2 penmount300", &port, &protocol, &baud));
    assert(rdch_serial_parse("COM3 auto", &port, &protocol, &baud));
    assert(port == 3 && protocol == TW_SER_AUTO && baud == 9600);
    protocol = 9;
    assert(rdch_serial_parse("COM3", &port, &protocol, &baud) && protocol == TW_SER_AUTO && baud == 9600);
    assert(rdch_serial_parse("com3 19200 ", &port, &protocol, &baud) && protocol == TW_SER_AUTO &&
           baud == 19200);
    assert(rdch_serial_parse("COM3 19200 AUTO", &port, &protocol, &baud) && baud == 19200);
    assert(!rdch_serial_parse("COM3 aut", &port, &protocol, &baud));
    assert(!rdch_serial_parse("COM3 auto elo", &port, &protocol, &baud));
    assert(!rdch_serial_parse("COM3x", &port, &protocol, &baud));
    assert(!rdch_serial_parse("COM3 0 elo", &port, &protocol, &baud));
    assert(!rdch_serial_parse("COM257 mtouch", &port, &protocol, &baud));
    assert(!rdch_serial_parse("COM3 9600egalax", &port, &protocol, &baud));
}

int main(void)
{
    timing();
    decoders();
    wire();
    registry_readback();
    puts("PASS serial stream timing, decoders, framing and authority");
    return 0;
}
