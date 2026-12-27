// SPDX-License-Identifier: GPL-2.0-or-later
#include "../modee/TxSession.h"
#include "../sound/soundfactory.h"
#include "../GlobalDefinitions.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>
#include <thread>
#ifdef HAVE_SDR_TX
#include "SoapyTxDlg.h"
#include "TxSpectrumDlg.h"
#endif

int modeETxWindow(const CSettings& settings, QApplication& app)
{
    using namespace modee;
    TxOptions options(settings);
    TxControl control;
    std::thread worker;
    QDialog window;
    window.setWindowTitle(QObject::tr("Dream — DRM+ (Mode E) transmitter"));
    window.setMinimumWidth(530);
    auto layout = new QVBoxLayout(&window);
    auto panel = new QWidget;
    auto form = new QFormLayout(panel);
    form->setContentsMargins(0,0,0,0);
    layout->addWidget(panel);
    auto source = new QComboBox;
    source->addItem(QObject::tr("Sound card · 48 kHz"));
#ifdef HAVE_LIBSNDFILE
    source->addItem(QObject::tr("Audio file · 48 kHz"));
    if (!options.file.empty()) source->setCurrentIndex(1);
#endif
    form->addRow(QObject::tr("Audio source"),source);
    auto input = new QComboBox;
    input->setEditable(true);
    input->setEditText(QString::fromStdString(options.input));
    input->lineEdit()->setPlaceholderText(QObject::tr("Default input"));
    auto browse = new QPushButton;
    auto inputRow = new QHBoxLayout;
    inputRow->addWidget(input,1);
    inputRow->addWidget(browse);
    form->addRow(QObject::tr("Input"),inputRow);
    QObject::connect(input,&QComboBox::editTextChanged,input,&QWidget::setToolTip);
    auto changeInput = [&] {
        bool fromFile = source->currentIndex() == 1;
        input->clear();
        input->setEditText(QString::fromStdString(fromFile ? options.file : options.input));
        browse->setText(fromFile ? QObject::tr("Browse…") : QObject::tr("Find inputs"));
    };
    QObject::connect(source,&QComboBox::currentIndexChanged,&window,changeInput);
    changeInput();
    QObject::connect(browse,&QPushButton::clicked,&window,[&] {
        if (source->currentIndex()) {
            auto path = QFileDialog::getOpenFileName(&window,QObject::tr("Open audio"),input->currentText(),
                QObject::tr("Audio (*.wav *.flac *.aiff);;All files (*)"));
            if (!path.isEmpty()) input->setEditText(path);
        } else {
            CSoundFactoryIn devices(CSoundFactoryIn::Mode::Transmitter);
            std::vector<std::string> names, descriptions;
            std::string first;
            devices.Enumerate(names,descriptions,first);
            input->clear();
            for (auto& name : names)
                if (!name.empty() && name[0] != '-') input->addItem(QString::fromStdString(name));
            input->setEditText(QString::fromStdString(first));
        }
    });
    auto label = new QLineEdit(QString::fromStdString(options.service.label));
    label->setMaxLength(16);
    form->addRow(QObject::tr("Service label"),label);
    auto id = new QSpinBox;
    id->setRange(1,0xffffff);
    id->setDisplayIntegerBase(16);
    id->setPrefix("0x");
    id->setValue(options.service.serviceId);
    form->addRow(QObject::tr("Service ID"),id);
    auto qam = new QComboBox;
    qam->addItems({"4-QAM · HE-AAC stereo","16-QAM · AAC stereo"});
    qam->setCurrentIndex(options.service.qam16 ? 1 : 0);
    form->addRow(QObject::tr("MSC"),qam);
    auto protection = new QComboBox;
    protection->addItems({"0","1","2","3"});
    protection->setCurrentIndex(options.service.protection);
    form->addRow(QObject::tr("Equal protection"),protection);
    auto capacity = new QLabel;
    auto refreshCapacity = [&] {
        int bytes = muxBytes(qam->currentIndex() == 1,protection->currentIndex());
        capacity->setText(QObject::tr("%1 kbit/s   ·   100 kHz channel").arg(bytes*0.08,0,'f',2));
    };
    QObject::connect(qam,&QComboBox::currentIndexChanged,&window,refreshCapacity);
    QObject::connect(protection,&QComboBox::currentIndexChanged,&window,refreshCapacity);
    refreshCapacity();
    form->addRow(QObject::tr("MSC capacity"),capacity);
    auto robust = new QCheckBox(QObject::tr("Robust SDC (rate 1/4)"));
    robust->setChecked(options.service.robustSDC);
    form->addRow(robust);
    auto path = new QLineEdit(QString::fromStdString(options.iqFile));
    QObject::connect(path,&QLineEdit::textChanged,path,&QWidget::setToolTip);
    path->setToolTip(path->text());
    path->setPlaceholderText(QObject::tr("192 kS/s I/Q output file"));
    auto save = new QPushButton(QObject::tr("Save as…"));
    auto outputRow = new QHBoxLayout;
    outputRow->addWidget(path,1);
    outputRow->addWidget(save);
    form->addRow(QObject::tr("I/Q file"),outputRow);
    QObject::connect(save,&QPushButton::clicked,&window,[&] {
        QString selected = QFileDialog::getSaveFileName(&window,QObject::tr("I/Q output"),
            path->text(),QObject::tr("Dream I/Q (*.iq192)"));
        if (!selected.isEmpty()) {
            if (!selected.endsWith(".iq192")) selected += ".iq192";
            path->setText(selected);
        }
    });

    bool rf = false;
#ifdef HAVE_SDR_TX
    auto radio = new QPushButton(QObject::tr("SDR output…"));
    form->addRow(radio);
    auto controls = new QHBoxLayout;
    auto gain = new QSlider(Qt::Horizontal);
    gain->setRange(0,10*SoapyTxLevels::maxGainDb);
    auto db = new QLabel;
    auto spectrum = new QPushButton(QObject::tr("TX spectrum…"));
    controls->addWidget(db);
    controls->addWidget(gain);
    controls->addWidget(spectrum);
    layout->addLayout(controls);
    auto updateGain = [&](int v) {
        options.radio.levels->gainDb = v/10.f;
        db->setText(QObject::tr("I/Q gain %1 dB").arg(v/10.,0,'f',1));
    };
    QObject::connect(gain,&QSlider::valueChanged,&window,updateGain);
    gain->setValue(qRound(options.radio.levels->gainDb*10));
    updateGain(gain->value());
    TxSpectrumDlg plot(options.radio,[&] { return worker.joinable(); },&window);
    QObject::connect(spectrum,&QPushButton::clicked,&window,[&] { plot.show(); plot.raise(); });
#endif
    auto status = new QLabel(QObject::tr("Ready"));
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    layout->addWidget(status);
    auto start = new QPushButton;
    start->setAutoDefault(false);
    layout->addWidget(start);
    auto refresh = [&] {
#ifdef HAVE_SDR_TX
        rf = !options.radio.device.empty();
        radio->setText(rf ? QObject::tr("SDR output · %1 Hz…").arg(QString::fromStdString(options.radio.frequency))
                          : QObject::tr("SDR output…"));
        gain->setEnabled(rf);
        spectrum->setEnabled(rf);
        db->setEnabled(rf);
#endif
        panel->setEnabled(!worker.joinable());
        save->setEnabled(!rf);
        path->setEnabled(!rf);
        start->setEnabled(true);
        start->setText(worker.joinable() ? QObject::tr("Stop") :
                       rf ? QObject::tr("Start RF transmission") : QObject::tr("Write I/Q file"));
    };
#ifdef HAVE_SDR_TX
    QObject::connect(radio,&QPushButton::clicked,&window,[&] {
        SoapyTxButton::configureOutput(&window,options.radio,gain);
        refresh();
    });
#endif
    refresh();
    control.progress = [&](int frames, double peak) {
        QMetaObject::invokeMethod(&window,[&,frames,peak] {
            status->setText(QObject::tr("%1 s   ·   Baseband peak %2 dBFS")
                .arg(frames*.4,0,'f',1).arg(20*std::log10(peak),0,'f',1));
        },Qt::QueuedConnection);
    };
    QObject::connect(start,&QPushButton::clicked,&window,[&] {
        if (worker.joinable()) {
            control.stop = true;
            start->setEnabled(false);
            return;
        }
        options.file = source->currentIndex() ? input->currentText().toStdString() : "";
        options.input = options.file.empty() ? input->currentText().toStdString() : "";
        if ((source->currentIndex() && options.file.empty()) || options.input == "-") {
            status->setText(QObject::tr("Choose a sound card or a 48 kHz audio file."));
            return;
        }
        if (!rf && path->text().isEmpty()) {
            save->click();
            if (path->text().isEmpty()) return;
        } else if (!rf && QFileInfo::exists(path->text()) &&
                   QMessageBox::question(&window,QObject::tr("Replace file"),
                       QObject::tr("Replace the existing I/Q file?")) != QMessageBox::Yes) return;
        options.iqFile = rf ? "" : path->text().toStdString();
        options.service.label = label->text().toStdString();
        options.service.serviceId = id->value();
        options.service.qam16 = qam->currentIndex() == 1;
        options.service.protection = protection->currentIndex();
        options.service.robustSDC = robust->isChecked();
        control.stop = false;
        status->setText(QObject::tr("Preparing audio…"));
        worker = std::thread([&] {
            QString result;
            try {
                transmit(options,control);
                result = control.stop ? QObject::tr("Stopped") : QObject::tr("Finished");
            } catch (const CGenErr& e) { result = QString::fromStdString(e.strError); }
            catch (const std::exception& e) { result = QString::fromLocal8Bit(e.what()); }
            catch (...) { result = QObject::tr("Transmitter error"); }
            QMetaObject::invokeMethod(&window,[&,result] {
                worker.join();
                status->setText(result);
                refresh();
            },Qt::QueuedConnection);
        });
        refresh();
    });
    window.show();
    int rc = app.exec();
    control.stop = true;
    if (worker.joinable()) worker.join();
    return rc;
}
