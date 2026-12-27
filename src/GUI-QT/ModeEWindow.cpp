// SPDX-License-Identifier: GPL-2.0-or-later
#include "fdrmdialog.h"
#include <QComboBox>
#include <QFileDialog>
#include <QLineEdit>
#include <QSpinBox>
#ifdef USE_SOAPYSDR
#include "../sound/drm_soapySDR.h"
#endif

void FDRMDialog::initModeE()
{
    const bool initial = Settings.Get("command","mode-e",false);
    modee::Options options(Settings);
    if (!initial) {
        options.file.clear();
        options.wav.clear();
    }
    auto playback = pSoundCardMenu->playbackMenu(this);
    menuBar()->insertMenu(menuHelp->menuAction(),playback);
    auto row = new QHBoxLayout;
    auto mode = new QComboBox;
    mode->addItems({tr("DRM (A–D)"),tr("DRM+ (E)")});
    row->addWidget(mode);
    auto source = new QComboBox;
    source->addItem(tr("192 kS/s I/Q file"));
    row->addWidget(source);
    auto start = new QPushButton(tr("Start"));
    row->addWidget(start);
    verticalLayout->insertLayout(0,row);

    auto inputs = new QWidget;
    auto input = new QHBoxLayout(inputs);
    input->setContentsMargins(0,0,0,0);
    verticalLayout->insertWidget(1,inputs);
    auto file = new QLineEdit(QString::fromStdString(options.file));
    file->setPlaceholderText(tr("I/Q recording"));
    auto browse = new QPushButton(tr("Browse…"));
    input->addWidget(file,1);
    input->addWidget(browse);
    connect(browse,&QPushButton::clicked,this,[this,file] {
        auto path = QFileDialog::getOpenFileName(this,tr("Open Mode E recording"),
            file->text(),tr("I/Q recordings (*.iq192 *.wav *.flac);;All files (*)"));
        if (!path.isEmpty()) file->setText(path);
    });
    auto status = new QLabel;
    status->setWordWrap(true);
    status->setTextFormat(Qt::PlainText);
    verticalLayout->insertWidget(2,status);
#ifdef USE_SOAPYSDR
    source->addItem(tr("SoapySDR receiver"));
    auto device = new QComboBox;
    device->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    auto find = new QPushButton(tr("Find"));
    auto frequency = new QSpinBox;
    frequency->setRange(1,300000);
    frequency->setSuffix(" kHz");
    frequency->setValue(options.frequencyKHz > 0 ? options.frequencyKHz : 100000);
    if (options.radio.find("SoapySDR device #") == 0) {
        device->addItem(QString::fromStdString(options.radio));
        if (options.file.empty()) source->setCurrentIndex(1);
    }
    input->addWidget(device,1);
    input->addWidget(find);
    input->addWidget(frequency);
    connect(find,&QPushButton::clicked,this,[=] {
        try {
            CSoapySDRIn radio;
            std::vector<std::string> names, descriptions;
            std::string first;
            radio.Enumerate(names,descriptions,first);
            device->clear();
            for (size_t i = 0; i < names.size(); ++i) {
                device->addItem(QString::fromStdString(names[i]));
                device->setItemData(int(i),QString::fromStdString(descriptions[i]),Qt::ToolTipRole);
            }
            status->setText(tr("%1 receiver(s) found").arg(names.size()));
        } catch (const std::exception& e) { status->setText(QString::fromLocal8Bit(e.what())); }
    });
#endif
    auto showInput = [=](int index) {
        file->setVisible(!index);
        browse->setVisible(!index);
#ifdef USE_SOAPYSDR
        device->setVisible(index);
        find->setVisible(index);
        frequency->setVisible(index);
#endif
    };
    connect(source,&QComboBox::currentIndexChanged,this,showInput);
    showInput(source->currentIndex());

    auto idle = [=](bool enabled) {
        playback->setEnabled(enabled);
        source->setEnabled(enabled);
        inputs->setEnabled(enabled);
        mode->setEnabled(enabled);
        start->setEnabled(true);
        start->setText(enabled ? tr("Start") : tr("Stop"));
    };
    auto selectMode = [=](int index) {
        const bool wide = index == 1;
        rx.setModeE(wide);
        source->setVisible(wide);
        inputs->setVisible(wide);
        status->setVisible(wide);
        start->setVisible(wide);
        pFileMenu->showInputActions(!wide);
        playback->menuAction()->setVisible(wide && options.wav.empty() && options.output != "null");
        menu_View->menuAction()->setVisible(!wide);
        menu_Settings->menuAction()->setVisible(!wide);
        ClearDisplay();
        setBars(0);
        for (auto led : {CLED_FAC,CLED_SDC,CLED_MSC}) SetStatus(led,NOT_PRESENT);
        ProgrInputLevel->setValue(-50);
        if (wide) {
            mode->setEnabled(false);
            playback->setEnabled(false);
            start->setEnabled(false);
            status->setText(tr("Switching receiver…"));
            LabelServiceLabel->setText(tr("DRM+"));
            setWindowTitle(tr("Dream — DRM+ (Mode E)"));
        } else {
            mode->setEnabled(false);
            UpdateWindowTitle(QString::fromStdString(rx.GetInputDevice()));
        }
    };
    connect(&rx,&CRx::drmModeStarted,this,[mode] { mode->setEnabled(true); });
    connect(mode,&QComboBox::currentIndexChanged,this,selectMode);
    rx.modeEControl.service = options.service;
    rx.modeEControl.update = [this,status](const modee::Progress& p) {
        QMetaObject::invokeMethod(this,[this,status,p] {
            if (!rx.isModeE()) return;
            status->setText(p.status.frame < 0 ? tr("Acquiring…") :
                tr("%1-QAM · %2 Hz offset%3").arg(p.mux.qam16 ? 16 : 4)
                .arg(qRound(p.status.offsetHz)).arg(p.status.inverted ? tr(" · Inverted I/Q") : QString()));
            displayModeE(p);
        },Qt::QueuedConnection);
    };
    bool autoStart = initial && !options.file.empty();
    connect(&rx,&CRx::modeEReady,this,[=]() mutable {
        ChangeGUIModeToDRM();
        idle(true);
        status->setText(tr("Ready · 100 kHz channel"));
        if (autoStart) start->click();
        autoStart = false;
    });
    connect(&rx,&CRx::modeEFinished,this,[=](const QString& result) {
        status->setText(result);
        idle(true);
        for (auto button : pButtonGroup->buttons()) button->setEnabled(false);
        if (rx.modeEControl.stop) {
            ClearDisplay();
            LabelServiceLabel->setText(tr("Stopped"));
        }
        for (auto led : {CLED_FAC,CLED_SDC,CLED_MSC}) SetStatus(led,NOT_PRESENT);
        ProgrInputLevel->setValue(-50);
    });
    connect(start,&QPushButton::clicked,this,[=]() mutable {
        if (!mode->isEnabled()) {
            rx.modeEControl.stop = true;
            start->setText(tr("Stopping…"));
            start->setEnabled(false);
            return;
        }
        if (source->currentIndex() == 0 && file->text().isEmpty()) {
            browse->click();
            if (file->text().isEmpty()) return;
        }
        options.file = source->currentIndex() ? "" : file->text().toStdString();
#ifdef USE_SOAPYSDR
        if (source->currentIndex() && !device->count()) {
            find->click();
            if (!device->count()) return;
        }
        options.radio = device->currentText().toStdString();
        options.frequencyKHz = frequency->value();
#endif
        ClearDisplay();
        rx.modeEControl.service = options.service;
        idle(false);
        status->setText(tr("Acquiring…"));
        rx.modeEControl.stop = false;
        QMetaObject::invokeMethod(&rx,[this,options] { rx.runModeE(options); },Qt::QueuedConnection);
    });
    if (initial) mode->setCurrentIndex(1);
    else selectMode(0);
}

void FDRMDialog::displayModeE(const modee::Progress& p)
{
    const bool locked = p.status.frame >= 0;
    SetStatus(CLED_FAC,locked ? RX_OK : NOT_PRESENT);
    if (p.status.frame <= 0)
        SetStatus(CLED_SDC,!locked ? NOT_PRESENT : p.status.sdc ? RX_OK : CRC_ERROR);
    SetStatus(CLED_MSC,!locked || p.selected < 0 ? NOT_PRESENT :
              p.audioOK ? RX_OK : p.errors ? CRC_ERROR : NOT_PRESENT);
    ProgrInputLevel->setValue(p.status.levelDb);
    if (!locked || p.selected < 0) ClearDisplay();
    if (!locked) return;
    for (int i = 0; i < 4; ++i) {
        const auto& svc = p.mux.services[i];
        serviceLabels[i]->setTextFormat(Qt::PlainText);
        serviceLabels[i]->setText(QString::fromStdString(svc.label));
        pButtonGroup->button(i)->setEnabled(svc.stream >= 0);
    }
    if (p.selected < 0) LabelServiceLabel->setText(tr("DRM+"));
    if (p.selected >= 0) {
        const auto& svc = p.mux.services[p.selected];
        if (svc.stream >= 0 && svc.stream < 4) {
            pButtonGroup->button(p.selected)->setChecked(true);
            CService service;
            service.strLabel = svc.label;
            service.iServiceID = svc.id;
            service.eAudDataFlag = CService::SF_AUDIO;
            service.AudioParam = p.audioParams;
            showServiceInfo(service);
            const auto& stream = p.mux.streams[svc.stream];
            LabelBitrate->setText(tr("%1 kbps").arg((stream.high+stream.low)*0.08,0,'f',2));
        }
    }
    TextTextMessage->setEnabled(true);
    TextTextMessage->setText(tr("<center>FAC %1 · SDC %2 · MSC %3<br>Audio %4 frames<br>%5 errors · %6 Hz</center>")
        .arg(p.fac).arg(p.sdc).arg(p.msc).arg(p.audio).arg(p.errors).arg(p.rate));
}
