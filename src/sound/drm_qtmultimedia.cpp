/******************************************************************************\
 * Description:
 *	Qt Multimedia audio output
 *
 ******************************************************************************
 *
 * This program is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation; either version 2 of the License, or (at your option) any later
 * version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 * FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
 * details.
 *
 * You should have received a copy of the GNU General Public License along with
 * this program; if not, write to the Free Software Foundation, Inc.,
 * 59 Temple Place, Suite 330, Boston, MA 02111-1307 USA
 *
\******************************************************************************/

#include "drm_qtmultimedia.h"

#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QDeadlineTimer>
#include <QIODevice>
#include <QMediaDevices>
#include <QMutex>
#include <QSemaphore>
#include <QThread>
#include <QWaitCondition>
#include <algorithm>
#include <cstring>
#include <iostream>

using namespace std;

/* Both the receiver and the transmitter write blocks of 400 ms. Playing starts with two of them
   in the FIFO, so that a block may come up to 400 ms late. The receiver does not block and has
   room for two more. The transmitter blocks when the two are there: the sound card is its clock,
   and with more room it would run ahead of a live or MDI input at the start. */
static const int PREBUFFER_BLOCKS = 2;
static const int FIFO_BLOCKS = 4;

/* A sound card which plays nothing for so long is taken as stuck */
static const int BLOCKING_TIMEOUT_MS = 5000;

static const int NUM_CHANNELS = 2;

/* The names must differ from those of the other drivers, which can offer the same sound cards:
   the sound factory finds the driver by the name of the device. */
static const char NAME_PREFIX[] = "Qt: ";

struct SQtOutput
{
    QAudioDevice device;
    string name;
};

static vector<SQtOutput> listOutputs()
{
    const QList<QAudioDevice> devices = QMediaDevices::audioOutputs();
    vector<SQtOutput> outputs;
    for (const QAudioDevice& device : devices)
    {
        QString name = device.description();
        const auto same = count_if(devices.begin(), devices.end(),
            [&](const QAudioDevice& other) { return other.description() == name; });
        if (same > 1) /* two sound cards of the same type */
            name += " (" + QString::fromUtf8(device.id()) + ")";
        outputs.push_back({device, NAME_PREFIX + name.toStdString()});
    }
    return outputs;
}

/* Written by Dream, read by the QAudioSink ***********************************/

class CQtAudioFifo : public QIODevice
{
public:
    CQtAudioFifo(int iBlockBytes, int iBlocks) :
        buffer(size_t(iBlockBytes) * size_t(iBlocks)), iPrebuffer(size_t(iBlockBytes) * PREBUFFER_BLOCKS)
    {
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }

    bool isSequential() const override { return true; }
    /* there is always something to play, see readData() */
    qint64 bytesAvailable() const override { return qint64(buffer.size()); }

    /* Waits for room up to iTimeoutMs. If there is none then, the oldest samples are dropped, so
       that the delay is back to normal after a sound card was slow to start. Returns false if
       samples were lost. */
    bool Put(const char* data, size_t n, int iTimeoutMs)
    {
        QMutexLocker locker(&mutex);
        const QDeadlineTimer deadline(iTimeoutMs);
        while (!bFailed && buffer.size() - iFill < n && roomOrFailure.wait(&mutex, deadline)) {}
        if (bFailed || n > iPrebuffer)
            return false;
        const bool bRoom = buffer.size() - iFill >= n;
        if (!bRoom)
        {
            const size_t iKeep = iPrebuffer - n;
            iRead = (iRead + iFill - iKeep) % buffer.size();
            iFill = iKeep;
        }
        const size_t iWrite = (iRead + iFill) % buffer.size();
        const size_t n1 = min(n, buffer.size() - iWrite);
        memcpy(&buffer[iWrite], data, n1);
        memcpy(&buffer[0], data + n1, n - n1);
        iFill += n;
        return bRoom;
    }

    /* Waits until everything is read */
    void Drain(int iTimeoutMs)
    {
        QMutexLocker locker(&mutex);
        const QDeadlineTimer deadline(iTimeoutMs);
        bPrebuffering = false; /* less than that may be left */
        while (!bFailed && iFill > 0 && roomOrFailure.wait(&mutex, deadline)) {}
    }

    void Fail()
    {
        QMutexLocker locker(&mutex);
        bFailed = true;
        roomOrFailure.wakeAll();
    }

    bool Failed()
    {
        QMutexLocker locker(&mutex);
        return bFailed;
    }

    /* true if the FIFO ran empty since the last call */
    bool TakeUnderrun()
    {
        QMutexLocker locker(&mutex);
        const bool b = bUnderrun;
        bUnderrun = false;
        return b;
    }

protected:
    /* Gives silence when there are no samples. With less than asked for the sink would go idle,
       and not every backend of Qt starts again by itself. */
    qint64 readData(char* data, qint64 maxlen) override
    {
        const int iFrame = NUM_CHANNELS * int(sizeof(short));
        const size_t n = size_t(maxlen - maxlen % iFrame);
        QMutexLocker locker(&mutex);
        if (bPrebuffering && iFill >= iPrebuffer)
            bPrebuffering = false;
        const size_t take = bPrebuffering ? 0 : min(n, iFill);
        const size_t n1 = min(take, buffer.size() - iRead);
        memcpy(data, &buffer[iRead], n1);
        memcpy(data + n1, &buffer[0], take - n1);
        memset(data + take, 0, n - take);
        iRead = (iRead + take) % buffer.size();
        iFill -= take;
        if (!bPrebuffering && take < n)
        {
            bPrebuffering = true;
            bUnderrun = true;
        }
        roomOrFailure.wakeAll();
        return qint64(n);
    }

    qint64 writeData(const char*, qint64) override { return -1; }

private:
    QMutex mutex;
    QWaitCondition roomOrFailure;
    vector<char> buffer;
    const size_t iPrebuffer;
    size_t iRead = 0;
    size_t iFill = 0;
    bool bPrebuffering = true;
    bool bUnderrun = false;
    bool bFailed = false;
};

/* Owner of the QAudioSink ****************************************************/

class CQtAudioThread : public QThread
{
public:
    CQtAudioThread(const QAudioDevice& device, const QAudioFormat& format, int iBlockBytes, int iBlocks) :
        fifo(iBlockBytes, iBlocks), device(device), format(format)
    {
        /* Since Qt 6.10 the sink is filled in the thread of the device it reads from. That must not
           be the thread which made this object: it is busy with the signal. */
        fifo.moveToThread(this);
        start();
        started.acquire();
    }

    ~CQtAudioThread() override
    {
        quit();
        wait();
    }

    void Drain()
    {
        fifo.Drain(BLOCKING_TIMEOUT_MS);
        if (!fifo.Failed()) /* and what the sink has taken */
            msleep(static_cast<unsigned long>(iSinkBufferMs));
    }

    CQtAudioFifo fifo;

protected:
    void run() override
    {
        QAudioSink sink(device, format);
        auto check = [&]() {
            if (sink.state() == QAudio::StoppedState && sink.error() != QAudio::NoError && !fifo.Failed())
            {
                cerr << "Qt Multimedia: audio output stopped, error " << int(sink.error()) << endl;
                fifo.Fail();
            }
        };
        const auto connection = QObject::connect(&sink, &QAudioSink::stateChanged, &sink, check);
        sink.start(&fifo);
        check();
        iSinkBufferMs = int(min<qint64>(500, format.durationForBytes(int(sink.bufferSize())) / 1000));
        started.release();
        if (!fifo.Failed())
            exec();
        QObject::disconnect(connection);
        sink.stop();
    }

private:
    const QAudioDevice device;
    const QAudioFormat format;
    QSemaphore started;
    int iSinkBufferMs = 0;
};

/* Sound interface ************************************************************/

CSoundOutQt::CSoundOutQt() : iSampleRate(0), iBufferSize(0), bBlocking(false)
{
}

CSoundOutQt::~CSoundOutQt()
{
    Close();
}

void CSoundOutQt::Enumerate(vector<string>& names, vector<string>& descriptions, string& defaultDevice)
{
    names.clear();
    descriptions.clear();
    for (const SQtOutput& output : listOutputs())
    {
        names.push_back(output.name);
        descriptions.push_back(output.device.isDefault() ? "default" : "");
        if (output.device.isDefault())
            defaultDevice = output.name;
    }
}

bool CSoundOutQt::Init(int iNewSampleRate, int iNewBufferSize, bool bNewBlocking)
{
    /* The receiver calls this at every change of the audio parameters: go on playing if nothing
       changes for the sound card */
    if (pThread && !pThread->fifo.Failed() && sDevice == sOpenDevice &&
        iNewSampleRate == iSampleRate && iNewBufferSize == iBufferSize && bNewBlocking == bBlocking)
        return false;

    Close();
    iSampleRate = iNewSampleRate;
    iBufferSize = iNewBufferSize;
    bBlocking = bNewBlocking;

    QAudioDevice device;
    if (sDevice.empty())
        device = QMediaDevices::defaultAudioOutput();
    else
        for (const SQtOutput& output : listOutputs())
            if (output.name == sDevice)
                device = output.device;
    if (device.isNull())
    {
        cerr << "Qt Multimedia: no audio output " << sDevice << endl;
        return true;
    }

    QAudioFormat format;
    format.setSampleRate(iSampleRate);
    format.setChannelCount(NUM_CHANNELS);
    format.setSampleFormat(QAudioFormat::Int16);
    if (!device.isFormatSupported(format))
    {
        cerr << "Qt Multimedia: " << device.description().toStdString() << " does not support "
             << iSampleRate << " Hz, 16 bit stereo" << endl;
        return true;
    }

    pThread.reset(new CQtAudioThread(device, format, iBufferSize * int(sizeof(short)),
        bBlocking ? PREBUFFER_BLOCKS : FIFO_BLOCKS));
    sOpenDevice = sDevice;
    return true;
}

/* Returns true on error, like the other drivers */
bool CSoundOutQt::Write(CVector<short>& psData)
{
    const int iBlockMs = iSampleRate > 0 ? psData.Size() / NUM_CHANNELS * 1000 / iSampleRate : 0;
    if (!pThread || pThread->fifo.Failed())
    {
        if (bBlocking) /* the caller relies on us for its speed */
            QThread::msleep(static_cast<unsigned long>(iBlockMs));
        return true;
    }
    const bool bWritten = pThread->fifo.Put(reinterpret_cast<const char*>(&psData[0]),
        size_t(psData.Size()) * sizeof(short), bBlocking ? BLOCKING_TIMEOUT_MS : 0);
    const bool bUnderrun = pThread->fifo.TakeUnderrun();
    return !bWritten || bUnderrun;
}

void CSoundOutQt::Close()
{
    if (pThread && bBlocking) /* the end of a transmission */
        pThread->Drain();
    pThread.reset();
}

string CSoundOutQt::GetVersion()
{
    return string("Qt Multimedia ") + qVersion();
}
