#include <QtTest>
#include <vector>
#include <cmath>
#include "../src/GlobalDefinitions.h"
#include "../src/util/CRC.h"
#include "../src/MSC/xheaacsuperframe.h"
#include "../src/MSC/xheaacsuperframeenc.h"
#include "../src/sourcedecoders/xhe_aac_codec.h"
#ifdef HAVE_LIBFDK_AAC
# include "../src/sourcedecoders/fdk_aac_codec.h"
#endif

using namespace std;

static vector<uint8_t> fromHex(const char* h)
{
    vector<uint8_t> v;
    for (size_t i = 0; h[i] && h[i + 1]; i += 2) {
        unsigned x = 0;
        sscanf(h + i, "%2x", &x);
        v.push_back(uint8_t(x));
    }
    return v;
}

static uint16_t crc16(const uint8_t* d, size_t n)
{
    CCRC crc;
    crc.Reset(16);
    for (size_t i = 0; i < n; i++)
        crc.AddByte(d[i]);
    return uint16_t(crc.GetCRC());
}

class XheAacTest : public QObject
{
    Q_OBJECT
private slots:
    void staticConfigStereo();
    void staticConfigMono();
    void stripAccessUnit();
    void superFrameRoundTrip();
    void superFrameRoundTrip_data();
    void corruptedSuperFrames();
    void encodeDecode();
    void encodeDecodeLowRate();
    void liveLoudness();
#ifdef DREAM_FAAC_USAC
    void faacSelection();
    void faacRoundTrip();
#endif
};

/* ASCs as produced by fdk-xhe-aac (AOT 42, 48 kHz, CBR); the expected bytes are
   the DRM xHEAACStaticConfig() which the fdk decoder accepts */
static const char* kAscStereo = "f94643423cc0d3c920200000124b66810204060b5c880209020809080009fc0180011080055fc0180c2819080081ff200602860842002064006020000515429e6c00ae40000500020009700462cb00";
static const char* kAscMono = "f94623813cc0d3c7202000000a4b264880209020809080009fc0100221000abf80230a064200207fc80114304210010320022000010d177002b900001400080025c0118b2c00";

void XheAacTest::staticConfigStereo()
{
    vector<uint8_t> cfg;
    XheDrm::ConfigInfo info;
    QVERIFY(XheDrm::AscToDrmStaticConfig(fromHex(kAscStereo), 627, -23.0, cfg, info));
    const uint8_t expect[] = {0x62, 0xa8, 0x53, 0xe4, 0x00, 0x80, 0xc5, 0x80};
    QCOMPARE(cfg, vector<uint8_t>(expect, expect + sizeof(expect)));
    QVERIFY(info.stereo);
    QCOMPARE(info.coreSbrFrameLengthIndex, 2);
    QCOMPARE(int(info.leading.size()), 2);
    /* the DRM coreSbrFrameLengthIndex is the MPEG one minus 1 */
    QCOMPARE(int(cfg[0] >> 6), 1);
}

void XheAacTest::staticConfigMono()
{
    vector<uint8_t> cfg;
    XheDrm::ConfigInfo info;
    QVERIFY(XheDrm::AscToDrmStaticConfig(fromHex(kAscMono), 553, -23.0, cfg, info));
    const uint8_t expect[] = {0xe1, 0xa2, 0xea, 0x00, 0x40, 0x62, 0xc0};
    QCOMPARE(cfg, vector<uint8_t>(expect, expect + sizeof(expect)));
    QVERIFY(!info.stereo);
    QCOMPARE(info.coreSbrFrameLengthIndex, 4);
    /* without loudness the extension flag is 0 and the config is not longer */
    vector<uint8_t> cfg2;
    QVERIFY(XheDrm::AscToDrmStaticConfig(fromHex(kAscMono), 553, std::nan(""), cfg2, info));
    QVERIFY(cfg2.size() <= cfg.size());
}

void XheAacTest::stripAccessUnit()
{
    XheDrm::ConfigInfo info;
    XheDrm::LeadingExt pre = {false, 0, false};     /* audio pre-roll: no default length */
    XheDrm::LeadingExt drc = {true, 2, false};      /* uniDRC: default length 2 bytes */
    info.leading.push_back(pre);
    info.leading.push_back(drc);
    /* independency flag 1, pre-roll absent (0), uniDRC present (1) default length (1)
       + 16 bits payload, then 5 bits of core data "10110": 1 0 11 <16 bits> 10110 */
    const char bits[] = "1" "0" "11" "1010101010101010" "10110";
    vector<uint8_t> au((sizeof(bits) - 1 + 7) / 8, 0);
    for (size_t i = 0; i < sizeof(bits) - 1; i++)
        if (bits[i] == '1') au[i / 8] |= uint8_t(0x80 >> (i % 8));
    vector<uint8_t> out;
    QVERIFY(XheDrm::StripAccessUnit(info, au.data(), au.size(), out));
    /* independency flag, the core bits and the alignment padding of the original
       access unit: 1 10110 + 7 zero bits -> 1101 1000 0000 0000 */
    QCOMPARE(out.size(), size_t(2));
    QCOMPARE(int(out[0]), 0xd8);
    QCOMPARE(int(out[1]), 0x00);
}

void XheAacTest::superFrameRoundTrip_data()
{
    QTest::addColumn<int>("superFrameBytes");
    QTest::addColumn<int>("minFrame");
    QTest::addColumn<int>("maxFrame");
    QTest::newRow("small frames") << 600 << 40 << 140;
    QTest::newRow("frames about 1/9 super frame") << 1044 << 90 << 140;
    QTest::newRow("big frames") << 1500 << 300 << 900;
    QTest::newRow("one frame spans several super frames") << 300 << 700 << 900;
    QTest::newRow("fixed size, borders drift through all positions") << 997 << 111 << 111;
}

void XheAacTest::superFrameRoundTrip()
{
    QFETCH(int, superFrameBytes);
    QFETCH(int, minFrame);
    QFETCH(int, maxFrame);

    XHEAACSuperFrameEncoder mux;
    mux.init(unsigned(superFrameBytes));
    CAudioParam ap;
    ap.eAudioCoding = CAudioParam::AC_xHE_AAC;
    XHEAACSuperFrame rx;
    rx.init(ap, unsigned(superFrameBytes));

    vector<vector<uint8_t> > pushed, received;
    unsigned seed = 12345;
    auto next = [&seed]() { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
    /* a frame of 2 bytes can never be a whole access unit, so stay above that */
    for (int sf = 0; sf < 300; sf++) {
        while (mux.queuedFrames() < 4) {
            vector<uint8_t> au(size_t(minFrame + int(next() % unsigned(maxFrame - minFrame + 1))));
            for (auto& b : au) b = uint8_t(next());
            pushed.push_back(au);
            mux.push(au);
        }
        vector<uint8_t> asf;
        mux.build(asf);
        QCOMPARE(asf.size(), size_t(superFrameBytes));

        CVectorEx<_BINARY> bits;
        bits.Init(superFrameBytes * 8);
        bits.ResetBitAccess();
        for (auto c : asf) bits.Enqueue(c, 8);
        bits.ResetBitAccess();
        QVERIFY2(rx.parse(bits), qPrintable(QString("super frame %1 did not parse").arg(sf)));
        for (unsigned i = 0; i < rx.getNumFrames(); i++) {
            vector<uint8_t> f;
            uint8_t crc;
            rx.getFrame(f, crc, i);
            received.push_back(f);
        }
    }
    /* the first parsed frame is the (empty) one completing "the previous frame" */
    QVERIFY(received.size() + 8 > pushed.size());
    const size_t n = min(received.size(), pushed.size()) - 2;
    QVERIFY(n > 50);
    size_t padded = 0;
    for (size_t i = 0; i < n; i++) {
        const vector<uint8_t>& f = received[i];
        QVERIFY2(f.size() >= pushed[i].size(), qPrintable(QString("frame %1 too short").arg(i)));
        /* the parser checks and strips the CRC: the frame is the access unit and optional zero padding */
        const size_t body = f.size();
        QVERIFY2(equal(pushed[i].begin(), pushed[i].end(), f.begin()), qPrintable(QString("frame %1 differs").arg(i)));
        for (size_t k = pushed[i].size(); k < body; k++)
            QCOMPARE(int(f[k]), 0);
        if (body != pushed[i].size()) padded++;
    }
    /* padding is only needed when the queue runs dry, it must not be the norm */
    QVERIFY(padded < n / 2 + 1);
}

/* What the receiver sees at low SNR: bit errors anywhere in the super frame must
   never make the parser misbehave, and a frame that fails its CRC is passed on empty */
void XheAacTest::corruptedSuperFrames()
{
    const int sfBytes = 1044;
    XHEAACSuperFrameEncoder mux;
    mux.init(unsigned(sfBytes));
    CAudioParam ap;
    ap.eAudioCoding = CAudioParam::AC_xHE_AAC;
    XHEAACSuperFrame rx;
    rx.init(ap, unsigned(sfBytes));
    unsigned seed = 777;
    auto next = [&seed]() { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
    size_t good = 0, empty = 0;
    for (int sf = 0; sf < 2000; sf++) {
        while (mux.queuedFrames() < 4) {
            vector<uint8_t> au(size_t(90 + int(next() % 51)));
            for (auto& b : au) b = uint8_t(next());
            mux.push(au);
        }
        vector<uint8_t> asf;
        mux.build(asf);
        /* flip a few bits in most super frames, sometimes many */
        if (next() % 4 != 0) {
            const unsigned flips = 1 + next() % (next() % 8 == 0 ? 400 : 6);
            for (unsigned k = 0; k < flips; k++)
                asf[next() % asf.size()] ^= uint8_t(1u << (next() % 8));
        }
        CVectorEx<_BINARY> bits;
        bits.Init(sfBytes * 8);
        bits.ResetBitAccess();
        for (auto c : asf) bits.Enqueue(c, 8);
        bits.ResetBitAccess();
        const bool ok = rx.parse(bits);
        QVERIFY(rx.getNumFrames() <= 15);
        if (!ok)
            continue;
        for (unsigned i = 0; i < rx.getNumFrames(); i++) {
            vector<uint8_t> f;
            uint8_t crc;
            rx.getFrame(f, crc, i);
            QVERIFY(f.size() < 2048);
            if (f.empty()) empty++; else good++;
        }
    }
    QVERIFY(good > 1000);
    QVERIFY(empty > 0);
}

static void roundTrip(CAudioCodec& enc, int ch, int T, bool& started, int durationMs = 400, int targetBps = 0)
{
#if defined(HAVE_LIBFDK_AAC) && (defined(HAVE_LIBFDK_XHE_AAC) || defined(DREAM_FAAC_USAC))
    {
        CAudioParam ap;
        ap.eAudioCoding = CAudioParam::AC_xHE_AAC;
        ap.eAudioMode = ch == 1 ? CAudioParam::AM_MONO : CAudioParam::AM_STEREO;
        ap.eAudioSamplRate = CAudioParam::AS_48KHZ;
        unsigned long a, b;
        QVERIFY(enc.EncOpen(ap, a, b));
        vector<uint8_t> cfg;
        started = enc.EncStartStreaming(ap, T, cfg, durationMs, targetBps);
        if (!started)
            return;
        ap.xHE_AAC_config = cfg;

        /* the receiver gets the configuration through SDC data entity type 9 */
        vector<uint8_t> t9 = ap.getType9Bytes();
        CVector<_BINARY> tb;
        tb.Init(int(t9.size()) * 8);
        tb.ResetBitAccess();
        for (auto c : t9) tb.Enqueue(c, 8);
        tb.ResetBitAccess();
        CAudioParam rxParam;
        rxParam.setFromType9Bits(tb, unsigned(t9.size()));
        QCOMPARE(int(rxParam.eAudioCoding), int(CAudioParam::AC_xHE_AAC));
        QCOMPARE(int(rxParam.eAudioMode), int(ap.eAudioMode));
        QCOMPARE(rxParam.xHE_AAC_config, cfg);

        XHEAACSuperFrameEncoder mux;
        mux.init(unsigned(T));
        XHEAACSuperFrame rxsf;
        rxsf.init(rxParam, unsigned(T));
        FdkAacCodec dec;
        int rate = 0;
        QVERIFY(dec.DecOpen(rxParam, rate));
        QCOMPARE(rate, 48000);

        const int samples = 48 * durationMs;
        vector<_SAMPLE> pcm(size_t(samples * ch));
        vector<double> out;
        long t = 0, ok = 0, bad = 0;
        for (int sf = 0; sf < 40; sf++) {
            for (int i = 0; i < samples; i++, t++) {
                const double v = 0.25 * sin(t * 2 * M_PI * 440.0 / 48000.0) + 0.15 * sin(t * 2 * M_PI * 1250.0 / 48000.0);
                for (int c = 0; c < ch; c++) pcm[size_t(i * ch + c)] = _SAMPLE(v * 16000);
            }
            vector<vector<uint8_t> > frames;
            QVERIFY(enc.EncProcess(pcm.data(), pcm.size(), frames));
            for (auto& f : frames) mux.push(f);
            vector<uint8_t> asf;
            mux.build(asf);
            QCOMPARE(asf.size(), size_t(T));
            CVectorEx<_BINARY> bits;
            bits.Init(T * 8);
            bits.ResetBitAccess();
            for (auto c : asf) bits.Enqueue(c, 8);
            bits.ResetBitAccess();
            QVERIFY(rxsf.parse(bits));
            for (unsigned i = 0; i < rxsf.getNumFrames(); i++) {
                vector<uint8_t> f;
                uint8_t crc;
                rxsf.getFrame(f, crc, i);
                CVector<_REAL> L, R;
                if (dec.Decode(f, 0, L, R) == CAudioCodec::DECODER_ERROR_OK) {
                    ok++;
                    if (sf >= 5)
                        for (int s = 0; s < L.Size(); s++) out.push_back(L[s]);
                }
                else if (sf >= 3)
                    bad++;
            }
        }
        QVERIFY(ok > 100);
        QCOMPARE(bad, 0L); /* only the first frames after start up may fail */
        auto amp = [&out](double f) {
            double re = 0, im = 0;
            for (size_t i = 0; i < out.size(); i++) {
                const double w = 2 * M_PI * f * double(i) / 48000.0;
                re += out[i] * cos(w);
                im += out[i] * sin(w);
            }
            return 2.0 * sqrt(re * re + im * im) / double(out.size());
        };
        /* the encoder levels the loudness, so only check that both tones are there */
        QVERIFY2(amp(440.0) > 300.0, "440 Hz tone missing");
        QVERIFY2(amp(1250.0) > 150.0, "1250 Hz tone missing");
        QVERIFY2(amp(3000.0) < amp(440.0) / 5, "unexpected energy at 3 kHz");
    }
#else
    (void)enc; (void)ch; (void)T; (void)durationMs; (void)targetBps; started = false;
#endif
}


void XheAacTest::encodeDecode()
{
#if defined(HAVE_LIBFDK_XHE_AAC) && defined(HAVE_LIBFDK_AAC)
    for (int ch = 1; ch <= 2; ch++) {
        bool started = false;
        XheAacCodec enc;
        roundTrip(enc, ch, ch == 1 ? 900 : 1200, started);
        QVERIFY(started);
    }
#else
    QSKIP("needs fdk-aac and fdk-xhe-aac");
#endif
}

void XheAacTest::encodeDecodeLowRate()
{
#if defined(HAVE_LIBFDK_XHE_AAC) && defined(HAVE_LIBFDK_AAC)
    /* about 8 kbit/s mono: the submodule libs/fdk-aac can, fdk-aac 3.0.0 cannot */
    bool started = false;
    XheAacCodec enc;
    roundTrip(enc, 1, 500, started);
    if (!started)
        QSKIP("the fdk-xhe-aac library does not go below 12 kbit/s (fdk-aac 3.0.0 or older)");
#else
    QSKIP("needs fdk-aac and fdk-xhe-aac");
#endif
}

#ifdef DREAM_FAAC_USAC
void XheAacTest::faacSelection()
{
    FaacXheCodec native;
    const bool available = native.CanEncode(CAudioParam::AC_xHE_AAC);
    QVERIFY(!native.CanEncode(CAudioParam::AC_AAC));
    CAudioCodec::InitCodecList();
    auto* selected = CAudioCodec::GetEncoder(CAudioParam::AC_xHE_AAC, true);
    const bool usesFaac = dynamic_cast<FaacXheCodec*>(selected) != nullptr;
    const bool found = selected != nullptr;
    CAudioCodec::UnrefCodecList();
#ifdef HAVE_LIBFDK_XHE_AAC
    if (!available || qgetenv("DREAM_XHE_ENCODER") != "faac") {
        QVERIFY(found && !usesFaac);
        return;
    }
#endif
    QCOMPARE(found, available);
    QCOMPARE(usesFaac, available);
}

void XheAacTest::faacRoundTrip()
{
#ifdef HAVE_LIBFDK_AAC
    FaacXheCodec enc;
    if (!enc.CanEncode(CAudioParam::AC_xHE_AAC)) QSKIP("FAAC built without encoder-usac");
    bool started = false;
    roundTrip(enc, 1, 500, started);
    QVERIFY(started);
    roundTrip(enc, 2, 1200, started);
    QVERIFY(started);
    roundTrip(enc, 2, 862, started, 200, 32000);
    QVERIFY(started);
    CAudioParam ap;
    ap.eAudioCoding = CAudioParam::AC_xHE_AAC;
    ap.eAudioMode = CAudioParam::AM_MONO;
    vector<uint8_t> cfg;
    QVERIFY(!enc.EncStartStreaming(ap, 500, cfg, 400, 16000));
    QVERIFY(cfg.empty());
    vector<vector<uint8_t>> frames;
    QVERIFY(!enc.EncProcess(nullptr, 0, frames));
    // At high mono rates, 1024-sample USAC frames cannot fit the 15
    // directory entries of a 400 ms superframe. Automatic mode can step
    // down to a rate with longer access units.
    QVERIFY(enc.EncStartStreaming(ap, 3400, cfg, 400));
    QVERIFY(!cfg.empty());
    vector<_SAMPLE> pcm(19200);
    QVERIFY(enc.EncProcess(pcm.data(), pcm.size(), frames));
    QVERIFY(!frames.empty() && frames.size() <= 15);
#else
    QSKIP("requires FDK xHE-AAC decoding");
#endif
}
#endif

void XheAacTest::liveLoudness()
{
#if defined(HAVE_LIBFDK_XHE_AAC)
    CAudioParam ap;
    ap.eAudioCoding = CAudioParam::AC_xHE_AAC;
    ap.eAudioMode = CAudioParam::AM_MONO;
    ap.eAudioSamplRate = CAudioParam::AS_48KHZ;
    QCOMPARE(ap.iXheLoudness, -23);
    XheAacCodec enc;
    for (int level : {-31, -23, -18, -10}) {
        ap.iXheLoudness = level;
        CAudioParam copy(ap);
        CAudioParam assigned;
        assigned = copy;
        unsigned long a, b;
        QVERIFY(enc.EncOpen(assigned, a, b));
        vector<uint8_t> cfg;
        QVERIFY(enc.EncStartStreaming(assigned, 900, cfg));
        // Last extension is the 8-bit DRM loudness followed by zero alignment.
        // Its extension length is one, so the bit before the value is set.
        QVERIFY(cfg.size() >= 2);
        const unsigned bits = (unsigned(cfg[cfg.size()-2]) << 8) | cfg.back();
        const unsigned code = unsigned(4 * level + 231);
        bool found = false;
        for (int pad = 0; pad <= 7; ++pad)
            if ((bits & ((1u << (9 + pad)) - 1)) == ((256u + code) << pad))
                found = true;
        QVERIFY(found);
        enc.EncClose();
    }
#else
    QSKIP("needs fdk-xhe-aac");
#endif
}

QTEST_APPLESS_MAIN(XheAacTest)

#include "tst_xheaac.moc"
