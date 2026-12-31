// SPDX-License-Identifier: GPL-2.0-or-later
#include "fdrmdialog.h"
#include "../util/Settings.h"
#ifdef USE_SOAPYSDR
#include "SoapyRxPanel.h"
#endif
#include <QComboBox>
#include <QFileInfo>
#include <QLineEdit>
#include <QSignalBlocker>
#include <QSpinBox>

void FDRMDialog::initReceiverInput()
{
    const bool initial = Settings.Get("command","mode-e",false);
    modee::Options options(Settings);
    options.evaluate = true;
    if (!initial) {
        options.file.clear();
        options.wav.clear();
    }
    auto playback = pSoundCardMenu->playbackMenu(this);
    menuBar()->insertMenu(menuHelp->menuAction(),playback);
    auto row = new QHBoxLayout;
    auto mode = new QComboBox;
    mode->addItems({tr("DRM30 (A–D)"),tr("DRM+ (E)"),tr("DRM30-4QAM_MSC (lab)")});
    row->addWidget(mode);
    auto source = new QComboBox;
    source->setAccessibleName(tr("Signal input"));
    source->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    source->setMinimumContentsLength(17);
    row->addWidget(source,1);
    auto start = new QPushButton(tr("Start"));
    row->addWidget(start);
    verticalLayout->insertLayout(0,row);

    auto inputs = new QWidget;
    auto input = new QHBoxLayout(inputs);
    input->setContentsMargins(0,0,0,0);
    verticalLayout->insertWidget(1,inputs);
    auto file = new QLineEdit;
    file->setReadOnly(true);
    file->setPlaceholderText(tr("Choose a recording"));
    auto browse = new QPushButton(tr("Browse…"));
    input->addWidget(file,1);
    input->addWidget(browse);
    auto find = new QPushButton(tr("Find devices"));
    auto frequency = new QSpinBox;
    frequency->setRange(1, MAX_RF_FREQ);
    frequency->setSuffix(" kHz");
    frequency->setValue(options.frequencyKHz > 0 ? options.frequencyKHz : 100000);
#ifdef USE_SOAPYSDR
    auto panel = centralwidget->findChild<SoapyRxPanel*>(QString(),Qt::FindDirectChildrenOnly);
    connect(panel,&SoapyRxPanel::modeEFrequency,frequency,&QSpinBox::setValue);
#endif
    input->addWidget(frequency);
    input->addWidget(find);
    auto status = new QLabel;
    status->setWordWrap(true);
    status->setTextFormat(Qt::PlainText);
    verticalLayout->insertWidget(2,status);

    auto showInput = [=] {
        const bool recording = source->currentIndex() == 0;
        file->setVisible(recording);
        browse->setVisible(recording);
        frequency->setVisible(!recording && rx.isModeE());
        find->setVisible(!recording || source->count() <= 1);
        source->setToolTip(source->currentData(Qt::ToolTipRole).toString());
    };
    auto populate = [=](const QString& selection) {
        const QSignalBlocker block(source);
        const bool wide = rx.isModeE();
        source->clear();
        source->addItem(wide ? tr("I/Q recording") : tr("I/Q or IF recording"));
        source->setItemData(0,wide ? tr("192 kS/s complex I/Q · 32-bit raw, WAV or FLAC")
                                   : tr("Signal recordings, 16-bit raw I/Q or MDI/RSCI files"),Qt::ToolTipRole);
        for (auto action : pSoundCardMenu->inputDevices()) {
            const QString name = action->data().toString();
            if (name == "-" || name == "-mono" || QFileInfo(name).isFile()) continue;
            const bool sdr = name.startsWith("SoapySDR device #");
            if (wide && !sdr) continue;
            QString title = name;
            const auto description = action->text();
            const auto label = description.section("label=",1).section(',',0,0).trimmed();
            if (sdr && !label.isEmpty()) title = label;
            source->addItem(title,name);
            source->setItemData(source->count()-1,description,Qt::ToolTipRole);
        }
        int index = source->findData(selection);
        if (!selection.isEmpty() && (QFileInfo(selection).isFile() || (!wide && rx.inputIsRSCI()))) {
            file->setText(selection);
            index = 0;
        } else if (index < 0 && !wide && !selection.isEmpty()) {
            source->addItem(selection,selection);
            index = source->count()-1;
        }
        source->setCurrentIndex(index < 0 ? 0 : index);
        showInput();
    };
    auto selected = [=] {
        return source->currentIndex() ? source->currentData().toString() : file->text();
    };
    connect(find,&QPushButton::clicked,this,[=] {
        const QString previous = selected();
        pSoundCardMenu->OnSoundInDeviceChanged(QString::fromStdString(rx.GetInputDevice()));
        populate(previous);
        status->setText(tr("%1 input device(s) found").arg(source->count()-1));
    });
    connect(source,&QComboBox::currentIndexChanged,this,showInput);
    connect(&rx,&CRx::InputDeviceChanged,this,[=](const QString& name) {
        if (!rx.isModeE()) populate(name);
    });
    connect(browse,&QPushButton::clicked,pFileMenu,&CFileMenu::OnOpenFile);
    connect(pFileMenu,&CFileMenu::modeEFileChanged,this,[=](const QString& path) {
        source->setCurrentIndex(0);
        file->setText(path);
        if (!path.isEmpty()) start->click();
    });
    auto running = [=](bool active) {
        receiving = active;
        const bool busy = active && rx.isModeE();
        pFileMenu->setInputEnabled(!busy);
        playback->setEnabled(!busy);
        pSoundCardMenu->setEnabled(!busy);
        source->setEnabled(!busy);
        inputs->setEnabled(!busy);
        inputs->setVisible(!busy || source->currentIndex() == 0);
        mode->setEnabled(!busy);
        find->setEnabled(!active);
        start->setEnabled(true);
        start->setText(active ? tr("Stop") : tr("Start"));
    };
    auto clear = [this] {
        rx.modeEProgress = {};
        rx.modeEMSC = NOT_PRESENT;
        ClearDisplay();
        setBars(0);
        for (auto led : {CLED_FAC,CLED_SDC,CLED_MSC}) SetStatus(led,NOT_PRESENT);
        ProgrInputLevel->setValue(-50);
    };
    auto selectMode = [=](int index) {
        const bool wide = index == 1;
        auto& params = *rx.GetParameters();
        params.Lock();
        const bool changed = params.allowDRM30MSC4 != (index == 2);
        params.allowDRM30MSC4 = index == 2;
        params.Unlock();
        const bool restart = changed && !wide && !rx.narrowbandIdle();
        rx.setModeE(wide);
        if (restart) rx.Restart();
        pFileMenu->setModeE(wide);
        playback->menuAction()->setVisible(!wide || (options.wav.empty() && options.output != "null"));
        // Preserve the shared settings, guide and multimedia viewers. Only
        // controls that require the narrowband receiver are unavailable.
        for (auto action : {actionAM,actionFM,actionDRM,
                            action_Stations_Dialog,action_Live_Schedule_Dialog})
            action->setEnabled(!wide);
        pSoundCardMenu->setModeE(wide);
        pSoundCardMenu->setEnabled(false);
        iMultimediaServiceBit = 0;
        iLastMultimediaServiceSelected = -1;
        action_Multimedia_Dialog->setEnabled(false);
        clear();
        pSysEvalDlg->setModeE(wide);
        mode->setEnabled(false);
        source->setEnabled(false);
        inputs->setEnabled(false);
        start->setEnabled(false);
        playback->setEnabled(false);
        pFileMenu->setInputEnabled(false);
        status->setText(tr("Switching receiver…"));
        if (!wide && source->count()) file->setProperty("modeESelection",selected());
        file->clear();
        if (wide) {
            LabelServiceLabel->setText(tr("DRM+"));
            setWindowTitle(tr("Dream — DRM+ (Mode E)"));
        }
    };
    connect(&rx,&CRx::drmModeStarted,this,[=] {
        if (rx.narrowbandIdle()) return;
        const auto device = QString::fromStdString(rx.GetInputDevice());
        UpdateWindowTitle(device);
        populate(device);
        running(true);
        status->clear();
        status->hide();
    });
    connect(mode,&QComboBox::currentIndexChanged,this,selectMode);
    connect(source,&QComboBox::activated,this,[=](int index) {
        if (!receiving || rx.isModeE()) return;
        if (index == 0) {
            const auto path = pFileMenu->chooseRecording(file->text());
            if (path.isEmpty()) populate(QString::fromStdString(rx.GetInputDevice()));
            else pFileMenu->selectFile(path);
        } else {
            pFileMenu->selectFile(selected());
        }
    });
    rx.modeEControl.update = [this,status](const modee::Progress& p) {
        QMetaObject::invokeMethod(this,[this,status,p] {
            if (!rx.isModeE()) return;
            status->setText(p.status.frame < 0 ? tr("Acquiring…") :
                tr("%1-QAM · %2 Hz offset%3").arg(p.mux.qam16 ? 16 : 4)
                .arg(qRound(p.status.offsetHz)).arg(p.status.inverted ? tr(" · Inverted I/Q") : QString()));
            displayModeE(p);
        },Qt::QueuedConnection);
    };
    connect(&rx,&CRx::inputReady,this,[=,autoStart = initial]() mutable {
        running(false);
        status->show();
        clear();
        if (rx.isModeE()) {
            ChangeGUIModeToDRM();
            QString name = QString::fromStdString(rx.GetInputDevice());
            if (autoStart) name = QString::fromStdString(options.file.empty() ? options.radio : options.file);
            if (!name.startsWith("SoapySDR device #") && !autoStart) name.clear();
            if (!autoStart && name.isEmpty()) name = file->property("modeESelection").toString();
            populate(name);
            LabelServiceLabel->setText(tr("DRM+"));
            status->setText(tr("Ready · 100 kHz channel · 192 kS/s I/Q"));
            if (autoStart && !options.file.empty()) start->click();
            autoStart = false;
        } else {
            LabelServiceLabel->setText(tr("Stopped"));
            status->setText(mode->currentIndex() == 2 ? tr("Ready · DRM30-4QAM_MSC (lab)")
                                                      : tr("Ready · DRM30"));
        }
    });
    connect(&rx,&CRx::modeEFinished,this,[=](const QString& result) {
        status->setText(result);
        running(false);
        // Keep the last recording's multimedia available after EOF.
        if (rx.modeEControl.stop || source->currentIndex() > 0) {
            rx.modeEProgress = {};
            rx.modeEMSC = NOT_PRESENT;
            for (auto button : pButtonGroup->buttons()) button->setEnabled(false);
            iMultimediaServiceBit = 0;
            action_Multimedia_Dialog->setEnabled(false);
            ClearDisplay();
            LabelServiceLabel->setText(tr("Stopped"));
        }
        for (auto led : {CLED_FAC,CLED_SDC,CLED_MSC}) SetStatus(led,NOT_PRESENT);
        ProgrInputLevel->setValue(-50);
    });
    connect(start,&QPushButton::clicked,this,[=]() mutable {
        if (receiving) {
            if (rx.isModeE()) rx.modeEControl.stop = true;
            else rx.pauseInput();
            mode->setEnabled(false);
            source->setEnabled(false);
            inputs->setEnabled(false);
            start->setText(tr("Stopping…"));
            start->setEnabled(false);
            return;
        }
        if (source->currentIndex() == 0 && file->text().isEmpty()) {
            browse->click();
            return;
        }
        clear();
        running(true);
        if (!rx.isModeE()) {
            pFileMenu->selectFile(selected());
            return;
        }
        options.file = source->currentIndex() ? "" : file->text().toStdString();
        options.radio = source->currentData().toString().toStdString();
        options.frequencyKHz = frequency->value();
        rx.modeEControl.service = options.service;
        status->setText(tr("Acquiring…"));
        rx.modeEControl.stop = false;
        QMetaObject::invokeMethod(&rx,[this,options] { rx.runModeE(options); },Qt::QueuedConnection);
    });
    if (initial) mode->setCurrentIndex(1);
    else if (Settings.Get("command","drm30-4qam-msc",false)) mode->setCurrentIndex(2);
    else selectMode(0);
}

void FDRMDialog::displayModeE(const modee::Progress& p)
{
    const bool locked = p.status.frame >= 0;
    SetStatus(CLED_FAC,locked ? RX_OK : NOT_PRESENT);
    if (p.status.frame <= 0)
        SetStatus(CLED_SDC,!locked ? NOT_PRESENT : p.status.sdc ? RX_OK : CRC_ERROR);
    ETypeRxStatus msc = NOT_PRESENT;
    if (locked && p.selected >= 0)
        msc = p.audioOK ? RX_OK : p.errors ? CRC_ERROR : NOT_PRESENT;
    else if (locked && p.dataService >= 0) {
        auto& params = *rx.GetParameters();
        params.Lock();
        msc = params.DataComponentStatus[p.dataService].GetStatus();
        params.Unlock();
    }
    rx.modeEProgress = p;
    rx.modeEMSC = msc;
    SetStatus(CLED_MSC,msc);
    ProgrInputLevel->setValue(p.status.levelDb);
    if (!locked || (p.selected < 0 && p.dataService < 0)) ClearDisplay();
    iMultimediaServiceBit = 0;
    if (!locked) {
        action_Multimedia_Dialog->setEnabled(false);
        return;
    }
    for (int i = 0; i < 4; ++i) {
        const auto& svc = p.mux.services[i];
        serviceLabels[i]->setTextFormat(Qt::PlainText);
        QString text = QString::fromStdString(svc.label);
        const bool data = p.dataMask & (1U << i);
        if (data) {
            CService description;
            description.eAudDataFlag = CService::SF_DATA;
            description.DataParam.iUserAppIdent = svc.packet.application;
            description.DataParam.eAppDomain = svc.packet.domain ? CDataParam::AD_DAB_SPEC_APP : CDataParam::AD_DRM_SPEC_APP;
            if (!text.isEmpty()) text += " · ";
            text += GetTypeString(description);
            bool multimedia = !svc.packet.domain || svc.packet.application != DAB_AT_EPG;
#ifndef QT_WEBENGINEWIDGETS_LIB
            if (svc.packet.domain && svc.packet.application == DAB_AT_BROADCASTWEBSITE) {
                text += tr(" (requires Qt WebEngine)");
                multimedia = false;
            }
#endif
            if (multimedia)
                iMultimediaServiceBit |= 1 << i;
        }
        serviceLabels[i]->setText(text);
        pButtonGroup->button(i)->setEnabled(svc.stream >= 0 || data);
    }
    action_Multimedia_Dialog->setEnabled(iMultimediaServiceBit != 0);
    if (p.selected < 0 && p.dataService >= 0) {
        const auto& svc = p.mux.services[p.dataService];
        CService service;
        service.eAudDataFlag = CService::SF_DATA;
        service.strLabel = svc.label;
        service.iServiceID = svc.id;
        service.DataParam.iUserAppIdent = svc.packet.application;
        service.DataParam.eAppDomain = svc.packet.domain ? CDataParam::AD_DAB_SPEC_APP : CDataParam::AD_DRM_SPEC_APP;
        showServiceInfo(service);
        pButtonGroup->button(p.dataService)->setChecked(true);
        const auto& stream = p.mux.streams[svc.packet.stream];
        LabelBitrate->setText(tr("%1 kbps").arg((stream.high+stream.low)*0.08,0,'f',2));
    } else if (p.selected < 0) LabelServiceLabel->setText(tr("DRM+"));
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
    showTextMessage(p.audioParams);
}
