/* Captured AB13X USB Audio 001f:0b21 configuration (no serial or strings).
 * https://github.com/iodn/android-ir-blaster/issues/73#issuecomment-4286112258 */
static const uint8_t ab13x[] = {
    0x09, 0x02, 0xda, 0x00, 0x04, 0x01, 0x00, 0x80, 0x32,
    0x09, 0x04, 0x00, 0x00, 0x00, 0x01, 0x01, 0x00, 0x00,
    0x0a, 0x24, 0x01, 0x00, 0x01, 0x47, 0x00, 0x02, 0x01, 0x02,
    0x0c, 0x24, 0x02, 0x01, 0x01, 0x01, 0x00, 0x02, 0x03, 0x00, 0x00, 0x00,
    0x0a, 0x24, 0x06, 0x02, 0x01, 0x01, 0x03, 0x00, 0x00, 0x00,
    0x09, 0x24, 0x03, 0x03, 0x01, 0x03, 0x00, 0x02, 0x00,
    0x0c, 0x24, 0x02, 0x04, 0x01, 0x02, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
    0x09, 0x24, 0x06, 0x05, 0x04, 0x01, 0x03, 0x00, 0x00,
    0x09, 0x24, 0x03, 0x06, 0x01, 0x01, 0x00, 0x05, 0x00,
    0x09, 0x04, 0x01, 0x00, 0x00, 0x01, 0x02, 0x00, 0x00,
    0x09, 0x04, 0x01, 0x01, 0x01, 0x01, 0x02, 0x00, 0x00,
    0x07, 0x24, 0x01, 0x01, 0x01, 0x01, 0x00,
    0x0b, 0x24, 0x02, 0x01, 0x02, 0x02, 0x10, 0x01, 0x80, 0xbb, 0x00,
    0x09, 0x05, 0x03, 0x09, 0x80, 0x01, 0x01, 0x00, 0x00,
    0x07, 0x25, 0x01, 0x01, 0x01, 0x01, 0x00,
    0x09, 0x04, 0x02, 0x00, 0x00, 0x01, 0x02, 0x00, 0x00,
    0x09, 0x04, 0x02, 0x01, 0x01, 0x01, 0x02, 0x00, 0x00,
    0x07, 0x24, 0x01, 0x06, 0x01, 0x01, 0x00,
    0x0b, 0x24, 0x02, 0x01, 0x01, 0x02, 0x10, 0x01, 0x80, 0xbb, 0x00,
    0x09, 0x05, 0x83, 0x05, 0xd0, 0x00, 0x01, 0x00, 0x00,
    0x07, 0x25, 0x01, 0x01, 0x00, 0x00, 0x00,
    0x09, 0x04, 0x03, 0x00, 0x01, 0x03, 0x00, 0x00, 0x00,
    0x09, 0x21, 0x01, 0x02, 0x00, 0x01, 0x22, 0x21, 0x00,
    0x07, 0x05, 0x82, 0x03, 0x10, 0x00, 0x01,
};

/* Complete the driver's actual control transfers in memory. An unexpected
 * request (including one to the microphone or HID) fails the test. */
static const uint8_t *config;
static uint16_t vid, pid;
static unsigned config_len, alt, muted, volume, writes, rate_requests;
static bool refuse_controls, with_hub, detached;
static unsigned powered, reset_ports, ticks;
static bool late_attach;

static void service_usb(void)
{
    ++ticks;
    if (late_attach) {
        if (ticks == 109) U(OTGCSR) &= ~CSR_B_HNP_EN;
        if (ticks >= 320 && (U(OTGCSR) & CSR_B_HNP_EN)) U(OTGCSR) &= ~CSR_ROLE_DEV;
    }
    if (U(USBCMD) & CMD_PSE) U(USBSTS) |= STS_PSS;
    else U(USBSTS) &= ~STS_PSS;
    if (!(U(USBCMD) & CMD_ASE)) {
        U(USBSTS) &= ~STS_ASS;
        return;
    }
    U(USBSTS) |= STS_ASS;
    if (!(S.qtd[2].token & 0x80)) return;
    const uint8_t *p = S.setup_buf;
    unsigned value = p[2] | p[3] << 8, index = p[4] | p[5] << 8, len = p[6] | p[7] << 8;
    uint8_t *buf = S.data_buf;
    bool stall = false;
    bool hub = with_hub && !S.dev.tt_port;
    if (with_hub && S.dev.tt_port && p[0] != 0xa3) {
        assert(S.qh->info2 == ((1u << 30) | (1u << 11) | (1u << 16) | (S.dev.tt_port << 23)));
        assert((S.qh->info1 & 127) == S.dev.addr);
    }
    switch (p[0] << 8 | p[1]) {
    case 0xa006:
        assert(hub && value == 0x2900 && len == 15);
        buf[0] = 9; buf[1] = 0x29; buf[2] = 2; buf[5] = 10;
        break;
    case 0x2303:
        assert(hub && (index == 1 || index == 2));
        if (value == 8) powered |= 1u << index;
        else { assert(value == 4 && powered == 6); reset_ports |= 1u << index; }
        break;
    case 0x2301: assert(hub && (value == 16 || value == 20 || value == 1)); break;
    case 0xa300:
        assert(with_hub && len == 4 && (S.qh->info1 & 127) == 1 && S.qh->info2 == (1u << 30));
        buf[0] = detached ? 0 : (reset_ports & (1u << index)) ? 3 : 1;
        if (reset_ports & (1u << index)) buf[2] = 16;
        buf[1] = 1;    /* powered, full speed */
        break;
    case 0x8006:
        if (value == 0x100) {
            const uint8_t dev[] = {18,1,0,2,0,0,0,64,vid,vid >> 8,pid,pid >> 8,0,1,0,0,0,1};
            assert(len <= sizeof dev);
            memcpy(buf, dev, len);
            if (hub) {
                buf[4] = 9;
                if (len == 18) { buf[8] = 0x86; buf[9] = 0x1a; buf[10] = 0x98; buf[11] = 0x80; }
            }
        } else if (hub || S.dev.tt_port == 1) {
            /* The first port contains a non-audio device. */
            uint8_t other[] = {9,2,25,0,1,1,0,0x80,50, 9,4,0,0,1,hub ? 9 : 3,0,0,0, 7,5,0x81,3,1,0,1};
            assert(len <= sizeof other);
            memcpy(buf, other, len);
        } else {
            assert(value == 0x200 && len <= config_len);
            memcpy(buf, config, len);
        }
        break;
    case 0x0005: assert(value == 1 + S.dev.tt_port); break;
    case 0x0009: assert(value == 1); break;
    case 0x010b: assert(index == S.st.iface); alt = value; break;
    case 0x810a: assert(index == S.st.iface); buf[0] = alt; break;
    case 0x2201:
        assert(index == 1 && len == 3 && value == 0x100);
        ++rate_requests;
        stall = refuse_controls;
        break;
    case 0xa281:
        assert(index == 1 && len == 3 && value == 0x100);
        buf[0] = 0x80; buf[1] = 0xbb; buf[2] = 0;
        break;
    case 0xa181: case 0xa182: case 0xa183: case 0xa184:
        assert(index == 0x200);
        stall = refuse_controls;
        if (value == 0x100) {
            assert(len == 1 && p[1] == 0x81);
            buf[0] = muted;
        } else {
            assert(value == 0x200 && len == 2);
            unsigned response[] = {volume, 0xc000, 0, 0x100};
            unsigned v = response[p[1] - 0x81];
            buf[0] = v; buf[1] = v >> 8;
        }
        break;
    case 0x2101:
        assert(index == 0x200 && !refuse_controls);
        if (value == 0x100 && len == 1) muted = buf[0];
        else { assert(value == 0x200 && len == 2); volume = buf[0] | buf[1] << 8; }
        ++writes;
        break;
    default: assert(0);
    }
    S.qtd[1].token = 0;
    S.qtd[2].token = stall ? 0x40 : 0;
}

static void connect_usb(const uint8_t *cfg, unsigned n)
{
    static Qh qh;
    static Qtd qtd[3];
    static uint8_t setup[8], data[4096];
    char error[128];
    memset(&S, 0, sizeof S);
    S.qh = &qh; S.qtd = qtd; S.data_buf = data; S.setup_buf = setup;
    S.kind = UA_USB;
    config = cfg; config_len = n;
    alt = writes = rate_requests = 0;
    assert(enumerate(error, sizeof error));
    assert(alt == 1);
}

static unsigned fill_packet(void *ctx, int16_t *lr, unsigned frames, UaTag *tag)
{
    assert(frames == 48);
    for (unsigned i = 0; i < frames; ++i) {
        lr[2 * i] = 1234;
        lr[2 * i + 1] = -1234;
    }
    return frames;
}

static void test_ab13x(void)
{
    /* The log shows B_HNP_EN clearing while the controller stays in
     * device mode. Simulate an adapter that attaches on the retry. */
    late_attach = true;
    U(OTGCSR) = CSR_ROLE_DEV | CSR_B_BUS_REQ | CSR_B_HNP_EN;
    assert(wait_hnp(900) && role_host() && ticks == 320);
    late_attach = false;
    U(OTGCSR) = CSR_ROLE_DEV;
    U(OTGISR) = ISR_OVD;
    assert(!wait_hnp(900));
    U(OTGCSR) = U(OTGISR) = 0;

    vid = 0x001f; pid = 0x0b21;
    muted = 1; volume = 0x8000;
    connect_usb(ab13x, sizeof ab13x);
    assert(S.info.uac == 1 && S.st.iface == 1 && S.st.ep == 3 && S.st.maxpkt == 384);
    assert(S.st.channels == 2 && S.st.subslot == 2 && S.st.sync == 2);
    assert(S.st.feature == 2 && S.st.mute == 1 && S.st.volume == 1);
    assert(!muted && volume == 0xf400 && writes == 2);
    assert(ua_rate() == 48000 && ua_supports_rate(48000));
    assert(!ua_set_rate(44100) && !ua_set_rate(96000) && !rate_requests);

    /* A game left the device on the idle alternate setting. */
    U(PORTSC) = PO_CONN | PO_EN;
    S.seen = hw_ms() - ALONE_MS;
    alt = 0; muted = 1;
    assert(as_it_was() && alt == 1 && !muted && writes == 3);

    /* A 384-byte endpoint still takes just 192 bytes per millisecond. */
    static uint32_t flist[FLISTN];
    static Itd packet;
    static uint8_t pcm[PKT];
    S.flist = flist; S.itds = &packet; S.pkts = pcm;
    assert(ua_start() && ua_pump(fill_packet, NULL, 40, 48));
    assert(S.next == 1 && (packet.transaction[0] >> 16) == 0x80c0);
    assert(((packet.buffer[0] >> 8) & 15) == 3);
    assert(!memcmp(pcm, scratch, 192));
    ua_stop();

    /* Model a microphone-first adapter with a different playback interface. */
    uint8_t reversed[sizeof ab13x];
    memcpy(reversed, ab13x, sizeof reversed);
    /* Two 52-byte AudioStreaming blocks follow the 89-byte control section. */
    memcpy(reversed + 89, ab13x + 141, 52);
    memcpy(reversed + 141, ab13x + 89, 52);
    for (unsigned i = 0; i < sizeof reversed; i += reversed[i])
        if (reversed[i+1] == 4 && reversed[i+5] == 1 && reversed[i+6] == 2)
            reversed[i+2] = 3 - reversed[i+2];
    vid = 0x0020;
    connect_usb(reversed, sizeof reversed);
    assert(S.st.iface == 2 && S.st.ep == 3 && !writes && volume == 0xf400);
    vid = 0x1024; pid = 0x3d0d;
    refuse_controls = true;
    connect_usb(ab13x, sizeof ab13x);
    assert(ua_rate() == 48000 && !writes);

    /* Multirate UAC1: SET_CUR stalls but the endpoint reports 48 kHz. */
    uint8_t multi[sizeof uac1];
    memcpy(multi, uac1, sizeof multi);
    multi[2] = sizeof multi;
    connect_usb(multi, sizeof multi);
    assert(rate_requests == 1 && ua_rate() == 48000 && !writes);
    refuse_controls = false;
    assert(ua_set_rate(44100) && ua_rate() == 44100 && rate_requests == 2);

    /* No usable playback if the packet is too small, even if a mic
     * and an interrupt endpoint are present. */
    Stream small = {0};
    reversed[141 + 9 + 9 + 7 + 11 + 4] = 100;
    reversed[141 + 9 + 9 + 7 + 11 + 5] = 0;
    parse_config(reversed, sizeof reversed, &small);
    assert(!small.valid);

    Stream best = {0};
    parse_config(uac2, sizeof uac2, &best);
    assert(best.valid && best.proto == 0x20 && best.clock == 9 && !best.feature);
    /* High-speed 1a86:8098 as seen by nTune, full-speed child on port 2. */
    with_hub = true;
    U(OTGCSR) = 2u << 22;
    connect_usb(ab13x, sizeof ab13x);
    assert(powered == 6 && reset_ports == 6 && S.dev.tt_hub == 1 && S.dev.tt_port == 2 && S.hub_port == 2);
    assert(S.dev.addr == 3 && S.info.vid == vid && S.info.pid == pid);
    static Itd descriptors[2];
    Sitd *split = (Sitd *)(void *)descriptors;
    static uint8_t packets[2 * PKT];
    S.flist = flist; S.itds = descriptors; S.pkts = packets;
    assert(ua_start() && ua_pump(fill_packet, NULL, 40, 96));
    assert(S.next == 2 && (flist[S.base] & 7) == 4);
    assert(split[0].endpoint == 0x02010303 && split[0].schedule == 3);
    assert(split[0].state == 0xc00080 && (split[0].buffer[1] & 15) == 10);
    ua_pause();
    split[1].state = 0;
    assert(ua_resume() && split[1].state == 0xc00080);
    assert((flist[(S.base + 1) & 1023] & 7) == 4);
    ticks += 1000;
    assert(ua_pump(fill_packet, NULL, 40, 0));
    detached = true;
    ticks += 1000;
    assert(!ua_pump(fill_packet, NULL, 40, 0) && !ua_running());
    puts("AB13X playback and USB control tests passed");
}
