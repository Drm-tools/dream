// SPDX-License-Identifier: GPL-2.0-or-later
#include "AacStream.h"
#if defined(QT_NETWORK_LIB) && defined(HAVE_LIBFDK_AAC)
#include "../resample/caudioresample.h"
#include <fdk-aac/aacdecoder_lib.h>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QThread>
#include <QTimer>
#include <algorithm>
#include <array>
#include <condition_variable>
#include <deque>
#include <iostream>
#include <mutex>
#include <stdexcept>

namespace {
using namespace std::chrono_literals;

// An Icecast listener can join halfway through an access unit. Require
// two consecutive headers before choosing a transport for the decoder.
int frameSize(const unsigned char* p, TRANSPORT_TYPE type)
{
    if (type == TT_MP4_LOAS)
        return p[0] == 0x56 && (p[1]&0xe0) == 0xe0 ? 3 + ((p[1]&31)<<8) + p[2] : 0;
    if (p[0] != 0xff || (p[1]&0xf6) != 0xf0 || ((p[2]>>2)&15) > 12) return 0;
    const int size = ((p[3]&3)<<11) | (p[4]<<3) | (p[5]>>5);
    return size >= 7 ? size : 0;
}

class AacStream final : public CSoundInInterface {
    const std::atomic<bool>& stop;
    QUrl url;
    std::unique_ptr<QThread> worker;
    std::atomic<bool> closing{false};
    std::mutex lock;
    std::condition_variable changed;
    std::deque<short> samples;
    std::exception_ptr failure;
    bool ended = false;
    std::atomic<bool> eof{false};
    int outputRate = 0, inputRate = 0;
    CAudioResample converter[2];
    CVector<_REAL> in, out;
    std::deque<short> decoded;

    bool cancelled() const { return stop || closing || Interrupted(); }

    // Convert integral 400 ms windows, padding the last one on clean EOF.
    void resample()
    {
        const int frames = std::min(int(decoded.size()/2),in.Size());
        std::vector<short> pcm(2*((out.Size()*frames)/in.Size()));
        for (int ch=0; ch<2; ++ch) {
            for (int i=0; i<in.Size(); ++i)
                in[i] = i<frames ? decoded[2*i+ch] : 0;
            converter[ch].Resample(in,out);
            for (size_t i=0; i<pcm.size()/2; ++i)
                pcm[2*i+ch] = short(std::clamp(out[int(i)],_REAL(-32768),_REAL(32767)));
        }
        decoded.erase(decoded.begin(),decoded.begin()+2*frames);
        queue(pcm);
    }

    void push(const INT_PCM* data, const CStreamInfo& info)
    {
        if (info.numChannels < 1 || info.numChannels > 2 || info.frameSize <= 0 ||
            info.frameSize > 4096 || info.sampleRate < 8000 || info.sampleRate > 96000 ||
            info.sampleRate%5 || (inputRate && inputRate != info.sampleRate))
            throw std::runtime_error("Unsupported or changing AAC stream format");
        if (!inputRate) {
            inputRate = info.sampleRate;
            std::cerr << "Icecast AAC " << inputRate << " Hz, " << info.numChannels
                      << " channel(s), TX PCM " << outputRate << " Hz" << std::endl;
            if (inputRate != outputRate) {
                // Both 44.1 kHz and 48 kHz yield integral 400 ms blocks.
                for (auto& c : converter) c.Init(outputRate*2/5,inputRate,outputRate);
                in.Init(converter[0].GetMaxInputSize());
                out.Init(outputRate*2/5);
            }
        }
        for (int i=0; i<info.frameSize; ++i) {
            decoded.push_back(data[i*info.numChannels]);
            decoded.push_back(data[(i+1)*info.numChannels-1]);
        }
        if (inputRate == outputRate) {
            queue(decoded);
            decoded.clear();
        } else {
            while (decoded.size() >= size_t(2*in.Size()) && !cancelled())
                resample();
        }
    }

    template<class Block>
    void queue(const Block& block)
    {
        std::unique_lock<std::mutex> guard(lock);
        while (!cancelled() && samples.size() >= size_t(outputRate)*2*3)
            changed.wait_for(guard,50ms);
        if (cancelled()) return;
        samples.insert(samples.end(),block.begin(),block.end());
        changed.notify_one();
    }

    void receive()
    {
        QNetworkAccessManager manager;
        QNetworkRequest request(url);
        request.setRawHeader("Icy-MetaData","0");
        request.setTransferTimeout(8000);
        auto* reply = manager.get(request);
        reply->setReadBufferSize(65536);
        QEventLoop wait;
        QObject::connect(reply,&QNetworkReply::readyRead,&wait,&QEventLoop::quit);
        QObject::connect(reply,&QNetworkReply::finished,&wait,&QEventLoop::quit);
        QTimer poll;
        QObject::connect(&poll,&QTimer::timeout,&wait,&QEventLoop::quit);
        poll.start(50);
        QByteArray bytes;
        std::unique_ptr<AAC_DECODER_INSTANCE,decltype(&aacDecoder_Close)> decoder(nullptr,aacDecoder_Close);
        std::array<INT_PCM,8192> pcm{};
        int failures = 0;
        while (!cancelled()) {
            if (!reply->bytesAvailable()) {
                if (reply->isFinished()) break;
                wait.exec();
                continue;
            }
            if (reply->error() != QNetworkReply::NoError) break;
            if (reply->rawHeader("icy-metaint").toInt() > 0)
                throw std::runtime_error("AAC server ignored the request to disable ICY metadata");
            bytes.append(reply->read(4096));
            if (!decoder) {
                const auto* p = reinterpret_cast<const unsigned char*>(bytes.constData());
                for (int i=0; i+7<=bytes.size(); ++i) {
                    const auto type = p[i]==0x56 ? TT_MP4_LOAS : TT_MP4_ADTS;
                    const int size = frameSize(p+i,type);
                    if (!size || i+size+7>bytes.size() || !frameSize(p+i+size,type)) continue;
                    decoder.reset(aacDecoder_Open(type,1));
                    if (!decoder) throw std::runtime_error("Cannot initialize FDK AAC decoder");
                    std::cerr << "Icecast " << (type==TT_MP4_LOAS ? "LOAS" : "ADTS")
                              << ", skipped " << i << " bytes on join" << std::endl;
                    bytes.remove(0,i);
                    break;
                }
                if (!decoder) {
                    if (bytes.size()>32768)
                        throw std::runtime_error("Expected an AAC Icecast mount in ADTS or LOAS format");
                    continue;
                }
            }
            while (!bytes.isEmpty() && !cancelled()) {
                auto* p = reinterpret_cast<UCHAR*>(bytes.data());
                const UINT count = UINT(bytes.size());
                UINT left = count;
                if (aacDecoder_Fill(decoder.get(),&p,&count,&left) != AAC_DEC_OK)
                    throw std::runtime_error("FDK could not read AAC input");
                bytes.remove(0,count-left);
                bool progress = left < count;
                while (!cancelled()) {
                    const auto rc = aacDecoder_DecodeFrame(decoder.get(),pcm.data(),int(pcm.size()),0);
                    if (rc == AAC_DEC_NOT_ENOUGH_BITS) break;
                    if (rc != AAC_DEC_OK) {
                        if (++failures>64) throw std::runtime_error("Cannot synchronize to AAC input");
                        continue;
                    }
                    progress = true;
                    failures = 0;
                    push(pcm.data(),*aacDecoder_GetStreamInfo(decoder.get()));
                }
                if (!progress) throw std::runtime_error("AAC decoder stalled");
            }
        }
        if (cancelled()) return;
        if (reply->error()!=QNetworkReply::NoError)
            throw std::runtime_error("Icecast connection failed (HTTP " +
                std::to_string(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt())+")");
        if (!inputRate) throw std::runtime_error("No decodable AAC frames on this mount");
        if (!decoded.empty()) resample();
    }

public:
    AacStream(const std::string& path, const std::atomic<bool>& cancel) : stop(cancel) { SetItem(path); }
    ~AacStream() override { Close(); }
    void Enumerate(std::vector<std::string>&,std::vector<std::string>&,std::string&) override {}
    void SetItem(std::string path) override {
        url = QUrl(QString::fromStdString(path), QUrl::StrictMode);
        if (!url.isValid() || url.host().isEmpty() ||
            (url.scheme()!="http" && url.scheme()!="https"))
            throw std::invalid_argument("Enter an HTTP or HTTPS Icecast AAC mount URL");
    }
    std::string GetItemName() override { return url.toString(QUrl::RemoveUserInfo).toStdString(); }
    std::string GetVersion() override { return "Icecast AAC (FDK)"; }
    CSoundInInterface* GetItem() override { return this; }
    bool Init(int rate,int,bool) override {
        Close();
        ResetInterrupt();
        closing = false;
        outputRate = rate;
        inputRate = 0;
        ended = false;
        eof = false;
        failure = nullptr;
        samples.clear();
        decoded.clear();
        worker.reset(QThread::create([this] {
            std::exception_ptr error;
            try { receive(); } catch (...) { error = std::current_exception(); }
            std::lock_guard<std::mutex> guard(lock);
            failure = error;
            ended = true;
            changed.notify_all();
        }));
        worker->start();
        return true;
    }
    bool Read(CVector<short>& block,CParameter&) override {
        std::unique_lock<std::mutex> guard(lock);
        while (!cancelled() && !ended && samples.size()<size_t(block.Size()))
            changed.wait_for(guard,50ms);
        block.Reset(0);
        if (cancelled()) return false;
        if (failure) std::rethrow_exception(failure);
        const auto n = std::min(samples.size(),size_t(block.Size()));
        std::copy_n(samples.begin(),n,block.begin());
        samples.erase(samples.begin(),samples.begin()+n);
        eof = ended && !n;
        changed.notify_one();
        return false;
    }
    bool IsEof() override { return eof; }
    void Close() override {
        closing = true;
        changed.notify_all();
        if (worker) worker->wait();
        worker.reset();
    }
};
}

std::unique_ptr<CSoundInInterface> makeAacStream(const std::string& url, const std::atomic<bool>& stop)
{
    return std::make_unique<AacStream>(url,stop);
}
#endif
