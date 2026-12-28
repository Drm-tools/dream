// SPDX-License-Identifier: GPL-2.0-or-later
#include "SoapyTxDlg.h"
#include "TxSpectrumDlg.h"
#include "../main-Qt/ctx.h"
#include "../sound/SoapyTx.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QSlider>
#include <QThread>
#include <cmath>
#include <QTimer>

namespace {
// Opening a USB or network radio can take seconds. Never start a stream here.
class DeviceProbe : public QThread
{
public:
    SoapyTxConfig selection;
    SoapyTxDeviceInfo result;
    QString error;

    void run() override
    {
        try {
            result = selection.probe();
        } catch (const std::exception& e) {
            error = QString::fromUtf8(e.what());
        } catch (...) {
            error = tr("Cannot read TX gain");
        }
    }
};
}

SoapyTxButton::SoapyTxButton(CTx& tx, QWidget* parent)
    : QPushButton(parent), tx(tx)
{
    setAutoDefault(false);
    // Keep the digital level accessible while device setup is locked during TX.
    controls = new QWidget(parent);
    auto row = new QHBoxLayout(controls);
    row->setContentsMargins(0, 0, 0, 0);
    auto gain = new QLabel;
    gain->setMinimumWidth(gain->fontMetrics().boundingRect(tr("I/Q +%1 dB").arg("12.0")).width() + 4);
    slider = new QSlider(Qt::Horizontal);
    slider->setAccessibleName(tr("I/Q sample gain (dB)"));
    slider->setRange(0, 10 * SoapyTxLevels::maxGainDb);
    slider->setSingleStep(1);
    slider->setPageStep(10);
    slider->setMinimumWidth(100);
    slider->setToolTip(tr("Digital I/Q gain from 0 to +12 dB. Raising it changes the live signal. "
                          "Transmission stops if a boosted peak reaches full scale."));
    peak = new QLabel(tr("Peak — dBFS\nRMS — dBFS"));
    peak->setMinimumWidth(peak->fontMetrics().boundingRect(tr("Peak −99.9 dBFS")).width() + 8);
    peak->setToolTip(tr("Complex I/Q after resampling and digital gain. RMS averages about 100 ms. "
                        "These levels do not measure RF power."));
    row->addWidget(gain);
    row->addWidget(slider, 1);
    row->addWidget(peak);
    auto analyze = new QPushButton(tr("TX spectrum…"));
    analyze->setToolTip(tr("Monitor the digital I/Q samples sent to the SDR"));
    row->addWidget(analyze);
    connect(analyze, &QPushButton::clicked, this, &SoapyTxButton::showSpectrum);
    auto showGain = [this, gain](int value) {
        gain->setText(tr("I/Q +%1 dB").arg(value / 10.0, 0, 'f', 1));
        this->tx.sdrConfig().levels->gainDb = value / 10.0f;
    };
    slider->setValue(qRound(10 * tx.sdrConfig().levels->gainDb.load()));
    showGain(slider->value());
    connect(slider, &QSlider::valueChanged, this, showGain);
    refresh();
    connect(this, &QPushButton::clicked, this, [this] { configure(false); });
}

void SoapyTxButton::showSpectrum()
{
    if (!spectrum)
        spectrum = new TxSpectrumDlg(tx, parentWidget());
    spectrum->showNormal();
    spectrum->raise();
    spectrum->activateWindow();
}

void SoapyTxButton::refresh()
{
    const auto& cfg = tx.sdrConfig();
    setEnabled(!tx.isRunning());
    controls->setVisible(!cfg.device.empty());
    const float power = cfg.levels->peakPower.exchange(0);
    const auto db = [](float p) {
        return p > 0 ? QString::number(10 * std::log10(p), 'f', 1) : QStringLiteral("—");
    };
    if (!tx.isRunning())
        peak->setText(tr("Peak — dBFS\nRMS — dBFS"));
    else if (power > 0)
        peak->setText(tr("Peak %1 dBFS\nRMS %2 dBFS").arg(db(power), db(cfg.levels->meanPower.load())));
    if (cfg.device.empty()) {
        setText(tr("SDR output…"));
        setToolTip(tr("Configure direct RF output through SoapySDR"));
    } else {
        const QString frequency = QString::fromStdString(cfg.frequency);
        QString label = tx.isRunning()
            ? tr("SDR TX · %1 Hz · %2 underruns").arg(frequency).arg(tx.sdrUnderruns())
            : tr("Configure SDR output… · %1 Hz").arg(frequency);
        QString detail = QString::fromStdString(cfg.device);
        const double actual = cfg.levels->sampleRate.load();
        if (tx.isRunning() && actual > 0)
            detail += tr("\nSDR output: %1 S/s").arg(actual, 0, 'f', 0);
        if (tx.isRunning() && cfg.levels->audioClock) {
            label += tr(" · Audio %1 ppm").arg(cfg.levels->audioPpm.load(), 0, 'f', 1);
            detail += tr("\nAudio input: %1 underruns, %2 overruns")
                       .arg(cfg.levels->audioUnderruns.load()).arg(cfg.levels->audioOverruns.load());
        }
        setText(label);
        setToolTip(detail);
    }
}

void SoapyTxButton::selectRadio(bool radio)
{
    if (tx.isRunning()) return;
    auto& cfg = tx.sdrConfig();
    if (radio) {
        // Commit the new destination only after successful configuration.
        configure(true);
    } else {
        previousDevice = QString::fromStdString(cfg.device);
        cfg.device.clear();
        slider->setValue(0);
        refresh();
    }
}

void SoapyTxButton::configure(bool selectRadio)
{
    if (tx.isRunning())
        return;
    auto& cfg = tx.sdrConfig();
    QDialog dialog(this);
    dialog.setWindowTitle(tr("SoapySDR transmitter"));
    auto form = new QFormLayout(&dialog);
    auto enabled = new QCheckBox(!tx.isModeE() ? tr("Use SDR output instead of the sound card")
                                            : tr("Use SDR output instead of the I/Q file"));
    enabled->setChecked(selectRadio || !cfg.device.empty());
    form->addRow(enabled);
    form->setRowVisible(enabled, !selectRadio);

    auto device = new QComboBox;
    device->setEditable(true);
    device->setMinimumWidth(300);
    device->setEditText(cfg.device.empty() ? previousDevice : QString::fromStdString(cfg.device));
    device->lineEdit()->setPlaceholderText(tr("driver=hackrf,serial=…"));
    auto scan = new QPushButton(tr("Find devices"));
    auto row = new QHBoxLayout;
    row->addWidget(device, 1);
    row->addWidget(scan);
    form->addRow(tr("Device"), row);
    connect(scan, &QPushButton::clicked, &dialog, [&] {
        try {
            const auto names = SoapyTxConfig::devices();
            const auto previous = device->currentText();
            device->clear();
            for (const auto& name : names)
                device->addItem(QString::fromStdString(name));
            if (!previous.isEmpty())
                device->setEditText(previous);
            if (names.empty())
                QMessageBox::information(&dialog, tr("SoapySDR"), tr("No devices found."));
            else
                device->showPopup();
        } catch (const std::exception& e) {
            QMessageBox::warning(&dialog, tr("SoapySDR"), QString::fromUtf8(e.what()));
        }
    });

    auto field = [&](const QString& name, const std::string& value, const QString& hint) {
        auto edit = new QLineEdit(QString::fromStdString(value));
        edit->setPlaceholderText(hint);
        form->addRow(name, edit);
        return edit;
    };
    auto frequency = field(tr("DRM frequency (Hz)"), cfg.frequency, tr("Required"));
    auto rate = field(tr("Sample rate (S/s)"), cfg.rate, tr("Automatic"));
    rate->setClearButtonEnabled(true);
    rate->setToolTip(tr("Clear to use the default for the selected radio."));
    auto channel = field(tr("TX channel"), cfg.channel, tr("Zero-based index"));
    auto gain = new QDoubleSpinBox;
    gain->setDecimals(2);
    auto range = new QLabel;
    range->setTextFormat(Qt::PlainText);
    range->setWordWrap(true);
    auto retry = new QPushButton(tr("Retry"));
    auto gainRow = new QHBoxLayout;
    gainRow->addWidget(gain);
    gainRow->addWidget(range, 1);
    gainRow->addWidget(retry);
    auto gainLabel = new QLabel(tr("Gain (dB)"));
    form->addRow(gainLabel, gainRow);
    auto amp = new QCheckBox;
    amp->setToolTip(tr("The RF amplifier is independent of the IF gain. Leave it off unless needed."));
    form->addRow(amp);
    auto boost = new QDoubleSpinBox;
    boost->setDecimals(1);
    boost->setRange(0, SoapyTxLevels::maxGainDb);
    boost->setSingleStep(0.5);
    boost->setValue(slider->value() / 10.0);
    auto digital = new QHBoxLayout;
    digital->addWidget(boost);
    if (!tx.isModeE()) {
        const int reference = tx.isOutputAmplified() ? 12 : 0;
        auto match = new QPushButton(tr("Match sound card (+%1 dB)").arg(reference));
        match->setToolTip(tr("Approximate the sound card’s I/Q amplitude before any mixer or GNU Radio gain. "
                             "Check peak headroom before raising the level."));
        connect(match, &QPushButton::clicked, &dialog, [=] { boost->setValue(reference); });
        digital->addWidget(match);
    }
    form->addRow(tr("Digital I/Q gain (dB)"), digital);
    auto clearBoost = [boost] { boost->setValue(0); };
    connect(device, &QComboBox::editTextChanged, &dialog, clearBoost);
    connect(channel, &QLineEdit::textChanged, &dialog, clearBoost);
    double ampDb = 0;
    auto gains = field(tr("Stage gains (dB)"), cfg.gains, tr("stage=value,stage=value"));
    auto bandwidth = field(tr("Filter bandwidth (Hz)"), cfg.bandwidth, tr("Device default"));
    auto antenna = field(tr("Antenna port"), cfg.antenna, tr("Device default"));
    auto clock = field(tr("Clock source"), cfg.clock, tr("Device default"));
    auto settings = field(tr("Device settings"), cfg.settings, tr("key=value,key=value"));
    auto info = new QLabel(tx.isModeE()
        ? tr("Transmit RF sends the signal directly to the SDR without saving an I/Q file.")
        : tr("Starting the SDR transmits RF. Dream compensates for the %1 Hz IF.").arg(tx.GetCarrierOffset()));
    info->setText(info->text() + tr("\nSDR output is off when Dream next opens."));
    info->setWordWrap(true);
    form->addRow(info);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);

    QTimer debounce;
    debounce.setSingleShot(true);
    bool probing = false;
    auto ok = buttons->button(QDialogButtonBox::Ok);
    auto refreshGain = [&] {
        debounce.stop();
        rate->setPlaceholderText(tr("Automatic"));
        ampDb = 0;
        amp->setChecked(false);
        amp->hide();
        gainLabel->setText(tr("Gain (dB)"));
        form->setRowVisible(gains, true);
        gain->setEnabled(false);
        gain->setRange(0, 0);
        gain->setSpecialValueText(tr("N/A"));
        gains->clear();
        gains->setEnabled(false);
        gains->setPlaceholderText(QString());
        gains->setToolTip(QString());
        retry->hide();
        ok->setEnabled(!enabled->isChecked());
        if (!enabled->isChecked() || device->currentText().trimmed().isEmpty()) {
            range->setText(tr("Select a TX device"));
            return;
        }
        range->setText(tr("Reading gain range…"));
        debounce.start(350);
    };
    connect(&debounce, &QTimer::timeout, &dialog, [&] {
        // Serialize opens if the user edits a channel while a probe is pending.
        if (probing) {
            debounce.start();
            return;
        }
        probing = true;
        auto probe = new DeviceProbe;
        probe->selection.device = device->currentText().trimmed().toStdString();
        probe->selection.channel = channel->text().trimmed().toStdString();
        connect(probe, &QThread::finished, &dialog, [&, probe] {
            probing = false;
            const auto& selection = probe->selection;
            if (debounce.isActive() || !enabled->isChecked()
                    || selection.device != device->currentText().trimmed().toStdString()
                    || selection.channel != channel->text().trimmed().toStdString())
                return; // device or channel changed during discovery
            if (!probe->error.isEmpty()) {
                range->setText(probe->error);
                retry->show();
                return;
            }
            const auto& limits = probe->result;
            rate->setPlaceholderText(tr("Auto (%1)").arg(limits.defaultRate));
            const bool same = selection.device == cfg.device && selection.channel == cfg.channel;
            if (limits.separateAmp()) {
                ampDb = limits.ampDb;
                gainLabel->setText(tr("IF gain (VGA, dB)"));
                gain->setSpecialValueText(QString());
                gain->setDecimals(0);
                gain->setRange(0, limits.vgaMax);
                gain->setSingleStep(1);
                gain->setEnabled(true);
                gain->setValue(0);
                range->setText(tr("0 to %1 dB").arg(limits.vgaMax));
                amp->setText(tr("Enable RF amplifier (+%1 dB)").arg(ampDb));
                amp->show();
                form->setRowVisible(gains, false);
                if (same) {
                    const auto stages = QString::fromStdString(cfg.gains).split(',');
                    for (const auto& pair : stages) {
                        if (pair.startsWith("VGA=")) gain->setValue(pair.mid(4).toDouble());
                        if (pair.startsWith("AMP=")) amp->setChecked(pair.mid(4).toDouble() == ampDb);
                    }
                }
            } else if (limits.adjustable()) {
                gain->setSpecialValueText(QString());
                gain->setDecimals(limits.step > 0 && limits.step < 0.01 ? 4 : 2);
                gain->setRange(limits.minimum, limits.maximum);
                gain->setSingleStep(limits.step > 0 ? limits.step : 1.0);
                bool valid = false;
                const double previous = QString::fromStdString(cfg.gain).toDouble(&valid);
                gain->setValue(same && valid && previous >= limits.minimum && previous <= limits.maximum
                               ? previous : limits.defaultGain());
                gain->setEnabled(true);
                range->setText(tr("%1 to %2 dB").arg(limits.minimum).arg(limits.maximum));
            } else {
                range->setText(tr("No adjustable TX gain"));
            }
            if (!limits.separateAmp() && !limits.stages.empty()) {
                QStringList names;
                for (const auto& name : limits.stages)
                    names << QString::fromStdString(name);
                gains->setPlaceholderText(tr("Optional: %1=value").arg(names.first()));
                gains->setToolTip(tr("Available stages: %1").arg(names.join(", ")));
                if (same)
                    gains->setText(QString::fromStdString(cfg.gains));
                gains->setEnabled(true);
            }
            ok->setEnabled(true);
        });
        connect(probe, &QThread::finished, probe, &QObject::deleteLater);
        probe->start();
    });
    connect(enabled, &QCheckBox::toggled, &dialog, refreshGain);
    connect(device, &QComboBox::editTextChanged, &dialog, refreshGain);
    connect(channel, &QLineEdit::textChanged, &dialog, refreshGain);
    connect(retry, &QPushButton::clicked, &dialog, refreshGain);
    refreshGain();
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (enabled->isChecked() && (device->currentText().trimmed().isEmpty() ||
                !(frequency->text().toDouble() > 0) ||
                (!rate->text().trimmed().isEmpty() && !(rate->text().toDouble() > 0)))) {
            QMessageBox::warning(&dialog, tr("SoapySDR"), tr("Enter a device and positive frequency. Use a positive sample rate or leave it blank for automatic selection."));
            return;
        }
        dialog.accept();
    });
    if (dialog.exec() != QDialog::Accepted || tx.isRunning())
        return;
    slider->setValue(enabled->isChecked() ? qRound(10 * boost->value()) : 0);
    previousDevice = device->currentText().trimmed();
    cfg.device = enabled->isChecked() ? previousDevice.toStdString() : std::string();
    cfg.frequency = frequency->text().trimmed().toStdString();
    cfg.rate = rate->text().trimmed().toStdString();
    cfg.channel = channel->text().trimmed().toStdString();
    cfg.gain = !ampDb && gain->isEnabled() ? QString::number(gain->value(), 'f', gain->decimals()).toStdString()
                                 : std::string();
    cfg.gains = ampDb ? QString("AMP=%1,VGA=%2").arg(amp->isChecked() ? ampDb : 0)
                                 .arg(gain->value()).toStdString()
                      : gains->text().trimmed().toStdString();
    cfg.bandwidth = bandwidth->text().trimmed().toStdString();
    cfg.antenna = antenna->text().trimmed().toStdString();
    cfg.clock = clock->text().trimmed().toStdString();
    cfg.settings = settings->text().trimmed().toStdString();
    refresh();
}
