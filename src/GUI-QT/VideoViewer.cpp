// SPDX-License-Identifier: GPL-2.0-or-later
#include "VideoViewer.h"
#include "../main-Qt/crx.h"
#include "../datadecoding/DataDecoder.h"
#include <QLabel>
#include <QVBoxLayout>

class VideoViewer::Worker : public QObject
{
public:
    drmvideo::Decoder decoder;
};

VideoViewer::VideoViewer(CRx& receiver, QWidget* parent)
    : QDialog(parent), rx(receiver), screen(new QLabel(this)),
      status(new QLabel(this)), worker(new Worker)
{
    setWindowTitle(tr("DRM video"));
    resize(720,460);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(0);
    screen->setAlignment(Qt::AlignCenter);
    screen->setStyleSheet("background: black; color: white;");
    screen->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    screen->setMinimumSize(250,140);
    status->setTextFormat(Qt::PlainText);
    status->setMargin(8);
    layout->addWidget(screen,1);
    layout->addWidget(status);
    worker->moveToThread(&thread);
    connect(&thread,&QThread::finished,worker,&QObject::deleteLater);
    connect(&timer,&QTimer::timeout,this,&VideoViewer::poll);
    timer.setTimerType(Qt::PreciseTimer);
}

VideoViewer::~VideoViewer()
{
    thread.quit();
    thread.wait();
}

void VideoViewer::showEvent(QShowEvent* e)
{
    QDialog::showEvent(e);
    if (!thread.isRunning()) thread.start();
    clear(tr("Waiting for video"));
    timer.start(16);
}

void VideoViewer::hideEvent(QHideEvent* e)
{
    timer.stop();
    clear({});
    QDialog::hideEvent(e);
}

void VideoViewer::clear(const QString& message)
{
    ++session;
    restarting=true;
    clock.invalidate();
    current={};
    encoded.clear();
    ready.clear();
    screen->setText(message);
    status->clear();
    QMetaObject::invokeMethod(worker,[w=worker]{ w->decoder.reset(); },Qt::QueuedConnection);
}

void VideoViewer::poll()
{
    auto& params=*rx.GetParameters();
    params.Lock();
    const auto& selected=params.Service[params.GetCurSelDataService()];
    const bool active=CDataDecoder::GetAppType(selected.DataParam)==CDataDecoder::AT_VIDEO;
    const auto id=selected.iServiceID;
    const bool paired=params.GetCurSelDataService()==params.GetCurSelAudioService();
    const auto label=QString::fromStdString(selected.strLabel);
    params.Unlock();

    auto* source=rx.GetDataDecoder();
    if (!active || !source) {
        if (generation || service) clear(tr("Video service unavailable"));
        generation=service=0;
        return;
    }
    auto batch=source->TakeVideo(id);
    if (!paired) batch.audio.reset();
    if (service!=id || generation!=batch.generation) {
        clear(tr("Waiting for a complete video sequence"));
        service=id;
        generation=batch.generation;
    }
    if (batch.unsupported && batch.units.empty() && ready.empty() && encoded.empty() && !busy) {
        if (!restarting) clear(tr("AV2 playback is unavailable"));
        screen->setText(tr("AV2 playback is unavailable"));
        return;
    }
    const uint64_t ticks=rx.isModeE() ? 9000 : 36000;
    for (auto& au : batch.units) {
        if (!drmvideo::Decoder::supports(au.codec)) {
            clear(au.codec == drmvideo::Codec::HEVC ? tr("HEVC playback is unavailable")
                                                   : tr("VVC playback is unavailable"));
            return;
        }
        if (encoded.size()>=drmvideo::maxQueuedUnits) {
            auto backlog=std::move(encoded);
            clear(tr("Catching up with video"));
            drmvideo::trimBacklog(backlog,au.randomAccess);
            encoded.swap(backlog);
            if (!encoded.empty()) {
                restarting=false;
                clock.start();
                base=encoded.front().frame*ticks+encoded.front().delta;
            }
        }
        if (restarting && !au.randomAccess) continue;
        if (restarting) {
            restarting=false;
            clock.start();
            // Join at the current programme position. A queued key picture
            // can be several seconds old when opening the viewer mid-service.
            base=batch.frame*ticks;
        }
        encoded.push_back(std::move(au));
    }

    // One in-flight job bounds thread handoff. Never decode under the
    // receiver lock or on the GUI thread.
    if (!busy && !encoded.empty() && ready.size()<30) {
        busy=true;
        auto au=std::move(encoded.front());
        encoded.pop_front();
        QMetaObject::invokeMethod(worker,[this,token=session,ticks,au=std::move(au)]() mutable {
            std::vector<drmvideo::Picture> pictures;
            bool failed=false;
            try {
                pictures=worker->decoder.decode(au,ticks);
            } catch (const std::exception&) {
                worker->decoder.reset();
                failed=true;
            }
            QMetaObject::invokeMethod(this,[this,token,failed,pictures=std::move(pictures)]() mutable {
                busy=false;
                if (token!=session) return;
                if (failed) {
                    status->setText(tr("Decode error · waiting for the next key picture"));
                    return;
                }
                for (auto& picture : pictures) ready.push_back(std::move(picture));
            },Qt::QueuedConnection);
        },Qt::QueuedConnection);
    }

    if (!clock.isValid()) return;
    const auto instant=playout::Clock::now();
    if (batch.audio && instant>batch.audio->endTime+std::chrono::seconds(2)) {
        clear(tr("Waiting for audio playback"));
        return;
    }
    const auto now=batch.audio ? batch.audio->position(instant)
                               : base+uint64_t(clock.elapsed())*90;
    bool update=false;
    while (!ready.empty() && ready.front().pts<=now) {
        current=std::move(ready.front());
        ready.pop_front();
        update=true;
    }
    if (update) {
        display();
        const auto fps = source->VideoRates(id, rx.isModeE()).fps;
        status->setText(tr("%1   ·   %2   ·   %3 × %4")
                        .arg(label, current.codec == drmvideo::Codec::HEVC ? tr("H.265 / HEVC") : tr("H.266 / VVC"))
                        .arg(current.image.width()).arg(current.image.height())
                        + (fps ? tr("   ·   %1 fps").arg(fps, 0, 'g', 3) : QString())
                        + (batch.audio ? tr("   ·   Audio clock") : tr("   ·   Local timer")));
    } else if (ready.empty() && encoded.empty() && !busy &&
               now>(current.image.isNull() ? base+450000 : current.pts+180000)) {
        clear(tr("Waiting for video"));
    }
}

void VideoViewer::display()
{
    if (current.image.isNull()) return;
    const double aspect=current.displayAspect;
    const int width=std::min(screen->width(),qRound(screen->height()*aspect));
    screen->setPixmap(QPixmap::fromImage(current.image).scaled(
        width,qRound(width/aspect),Qt::IgnoreAspectRatio,Qt::SmoothTransformation));
}

void VideoViewer::resizeEvent(QResizeEvent* e)
{
    QDialog::resizeEvent(e);
    display();
}
