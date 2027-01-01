// SPDX-License-Identifier: GPL-2.0-or-later
#include "../DRMApplicationIds.h"
#include <drtv/drtv.hpp>
#include "VideoTxPanel.h"
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardPaths>
#include <algorithm>

using video_tx::Options;

VideoTxPanel::VideoTxPanel(const Options& o) : QGroupBox(tr("DRTV"))
{
    auto row = new QHBoxLayout(this);
    auto column = new QVBoxLayout;
    row->addLayout(column,1);
    controlsBox = new QWidget;
    column->addWidget(controlsBox);
    auto form = new QFormLayout(controlsBox);
    form->setContentsMargins(0,0,0,0);
    auto input = new QHBoxLayout;
    source = new QComboBox;
    source->addItem(tr("File"),int(Options::Source::File));
    source->addItem(tr("Stream"),int(Options::Source::Stream));
#ifdef Q_OS_LINUX
    source->addItem(tr("Camera"),int(Options::Source::Camera));
#endif
    location = new QLineEdit;
    location->setClearButtonEnabled(true);
    auto browse = new QPushButton(tr("Browse…"));
    input->addWidget(source);
    input->addWidget(location,1);
    input->addWidget(browse);
    form->addRow(tr("Source"),input);
    loop = new QCheckBox(tr("Loop file"));
    loop->setChecked(o.loop);
    form->addRow(QString(),loop);
    mic = new QComboBox;
    mic->setEditable(true);
    mic->addItems({"default","pulse:default"});
    mic->setCurrentText(QString::fromStdString(o.microphone));
    mic->setToolTip(tr("Choose the ALSA or PulseAudio default, or enter an ALSA device name or pulse:source."));
    form->addRow(tr("Audio input"),mic);
    connect(browse,&QPushButton::clicked,this,[this] {
        const auto file = QFileDialog::getOpenFileName(this,tr("Open video with audio"));
        if (!file.isEmpty()) location->setText(file);
    });
    auto changeSource = [this,browse,form] {
        const auto kind = Options::Source(source->currentData().toInt());
        const bool camera = kind==Options::Source::Camera;
        browse->setVisible(kind==Options::Source::File);
        form->setRowVisible(loop,kind==Options::Source::File);
        form->setRowVisible(mic,camera);
        location->setPlaceholderText(kind==Options::Source::Stream ? tr("Stream URL") : tr("Video with audio"));
        location->setText(camera ? "/dev/video0" : "");
    };
    connect(source,&QComboBox::currentIndexChanged,this,changeSource);
    source->setCurrentIndex(source->findData(int(o.source)));
    changeSource();
    if (o.enabled()) location->setText(QString::fromStdString(o.path));

    codec = new QComboBox;
    if (drtv::hevc_available()) codec->addItem(tr("H.265 / HEVC"),int(Options::Codec::HEVC));
    codec->addItem(tr("H.266 / VVC"),int(Options::Codec::VVC));
    codec->setCurrentIndex(codec->findData(int(o.codec)));
    form->addRow(tr("Video codec"),codec);
    signLanguage = new QLineEdit(QString::fromStdString(o.signLanguage));
    signLanguage->setPlaceholderText(tr("Optional ISO 639-3 code, e.g. bzs for Libras"));
    signLanguage->setClearButtonEnabled(true);
    form->addRow(tr("Sign language"),signLanguage);
    audio = new QComboBox;
    audio->addItem(tr("AAC mono"),false);
#ifdef HAVE_LIBFDK_XHE_AAC
    audio->addItem(tr("xHE-AAC mono · 48 kHz"),true);
    audio->setCurrentIndex(o.xhe ? 1 : 0);
#endif
    form->addRow(tr("Audio codec"),audio);
    auto format = new QHBoxLayout;
    size = new QComboBox;
    size->addItems({"160x120","192x144","256x144","320x180","320x240","336x188","512x288","720x480","720x576","854x480","960x540","960x576"});
    rate = new QComboBox;
    for (int n : {16,20,25,30,50,60}) rate->addItem(tr("%1 fps").arg(n/2.),n);
    aspect = new QComboBox;
    aspect->addItems({"16:9","4:3"});
    for (auto box : {size,rate,aspect}) {
        format->addWidget(box);
        connect(box,&QComboBox::activated,this,[this]{ custom=true; });
    }
    form->addRow(tr("Picture"),format);
    auto controls = new QHBoxLayout;
    quality = new QSpinBox;
    quality->setRange(0,o.codec == Options::Codec::HEVC ? 51 : 63);
    quality->setToolTip(tr("Lower QP improves quality and uses more capacity. Rate and QP adapt every two seconds."));
    buffer = new QSpinBox;
    buffer->setRange(0,60);
    buffer->setSingleStep(2);
    buffer->setSuffix(tr(" s"));
    buffer->setValue(int(o.buffer));
    customBuffer = o.customBuffer;
    connect(buffer,&QSpinBox::valueChanged,this,[this]{ customBuffer=true; });
    connect(codec,&QComboBox::currentIndexChanged,this,[this] {
        const auto choice = Options::Codec(codec->currentData().toInt());
        const QSignalBlocker block(buffer), blockQuality(quality);
        if (!customBuffer) buffer->setValue(int(Options::reserve(choice)));
        quality->setMaximum(choice == Options::Codec::HEVC ? 51 : 63);
        setMode(wideMode);
    });
    buffer->setToolTip(tr("Extra buffering in even seconds, in addition to the 6 s programme delay."));
    controls->addWidget(quality);
    controls->addWidget(new QLabel(tr("Extra buffer")));
    controls->addWidget(buffer);
    controls->addStretch();
    form->addRow(tr("Initial QP"),controls);
    if (o.enabled()) {
        custom = true;
        const auto choose = [](QComboBox* box, const QString& s) {
            if (box->findText(s)<0) box->addItem(s);
            box->setCurrentText(s);
        };
        choose(size,QString("%1x%2").arg(o.width).arg(o.height));
        choose(aspect,QString("%1:%2").arg(o.aspectX).arg(o.aspectY));
        rate->setCurrentIndex(rate->findData(int(o.pictures)));
        quality->setValue(o.qp);
    }
    connect(quality,&QSpinBox::valueChanged,this,[this]{ custom=true; });
    stats = new QLabel;
    stats->setWordWrap(true);
    column->addWidget(stats);
    preview = new QLabel;
    preview->setFixedSize(192,108);
    preview->setAlignment(Qt::AlignCenter);
    preview->setStyleSheet("background: #15191e; color: #d7dce2;");
    row->addWidget(preview);
    reset();
}

void VideoTxPanel::setMode(bool wide)
{
    wideMode = wide;
    setTitle(tr("DRTV"));
    audio->setItemText(0,wide ? tr("AAC-LC mono · 10 kbit/s") : tr("HE-AAC mono"));
    if (custom) return;
    size->setCurrentText(wide ? "336x188" : "160x120");
    rate->setCurrentIndex(rate->findData(wide ? 30 : 16));
    aspect->setCurrentText(wide ? "16:9" : "4:3");
    const QSignalBlocker block(quality);
    quality->setValue(Options::initialQp(Options::Codec(codec->currentData().toInt()),wide));
}

bool VideoTxPanel::prepare(Options& o)
{
    if (QStandardPaths::findExecutable("ffmpeg").isEmpty() || location->text().trimmed().isEmpty() ||
        buffer->value()%2) {
        QMessageBox::warning(this,tr("Video input"),tr("Select a source with audio, use an even buffer duration and ensure ffmpeg is on PATH."));
        return false;
    }
    o.signLanguage=signLanguage->text().trimmed().toLower().toStdString();
    if (!o.signLanguage.empty() && !drmapp::validLanguageCode(o.signLanguage)) {
        QMessageBox::warning(this,tr("Sign language"),tr("Enter a three-letter ISO 639-3 code such as bzs for Libras, or leave the field blank."));
        return false;
    }
    const auto raster = size->currentText().split('x');
    const auto dar = aspect->currentText().split(':');
    o.source=Options::Source(source->currentData().toInt());
    o.path=location->text().trimmed().toStdString();
    o.microphone=mic->currentText().trimmed().toStdString();
    o.loop=loop->isChecked() && o.source==Options::Source::File;
    o.width=raster.at(0).toUInt();
    o.height=raster.at(1).toUInt();
    o.aspectX=dar.at(0).toUInt();
    o.aspectY=dar.at(1).toUInt();
    o.pictures=rate->currentData().toUInt();
    o.codec=Options::Codec(codec->currentData().toInt());
    o.xhe=audio->currentData().toBool();
    o.customBuffer=customBuffer;
    o.qp=quality->value();
    o.buffer=unsigned(buffer->value());
    o.monitor=std::make_shared<video_tx::Monitor>();
    stats->setText(tr("Starting capture · %1 s programme delay").arg(6+o.buffer));
    return true;
}

void VideoTxPanel::refresh(const Options& o)
{
    if (!o.monitor) return;
    std::vector<uint8_t> pixels;
    std::string status;
    {
        std::lock_guard<std::mutex> guard(o.monitor->lock);
        pixels.swap(o.monitor->preview);
        status=o.monitor->status;
    }
    if (!status.empty()) stats->setText(QString::fromStdString(status));
    if (pixels.size()!=o.width*o.height*3/2) return;
    // Convert only the thumbnail, on the GUI thread. Input is limited-range I420.
    const auto canvas=QSize(int(o.aspectX),int(o.aspectY)).scaled(preview->size(),Qt::KeepAspectRatio);
    QImage image(canvas,QImage::Format_RGB32);
    auto clip=[](int x){return std::clamp(x>>8,0,255);};
    for (int y=0;y<image.height();++y) {
        auto* line=reinterpret_cast<QRgb*>(image.scanLine(y));
        const auto j=unsigned(y)*o.height/unsigned(image.height());
        for (int x=0;x<image.width();++x) {
            const auto i=unsigned(x)*o.width/unsigned(image.width());
            const auto uv=o.width*o.height+j/2*o.width/2+i/2;
            const int l=298*(pixels[j*o.width+i]-16)+128;
            const int u=pixels[uv]-128, v=pixels[uv+o.width*o.height/4]-128;
            line[x]=qRgb(clip(l+409*v),clip(l-100*u-208*v),clip(l+516*u));
        }
    }
    preview->setPixmap(QPixmap::fromImage(image));
}

void VideoTxPanel::reset()
{
    preview->setText(tr("Source preview"));
    stats->setText(tr("Automatic rate control · Tentative RT ID 0x%1").arg(drmapp::Video, 4, 16));
}
