#include "../modee/Session.h"
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>
#include <thread>
#ifdef USE_SOAPYSDR
#include "../sound/drm_soapySDR.h"
#endif

// The wideband input must stay complex through acquisition. Run it in
// its own session so the narrowband receiver cannot consume its samples.
int modeEWindow(const CSettings& settings, QApplication& app)
{
    using namespace modee;
    Options options(settings);
    QDialog window;
    window.setWindowTitle(QObject::tr("Dream — DRM+ (Mode E)"));
    window.setMinimumWidth(490);
    auto form = new QFormLayout(&window);
    auto source = new QComboBox;
    source->addItem(QObject::tr("192 kHz stereo I/Q file"));
#ifdef USE_SOAPYSDR
    source->addItem(QObject::tr("SoapySDR receiver"));
    if (options.file.empty() && options.radio.find("SoapySDR device #") == 0) source->setCurrentIndex(1);
#endif
    form->addRow(QObject::tr("Input"),source);
    auto file = new QLineEdit(QString::fromStdString(options.file));
    auto browse = new QPushButton(QObject::tr("Browse…"));
    form->addRow(file,browse);
    QObject::connect(browse,&QPushButton::clicked,&window,[&] {
        auto path = QFileDialog::getOpenFileName(&window,QObject::tr("Open Mode E recording"),
            file->text(),QObject::tr("I/Q recordings (*.iq192 *.wav *.flac);;All files (*)"));
        if (!path.isEmpty()) file->setText(path);
    });
#ifdef USE_SOAPYSDR
    auto device = new QComboBox;
    auto find = new QPushButton(QObject::tr("Find receivers"));
    auto frequency = new QSpinBox;
    frequency->setRange(1,300000);
    frequency->setSuffix(" kHz");
    frequency->setValue(options.frequencyKHz > 0 ? options.frequencyKHz : 100000);
    if (options.radio.find("SoapySDR device #") == 0) device->addItem(QString::fromStdString(options.radio));
    device->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    form->addRow(device,find);
    form->addRow(QObject::tr("Centre frequency"),frequency);
#endif
    auto service = new QComboBox;
    service->addItem(QObject::tr("First audio service"));
    for (int i = 0; i < 4; ++i) service->addItem(QString::number(i));
    service->setCurrentIndex(options.service+1);
    form->addRow(QObject::tr("Service"),service);
    auto signal = new QLabel(QStringLiteral("—"));
    auto counts = new QLabel;
    auto audio = new QLabel;
    auto status = new QLabel(QObject::tr("Ready"));
    for (auto label : {signal,counts,audio,status}) label->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    form->addRow(QObject::tr("Signal"),signal);
    form->addRow(QObject::tr("Decoded blocks"),counts);
    form->addRow(QObject::tr("Audio"),audio);
    form->addRow(status);
    auto start = new QPushButton(QObject::tr("Start"));
    form->addRow(start);

    Control control;
    std::thread worker;
    auto refresh = [&] {
        const bool idle = !worker.joinable(), live = source->currentIndex() == 1;
        source->setEnabled(idle);
        file->setEnabled(idle && !live);
        browse->setEnabled(idle && !live);
#ifdef USE_SOAPYSDR
        device->setEnabled(idle && live);
        find->setEnabled(idle && live);
        frequency->setEnabled(idle && live);
#endif
        start->setText(idle ? QObject::tr("Start") : QObject::tr("Stop"));
        start->setEnabled(true);
    };
#ifdef USE_SOAPYSDR
    QObject::connect(find,&QPushButton::clicked,&window,[&] {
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
            status->setText(QObject::tr("%1 receiver(s) found").arg(names.size()));
        } catch (const std::exception& e) { status->setText(QString::fromLocal8Bit(e.what())); }
    });
#endif
    QObject::connect(source,&QComboBox::currentIndexChanged,&window,refresh);
    QObject::connect(service,&QComboBox::currentIndexChanged,&window,[&](int i) { control.service = i-1; });
    control.update = [&](const Progress& p) {
        QMetaObject::invokeMethod(&window,[&,p] {
            signal->setText(p.status.frame < 0 ? QObject::tr("Searching…") :
                QObject::tr("%1-QAM   %2 Hz offset%3").arg(p.mux.qam16 ? 16 : 4)
                .arg(qRound(p.status.offsetHz)).arg(p.status.inverted ? QObject::tr("   Inverted I/Q") : QString()));
            counts->setText(QString("FAC %1    SDC %2    MSC %3").arg(p.fac).arg(p.sdc).arg(p.msc));
            audio->setText(QObject::tr("%1 frames   %2 errors   %3 Hz").arg(p.audio).arg(p.errors).arg(p.rate));
            for (int i = 0; i < 4; ++i) {
                auto& svc = p.mux.services[i];
                service->setItemText(i+1,QString("%1  %2").arg(i).arg(QString::fromStdString(svc.label)));
            }
            int requested = service->currentIndex()-1;
            if (requested >= 0 && p.status.frame >= 0 &&
                p.mux.services[requested].stream < 0 && !p.mux.services[requested].label.empty())
                status->setText(QObject::tr("No audio signalled for this service"));
            else if (p.selected >= 0)
                status->setText(QObject::tr("Receiving service %1  %2").arg(p.selected)
                                .arg(QString::fromStdString(p.mux.services[p.selected].label)));
            else status->setText(QObject::tr("Waiting for audio service"));
        },Qt::QueuedConnection);
    };
    QObject::connect(start,&QPushButton::clicked,&window,[&] {
        if (worker.joinable()) {
            control.stop = true;
            start->setEnabled(false);
            return;
        }
        options.file = source->currentIndex() == 0 ? file->text().toStdString() : "";
        if (source->currentIndex() == 0 && options.file.empty()) {
            browse->click();
            options.file = file->text().toStdString();
            if (options.file.empty()) return;
        }
#ifdef USE_SOAPYSDR
        if (source->currentIndex() == 1 && device->count() == 0) {
            find->click();
            if (device->count() == 0) return;
        }
        options.radio = device->currentText().toStdString();
        options.frequencyKHz = frequency->value();
#endif
        control.stop = false;
        control.service = service->currentIndex()-1;
        status->setText(QObject::tr("Acquiring…"));
        worker = std::thread([&] {
            QString result;
            try {
                int rc = run(options,control);
                result = control.stop ? QObject::tr("Stopped") :
                         rc ? QObject::tr("No Mode E signal found") : QObject::tr("End of recording");
            } catch (const std::exception& e) { result = QString::fromLocal8Bit(e.what()); }
            catch (...) { result = QObject::tr("Receiver error"); }
            QMetaObject::invokeMethod(&window,[&,result] {
                worker.join();
                status->setText(result);
                refresh();
            },Qt::QueuedConnection);
        });
        refresh();
    });
    refresh();
    window.show();
    if (!options.file.empty()) QTimer::singleShot(0,start,&QPushButton::click);
    int rc = app.exec();
    control.stop = true;
    if (worker.joinable()) worker.join();
    return rc;
}
