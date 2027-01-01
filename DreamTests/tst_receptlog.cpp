// SPDX-License-Identifier: GPL-2.0-or-later
// Link with the Qt receiver sources in place of src/GUI-QT/main.cpp.
// Drive the real logging slots directly, without sleeping or using a radio.
#include "GUI-QT/Logging.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cstdio>

#define VERIFY(x) do { \
    if (!(x)) { \
        fprintf(stderr, "Failed at line %d: %s\n", __LINE__, #x); \
        return 1; \
    } \
} while (false)

static QByteArray readFile(const char *path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir tmp;
    VERIFY(tmp.isValid() && QDir::setCurrent(tmp.path()));
    CParameter p;
    p.SetFrequency(15200);
    p.eAcquiState = AS_NO_SIGNAL;
    CLogging logging(p);
    auto report = [] { return readFile("DreamLog.txt"); };
    auto blocks = [&] { return report().count(">>>>"); };
    int seconds = 0;
    auto tick = [&](int n, int snr = 20) {
        while (n-- > 0) {
            ++seconds;
            p.SNRstat.addSample(snr);
            logging.OnTimerLogFile();
        }
    };

    // Logging can begin before both FAC and SDC are available.
    logging.OnTimerLogFileStart();
    tick(3);
    VERIFY(blocks() == 1);
    CService& s = p.Service[p.GetCurSelAudioService()];
    s.iServiceID = 1;
    p.eAcquiState = AS_WITH_SIGNAL;
    tick(3);
    s.strLabel = "One";
    tick(3);
    VERIFY(blocks() == 1);
    s.AudioParam.iStreamID = 0;
    s.AudioParam.eAudioCoding = CAudioParam::AC_AAC;
    p.Stream[0].iLenPartB = 1000;
    tick(1);
    VERIFY(blocks() == 1);
    tick(1);
    VERIFY(blocks() == 2 && report().contains("Label            One"));
    tick(60);
    VERIFY(report().contains("  0000   20"));

    // Neither a fade nor one bad label should create a block.
    p.eAcquiState = AS_NO_SIGNAL;
    tick(4);
    p.eAcquiState = AS_WITH_SIGNAL;
    tick(2);
    s.strLabel = "Transient";
    tick(1);
    s.strLabel = "One";
    tick(2);
    VERIFY(blocks() == 2);

    // ID alone, label alone and each audio parameter can change.
    s.iServiceID = 2;
    tick(2);
    VERIFY(blocks() == 3);
    s.strLabel = "Two";
    tick(2);
    VERIFY(blocks() == 4 && report().contains("Label            Two"));
    tick(59, 42);
    VERIFY(report().count("  0000") == 1);
    tick(1, 42);
    VERIFY(report().contains("  0000   42"));
    p.Stream[0].iLenPartB = 900;
    tick(2);
    VERIFY(blocks() == 5);
    s.AudioParam.eAudioMode = CAudioParam::AM_STEREO;
    tick(2);
    VERIFY(blocks() == 6 && report().contains("Audio mode       Stereo"));
    s.AudioParam.eAudioCoding = CAudioParam::AC_xHE_AAC;
    tick(2);
    VERIFY(blocks() == 7 && report().contains("Audio codec      xHE-AAC"));
    p.Stream[0].iLenPartA = 90;
    p.Stream[0].iLenPartB = 810;
    tick(2);
    VERIFY(blocks() == 8 && report().contains("UEP (10.0 %)"));
    tick(60);
    VERIFY(blocks() == 8);

    // Only the retune should interrupt the one-second CSV.
    auto csv = readFile("DreamLogLong.csv");
    VERIFY(csv.count("FREQ/MODE") == 1 && csv.count("15200/") == seconds);
    p.SetFrequency(10000);
    logging.OnTimerLogFile();
    VERIFY(!logging.enabled());
    logging.OnTimerLogFileStart();
    tick(3);
    logging.stop();
    VERIFY(blocks() == 9 && report().count("<<<<") == 9);
    VERIFY(report().contains("Frequency        10000 kHz"));
    VERIFY(readFile("DreamLogLong.csv").count("FREQ/MODE") == 2);
    return 0;
}
