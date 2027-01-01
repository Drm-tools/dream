// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../drtv/VideoTx.h"
#include <QGroupBox>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class VideoTxPanel : public QGroupBox {
public:
    explicit VideoTxPanel(const video_tx::Options&);
    void setMode(bool wide);
    bool prepare(video_tx::Options&);
    void refresh(const video_tx::Options&);
    void reset();
    void setRunning(bool running) { controlsBox->setEnabled(!running); }

private:
    QWidget* controlsBox;
    QComboBox *source, *codec, *audio, *size, *rate, *aspect, *mic;
    QLineEdit *location;
    QLineEdit *signLanguage;
    QCheckBox* loop;
    QSpinBox *quality, *buffer;
    QLabel *preview, *stats;
    bool custom = false, customBuffer = false, wideMode = false;
};
