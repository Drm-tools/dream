#include <QtTest>
#include <cmath>
#include "../src/modee/AudioOptions.h"
#include "../src/sourcedecoders/AudioSuperframeWriter.h"
#include <memory>
#include <vector>
#include "../src/GlobalDefinitions.h"
#include "../src/sourcedecoders/fdk_aac_enc_codec.h"
#include "../src/sourcedecoders/fdk_aac_codec.h"
#include "../src/sourcedecoders/aac_codec.h"

using namespace std;

/* DRM AAC encoder (vendored fdk-aac) against the DRM decoder of the system fdk-aac,
   both through Dream's codec classes. A frame is [CRC byte][data]. */
class DrmAacTest : public QObject
{
    Q_OBJECT
private slots:
    void modeECodecParameters()
    {
        using namespace modee;
        AudioOptions audio;
        auto ap = audio.parameters(false);
        QCOMPARE(ap.eAudioSamplRate, CAudioParam::AS_24KHZ);
        QCOMPARE(ap.eSBRFlag, CAudioParam::SB_USED);
        ap.eAudioMode = CAudioParam::AM_MONO;
        audio.setAAC(ap, false);
        QVERIFY(audio.codec == Profile::Auto);
        QCOMPARE(audio.channels, 1);
        ap = audio.parameters(true);
        QCOMPARE(ap.eAudioSamplRate, CAudioParam::AS_48KHZ);
        QCOMPARE(ap.eSBRFlag, CAudioParam::SB_NOT_USED);
        QCOMPARE(ap.eAudioMode, CAudioParam::AM_MONO);

        for (auto profile : {Profile::AAC24, Profile::AAC48, Profile::HE, Profile::HEv2}) {
            AudioOptions preset{profile, 2, 24};
            audio.setAAC(preset.parameters(true), true);
            QVERIFY(audio.resolved(true) == profile);
            QCOMPARE(audio.channels, 2);
        }
        ap = audio.parameters(true);
        QCOMPARE(ap.eAudioMode, CAudioParam::AM_P_STEREO);
        QCOMPARE(ap.eAudioSamplRate, CAudioParam::AS_24KHZ);
        QCOMPARE(ap.eSBRFlag, CAudioParam::SB_USED);
        audio.codec = Profile::XHE;
        audio.loudness = -17;
        ap = audio.parameters(false);
        QCOMPARE(ap.eAudioCoding, CAudioParam::AC_xHE_AAC);
        QCOMPARE(ap.iXheLoudness, -17);
    }

    void superframeLayout()
    {
        // Both 200 and 400 ms can carry five or ten AAC access units.
        QCOMPARE(drm_audio::bitrate(1000,5,200),40000);
        QCOMPARE(drm_audio::bitrate(1000,10,400),20000);
        for (int count : {5,10}) {
            QCOMPARE(drm_audio::headerBytes(count-1),count == 5 ? 6 : 14);
            vector<int> lengths(count,2), crc(count);
            vector<vector<int>> frames(count);
            for (int i = 0; i < count; ++i) {
                frames[i] = {i, i+10};
                crc[i] = 100+i;
            }
            for (int high : {0,1}) {
                vector<pair<int,int>> fields;
                const int used = drm_audio::writeSuperframe(count,count-1,high,2*count,true,
                    lengths,crc,frames,[&](int value,int width) { fields.emplace_back(value,width); });
                QCOMPARE(used,2*count);
                vector<pair<int,int>> expected;
                for (int i = 1; i < count; ++i) expected.emplace_back(2*i,12);
                if (count == 10) expected.emplace_back(0,4);
                for (int i = 0; i < count; ++i) {
                    if (high) expected.emplace_back(i,8);
                    expected.emplace_back(100+i,8);
                }
                for (int i = 0; i < count; ++i) {
                    if (!high) expected.emplace_back(i,8);
                    expected.emplace_back(i+10,8);
                }
                QVERIFY(fields == expected);
            }
        }
    }

    void roundTrip_data();
    void roundTrip();
    void corruptedCrc();
    void faadDecoder();
#ifdef USE_FAAC3
    void preferFdk();
    void nativeEncoder_data() { roundTrip_data(); }
    void nativeEncoder();
#endif
};

struct Result {
    long frames, ok;
    double a440, a1250, a3000;
    int sampleRate;
    vector<vector<uint8_t> > coded;
};

static CAudioParam makeParam(CAudioParam::EAudioMode mode, bool sbr, CAudioParam::EAudSamRat rate)
{
    CAudioParam ap;
    ap.eAudioCoding = CAudioParam::AC_AAC;
    ap.eAudioMode = mode;
    ap.eSBRFlag = sbr ? CAudioParam::SB_USED : CAudioParam::SB_NOT_USED;
    ap.eAudioSamplRate = rate;
    return ap;
}

static int coreRate(const CAudioParam& ap)
{
    if (ap.eAudioSamplRate == CAudioParam::AS_12KHZ) return 12000;
    if (ap.eAudioSamplRate == CAudioParam::AS_48KHZ) return 48000;
    return 24000;
}

static bool run(const CAudioParam& ap, int bitrate, int nFrames, Result& res)
{
    FdkAacEncCodec enc;
    unsigned long perFrame = 0, maxOut = 0;
    if (!enc.EncOpen(ap, perFrame, maxOut))
        return false;
    enc.EncSetBitrate(bitrate);
    const int ch = (ap.eAudioMode == CAudioParam::AM_MONO) ? 1 : 2;
    const unsigned long perChannel = perFrame / unsigned(ch);
    const bool sbr = ap.eSBRFlag == CAudioParam::SB_USED || ap.eAudioMode == CAudioParam::AM_P_STEREO;
    const int encRate = coreRate(ap) * (sbr ? 2 : 1);

    FdkAacCodec dec;
    int outRate = 0;
    if (!dec.DecOpen(ap, outRate))
        return false;
    res.sampleRate = outRate;
    res.frames = res.ok = 0;
    vector<double> out;
    CVector<_SAMPLE> in;
    in.Init(int(perFrame));
    CVector<uint8_t> coded;
    coded.Init(int(maxOut));
    long t = 0;
    for (int f = 0; f < nFrames; f++) {
        for (unsigned long i = 0; i < perChannel; i++, t++) {
            const double v = 0.25 * sin(t * 2 * M_PI * 440.0 / encRate) + 0.15 * sin(t * 2 * M_PI * 1250.0 / encRate);
            for (int c = 0; c < ch; c++)
                in[int(i) * ch + c] = _SAMPLE(v * 26000);
        }
        const int n = enc.Encode(in, perFrame, coded, maxOut);
        if (n <= 0)
            continue; /* start up delay */
        vector<uint8_t> frame(&coded[0] + 1, &coded[0] + n);
        res.coded.push_back(vector<uint8_t>(&coded[0], &coded[0] + n));
        CVector<_REAL> L, R;
        res.frames++;
        if (dec.Decode(frame, coded[0], L, R) == CAudioCodec::DECODER_ERROR_OK) {
            res.ok++;
            if (f > 12)
                for (int s = 0; s < L.Size(); s++)
                    out.push_back(L[s]);
        }
    }
    if (out.size() < 20000)
        return false;
    auto amp = [&](double fq) {
        double re = 0, im = 0;
        const size_t n = 19200;
        for (size_t i = 0; i < n; i++) {
            const double w = 2 * M_PI * fq * double(i) / double(outRate);
            re += out[i] * cos(w);
            im += out[i] * sin(w);
        }
        return 2.0 * sqrt(re * re + im * im) / double(n);
    };
    res.a440 = amp(440);
    res.a1250 = amp(1250);
    res.a3000 = amp(3000);
    return true;
}

void DrmAacTest::roundTrip_data()
{
    QTest::addColumn<int>("mode");
    QTest::addColumn<bool>("sbr");
    QTest::addColumn<int>("rate");
    QTest::addColumn<int>("bitrate");
    QTest::addColumn<int>("outRate");
    QTest::newRow("Mode E mono 48 kHz") << int(CAudioParam::AM_MONO) << false << int(CAudioParam::AS_48KHZ) << 48000 << 48000;
    QTest::newRow("Mode E stereo 48 kHz") << int(CAudioParam::AM_STEREO) << false << int(CAudioParam::AS_48KHZ) << 144000 << 48000;
    QTest::newRow("AAC mono 24 kHz, 24 kbit/s") << int(CAudioParam::AM_MONO) << false << int(CAudioParam::AS_24KHZ) << 24000 << 24000;
    QTest::newRow("AAC mono 12 kHz, 8 kbit/s") << int(CAudioParam::AM_MONO) << false << int(CAudioParam::AS_12KHZ) << 8000 << 12000;
    QTest::newRow("AAC stereo 24 kHz, 48 kbit/s") << int(CAudioParam::AM_STEREO) << false << int(CAudioParam::AS_24KHZ) << 48000 << 24000;
    QTest::newRow("HE-AAC mono 12 kHz, 8 kbit/s") << int(CAudioParam::AM_MONO) << true << int(CAudioParam::AS_12KHZ) << 8000 << 24000;
    QTest::newRow("HE-AAC mono 24 kHz, 20 kbit/s") << int(CAudioParam::AM_MONO) << true << int(CAudioParam::AS_24KHZ) << 20000 << 48000;
    QTest::newRow("HE-AAC stereo 24 kHz, 24 kbit/s") << int(CAudioParam::AM_STEREO) << true << int(CAudioParam::AS_24KHZ) << 24000 << 48000;
    QTest::newRow("HE-AAC v2 (PS) 12 kHz, 12 kbit/s") << int(CAudioParam::AM_P_STEREO) << true << int(CAudioParam::AS_12KHZ) << 12000 << 24000;
    QTest::newRow("HE-AAC v2 (PS) 24 kHz, 24 kbit/s") << int(CAudioParam::AM_P_STEREO) << true << int(CAudioParam::AS_24KHZ) << 24000 << 48000;
}

void DrmAacTest::roundTrip()
{
    QFETCH(int, mode);
    QFETCH(bool, sbr);
    QFETCH(int, rate);
    QFETCH(int, bitrate);
    QFETCH(int, outRate);
    Result r;
    QVERIFY(run(makeParam(CAudioParam::EAudioMode(mode), sbr, CAudioParam::EAudSamRat(rate)), bitrate, 60, r));
    QCOMPARE(r.sampleRate, outRate);
    QVERIFY(r.frames >= 55);
#ifdef USE_FAAC3
    AacCodec native;
    int sampleRate = 0;
    QVERIFY(native.CanDecode(CAudioParam::AC_AAC));
    QVERIFY(native.DecOpen(makeParam(CAudioParam::EAudioMode(mode), sbr, CAudioParam::EAudSamRat(rate)), sampleRate));
    QCOMPARE(sampleRate, outRate);
    CVector<_REAL> left, right;
    for (const auto& packet : r.coded) {
        vector<uint8_t> payload(packet.begin() + 1, packet.end());
        QCOMPARE(native.Decode(payload, packet[0], left, right), CAudioCodec::DECODER_ERROR_OK);
        QCOMPARE(left.Size(), sbr ? 1920 : 960);
        QCOMPARE(right.Size(), left.Size());
    }
    const auto& last = r.coded.back();
    vector<uint8_t> payload(last.begin() + 1, last.end());
    QVERIFY(native.Decode(payload, last[0] ^ 1, left, right) != CAudioCodec::DECODER_ERROR_OK);
#endif
    QCOMPARE(r.ok, r.frames); /* include the first frame after decoder startup */
    /* both tones at about the level fed in (6500 and 3900), nothing at 3 kHz;
       FdkAacCodec halves the level of mono */
    const double scale = (mode == int(CAudioParam::AM_MONO)) ? 0.5 : 1.0;
    QVERIFY2(r.a440 > 5000 * scale && r.a440 < 8500 * scale, qPrintable(QString("440 Hz amplitude %1").arg(r.a440)));
    QVERIFY2(r.a1250 > 2800 * scale && r.a1250 < 5200 * scale, qPrintable(QString("1250 Hz amplitude %1").arg(r.a1250)));
    QVERIFY2(r.a3000 < 400, qPrintable(QString("3000 Hz amplitude %1").arg(r.a3000)));
}

void DrmAacTest::corruptedCrc()
{
    /* the byte in front of a frame protects its side information: the decoder has to
       notice when it does not match */
    CAudioParam ap = makeParam(CAudioParam::AM_MONO, true, CAudioParam::AS_12KHZ);
    Result r;
    QVERIFY(run(ap, 8000, 30, r));
    FdkAacCodec dec;
    int rate = 0;
    QVERIFY(dec.DecOpen(ap, rate));
    // FDK can report AAC_DEC_UNKNOWN until it has decoded a valid frame.
    const auto& first = r.coded.front();
    CVector<_REAL> left, right;
    QCOMPARE(dec.Decode(vector<uint8_t>(first.begin()+1, first.end()), first[0], left, right),
             CAudioCodec::DECODER_ERROR_OK);
    long bad = 0, good = 0, crcErrors = 0;
    for (size_t i = 0; i < r.coded.size(); i++) {
        vector<uint8_t> frame(r.coded[i].begin() + 1, r.coded[i].end());
        CVector<_REAL> L, R;
        const uint8_t crc = uint8_t(r.coded[i][0] ^ 0x55);
        const auto result = dec.Decode(frame, crc, L, R);
        if (result == CAudioCodec::DECODER_ERROR_CRC) crcErrors++;
        if (result == CAudioCodec::DECODER_ERROR_OK)
            good++;
        else
            bad++;
    }
    QVERIFY(crcErrors > 0);
    QVERIFY2(bad > good, qPrintable(QString("accepted %1 of %2 frames with a wrong CRC").arg(good).arg(good + bad)));
}

void DrmAacTest::faadDecoder()
{
    /* The same frames through the FAAD2 based AacCodec (the decoder used when Dream is
       built without fdk-aac). Every frame has to decode, with the result value set (it
       used to be returned uninitialised) and with the audio kept (a tail clearing loop
       must not wipe the frame). Skipped when FAAD2 has no DRM support. */
    CAudioParam ap = makeParam(CAudioParam::AM_MONO, true, CAudioParam::AS_24KHZ);
    Result r;
    QVERIFY(run(ap, 20000, 60, r));
    AacCodec dec;
    int rate = 0;
    if (!dec.DecOpen(ap, rate))
        QSKIP("no usable FAAD2 library with DRM support");
    long ok = 0, bad = 0;
    double energy = 0.0;
    for (size_t i = 0; i < r.coded.size(); i++) {
        vector<uint8_t> frame(r.coded[i].begin() + 1, r.coded[i].end());
        CVector<_REAL> L, R;
        L.Init(4096);
        R.Init(4096);
        if (dec.Decode(frame, r.coded[i][0], L, R) == CAudioCodec::DECODER_ERROR_OK) {
            ok++;
            if (i > 12)
                for (int s = 0; s < L.Size(); s++)
                    energy += L[s] * L[s];
        }
        else if (i > 6)
            bad++;
    }
    QVERIFY2(ok >= 50, qPrintable(QString("only %1 of %2 frames decoded").arg(ok).arg(r.coded.size())));
    QCOMPARE(bad, 0L);
    QVERIFY2(energy > 1e9, qPrintable(QString("decoded audio is silent (energy %1)").arg(energy)));
}

#ifdef USE_FAAC3
void DrmAacTest::preferFdk()
{
    CAudioCodec::InitCodecList();
    auto* selected = CAudioCodec::GetEncoder(CAudioParam::AC_AAC, true);
    const bool usesFdk = dynamic_cast<FdkAacEncCodec*>(selected) != nullptr;
    CAudioCodec::UnrefCodecList();
    QVERIFY(usesFdk);
}

void DrmAacTest::nativeEncoder()
{
    QFETCH(int, mode);
    QFETCH(bool, sbr);
    QFETCH(int, rate);
    QFETCH(int, bitrate);

    AacCodec enc;
    FdkAacCodec dec;
    auto ap = makeParam(CAudioParam::EAudioMode(mode), sbr, CAudioParam::EAudSamRat(rate));
    QVERIFY(enc.CanEncode(CAudioParam::AC_AAC));
    enc.EncUpdate(ap);
    faac_library_info lib{};
    lib.struct_size = sizeof(lib);
    QCOMPARE(faac_get_library_info(&lib), FAAC_OK);
    const bool psFallback = mode == CAudioParam::AM_P_STEREO && !(lib.flags & FAAC_LIB_PS);
    const bool useSbr = sbr && (lib.flags & FAAC_LIB_SBR);
    QCOMPARE(ap.eSBRFlag, useSbr ? CAudioParam::SB_USED : CAudioParam::SB_NOT_USED);
    QCOMPARE(ap.eAudioMode, psFallback ? CAudioParam::AM_STEREO : CAudioParam::EAudioMode(mode));
    QCOMPARE(ap.eAudioSamplRate, psFallback ? CAudioParam::AS_24KHZ : CAudioParam::EAudSamRat(rate));
    const int channels = mode == CAudioParam::AM_MONO ? 1 : 2;
    const int perChannel = useSbr ? 1920 : 960;
    const int core = coreRate(ap);
    unsigned long samples, capacity;
    QVERIFY(enc.EncOpen(ap, samples, capacity));
    QCOMPARE(samples, static_cast<unsigned long>(perChannel * channels));
    enc.EncSetBitrate(bitrate);
    int hz = 0;
    QVERIFY(dec.DecOpen(ap, hz));
    QCOMPARE(hz, core * (useSbr ? 2 : 1));

    // FAAD3 also reports a damaged SBR extension even when the core decodes.
    faad_config cfg;
    faad_config_init(&cfg, sizeof(cfg));
    cfg.stream_format = FAAD_STREAM_DRM;
    cfg.output_format = FAAD_OUTPUT_16BIT;
    const auto sdc = ap.getType9Bytes();
    faad_decoder* raw = nullptr;
    QCOMPARE(faad_decoder_open(&cfg, sdc.data(), 2, &raw), FAAD_OK);
    auto close = [](faad_decoder* d) { faad_decoder_close(&d); };
    std::unique_ptr<faad_decoder, decltype(close)> native(raw, close);

    CVector<_SAMPLE> pcm;
    CVector<uint8_t> packet;
    pcm.Init(int(samples));
    packet.Init(int(capacity));
    CVector<_REAL> left, right;
    int frames = 0;
    double energy = 0;
    for (int f = 0; f < 32; ++f) {
        for (int i = 0; i < perChannel; ++i)
            for (int c = 0; c < channels; ++c)
                pcm[i * channels + c] = _SAMPLE(9000 * sin((i + f*perChannel) * 2 * M_PI * (c ? 790 : 440) / hz));
        int n = enc.Encode(pcm, samples, packet, capacity);
        QVERIFY(n > 1 && n <= bitrate * 960 / (8 * core) + 1);
        // Exercise both overlapping and non-overlapping moves of the
        // reversed extension when filling unused superframe bytes.
        const int target = n + (f % 3 == 0 ? 1 : f % 3 == 1 ? 73 : 0);
        n = enc.EncPadFrame(packet, n, target);
        QCOMPARE(n, target);
        vector<uint8_t> frame(packet.begin()+1, packet.begin()+n);
        QCOMPARE(dec.Decode(frame, packet[0], left, right), CAudioCodec::DECODER_ERROR_OK);
        QCOMPARE(left.Size(), perChannel);
        int16_t output[3840];
        uint32_t used, bytes, flags;
        QCOMPARE(faad_decode_frame(native.get(), packet.data(), n, &used, output, sizeof(output),
                                   &bytes, &flags), FAAD_OK);
        QVERIFY(!(flags & (FAAD_FRAME_DEGRADED | FAAD_FRAME_CONCEALED)));
        QCOMPARE(bool(flags & FAAD_FRAME_SBR), useSbr);
        if (ap.eAudioMode == CAudioParam::AM_P_STEREO && frames > 2)
            QVERIFY(flags & FAAD_FRAME_PS);
        ++frames;
        for (auto v : left) energy += v*v;
    }
    QCOMPARE(frames, 32);
    QVERIFY(energy > 1e9);
}
#endif

QTEST_APPLESS_MAIN(DrmAacTest)

#include "tst_drmaac.moc"
