// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "VideoDecoder.h"
#include <QDialog>
#include <QElapsedTimer>
#include <QThread>
#include <QTimer>

class CRx;
class QLabel;

class VideoViewer : public QDialog
{
public:
    VideoViewer(CRx&, QWidget*);
    ~VideoViewer() override;

protected:
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void resizeEvent(QResizeEvent*) override;

private:
    class Worker;
    void poll();
    void clear(const QString&);
    void display();

    CRx& rx;
    QLabel* screen;
    QLabel* status;
    QTimer timer;
    QThread thread;
    Worker* worker;
    bool busy = false, restarting = true;
    uint64_t session = 0, generation = 0, base = 0;
    uint32_t service = 0;
    QElapsedTimer clock;
    std::deque<drmvideo::AccessUnit> encoded;
    std::deque<drmvideo::Picture> ready;
    drmvideo::Picture current{};
};
