// SPDX-License-Identifier: GPL-2.0-or-later
#include "SoapyTxDlg.h"
#include "../main-Qt/ctx.h"
#include "../sound/SoapyTx.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>

SoapyTxButton::SoapyTxButton(CTx& tx, QWidget* parent)
    : QPushButton(parent), tx(tx)
{
    setAutoDefault(false);
    refresh();
    connect(this, &QPushButton::clicked, this, &SoapyTxButton::configure);
}

void SoapyTxButton::refresh()
{
    const auto& cfg = tx.sdrConfig();
    setEnabled(!tx.isRunning());
    if (cfg.device.empty()) {
        setText(tr("SDR output…"));
        setToolTip(tr("Configure direct RF output through SoapySDR"));
    } else {
        QString label = tr("SDR TX · %1 Hz").arg(QString::fromStdString(cfg.frequency));
        if (tx.isRunning())
            label += tr(" · %1 underruns").arg(tx.sdrUnderruns());
        setText(label);
        setToolTip(QString::fromStdString(cfg.device));
    }
}

void SoapyTxButton::configure()
{
    if (tx.isRunning())
        return;
    auto& cfg = tx.sdrConfig();
    QDialog dialog(this);
    dialog.setWindowTitle(tr("SoapySDR transmitter"));
    auto form = new QFormLayout(&dialog);
    auto enabled = new QCheckBox(tr("Use SDR output instead of the sound card"));
    enabled->setChecked(!cfg.device.empty());
    form->addRow(enabled);

    auto device = new QComboBox;
    device->setEditable(true);
    device->setMinimumWidth(300);
    device->setEditText(QString::fromStdString(cfg.device));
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
    auto rate = field(tr("Sample rate (S/s)"), cfg.rate, tr("Device sample rate"));
    auto channel = field(tr("TX channel"), cfg.channel, tr("Zero-based index"));
    auto gain = field(tr("Gain (dB)"), cfg.gain, tr("Device minimum"));
    auto gains = field(tr("Stage gains (dB)"), cfg.gains, tr("stage=value,stage=value"));
    auto bandwidth = field(tr("Filter bandwidth (Hz)"), cfg.bandwidth, tr("Device default"));
    auto antenna = field(tr("Antenna port"), cfg.antenna, tr("Device default"));
    auto clock = field(tr("Clock source"), cfg.clock, tr("Device default"));
    auto settings = field(tr("Device settings"), cfg.settings, tr("key=value,key=value"));
    auto info = new QLabel(tr("Start transmits native I/Q. Dream subtracts the configured IF "
                              "(%1 Hz) from the DRM frequency when tuning the radio. "
                              "SDR output is off when Dream next opens.").arg(tx.GetCarrierOffset()));
    info->setWordWrap(true);
    form->addRow(info);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (enabled->isChecked() && (device->currentText().trimmed().isEmpty() ||
                !(frequency->text().toDouble() > 0) || !(rate->text().toDouble() > 0))) {
            QMessageBox::warning(&dialog, tr("SoapySDR"), tr("Enter a device, frequency and sample rate."));
            return;
        }
        dialog.accept();
    });
    if (dialog.exec() != QDialog::Accepted || tx.isRunning())
        return;
    cfg.device = enabled->isChecked() ? device->currentText().trimmed().toStdString() : std::string();
    cfg.frequency = frequency->text().trimmed().toStdString();
    cfg.rate = rate->text().trimmed().toStdString();
    cfg.channel = channel->text().trimmed().toStdString();
    cfg.gain = gain->text().trimmed().toStdString();
    cfg.gains = gains->text().trimmed().toStdString();
    cfg.bandwidth = bandwidth->text().trimmed().toStdString();
    cfg.antenna = antenna->text().trimmed().toStdString();
    cfg.clock = clock->text().trimmed().toStdString();
    cfg.settings = settings->text().trimmed().toStdString();
    refresh();
}
