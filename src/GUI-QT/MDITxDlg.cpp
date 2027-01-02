/******************************************************************************\
 * Dream, the simple window of the transmitter in MDI mode. See MDITxDlg.h.
 *
 * This program is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation; either version 2 of the License, or (at your option) any later
 * version.
\******************************************************************************/

#include "MDITxDlg.h"
#include "SettingsFileDlg.h"
#include "../main-Qt/ctx.h"
#ifdef HAVE_SDR_TX
#include "SoapyTxDlg.h"
#include "../sound/SoapyTx.h"
#endif
#include "../util/Settings.h"
#include <QCloseEvent>
#include <QComboBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

MDITxDialog::MDITxDialog(CTx& ntx, QWidget* parent)
    : QDialog(parent), tx(ntx), pAddress(nullptr), pStartStop(nullptr), pSettingsFile(nullptr), pOutput(nullptr),
      pState(nullptr), pChannel(nullptr), pCounters(nullptr), Timer(), outputNames(), bStarted(false)
{
    setWindowTitle(tr("Dream - MDI modulator"));

    QGridLayout* grid = new QGridLayout(this);
    int row = 0;

    grid->addWidget(new QLabel(tr("MDI input:")), row, 0);
    pAddress = new QLineEdit(this);
    pAddress->setToolTip(tr("A file, or [[interface:]group:]port for UDP, or - for TCP"));
    std::string addr = tx.GetMDIInput();
    CSettings* pSettings = tx.GetSettings();
    if (addr.empty() && pSettings != nullptr)
        addr = pSettings->Get("Transmitter", "mdiaddress", std::string());
    pAddress->setText(QString::fromStdString(addr));
    grid->addWidget(pAddress, row, 1);
    pStartStop = new QPushButton(tr("&Start"), this);
    grid->addWidget(pStartStop, row, 2);
    row++;

    tx.setModeE(pSettings && pSettings->Get("command","mode-e",false));
    grid->addWidget(new QLabel(tx.isModeE() ? tr("I/Q file:") : tr("Output:")), row, 0);
    pOutput = new QComboBox(this);
    if (tx.isModeE()) {
        setWindowTitle(tr("Dream - DRM+ MDI modulator"));
        pOutput->setEditable(true);
        pOutput->lineEdit()->setPlaceholderText(tr("Output file (.iq192)"));
        pOutput->setEditText(QString::fromStdString(tx.modeEOptions().iqFile));
    } else {
        std::vector<std::string> names, descriptions;
        std::string defaultOutput;
        tx.EnumerateOutputs(names, descriptions, defaultOutput);
        const std::string current = tx.GetOutputDevice();
        bool bFound = current.empty();
        for (size_t i = 0; i < names.size(); i++) {
            bFound = bFound || names[i] == current;
            outputNames.push_back(names[i]);
            pOutput->addItem(QString::fromStdString(descriptions[i].empty() ? names[i] : descriptions[i]));
            if (names[i] == current || (current.empty() && names[i] == defaultOutput))
                pOutput->setCurrentIndex(int(i));
        }
        if (!bFound) {
            /* a device which was given on the command line and is not on the list, like "-" for stdout */
            outputNames.push_back(current);
            pOutput->addItem(QString::fromStdString(current));
            pOutput->setCurrentIndex(pOutput->count() - 1);
        }
    }
    grid->addWidget(pOutput, row, 1, 1, 2);
    row++;

#ifdef HAVE_SDR_TX
    sdrButton = new SoapyTxButton(tx, this);
    grid->addWidget(sdrButton, row++, 1, 1, 2);
    grid->addWidget(sdrButton->levelControls(), row++, 0, 1, 3);
    pOutput->setEnabled(tx.sdrConfig().device.empty());
    connect(sdrButton, &QPushButton::clicked, this, [this] {
        pOutput->setEnabled(tx.sdrConfig().device.empty());
    });
#endif
    pState = new QLabel(tr("Stopped"), this);
    QFont f = pState->font();
    f.setBold(true);
    pState->setFont(f);
    grid->addWidget(new QLabel(tr("State:")), row, 0);
    grid->addWidget(pState, row, 1, 1, 2);
    row++;
    pChannel = new QLabel("-", this);
    grid->addWidget(new QLabel(tr("Channel:")), row, 0);
    grid->addWidget(pChannel, row, 1, 1, 2);
    row++;
    pCounters = new QLabel("-", this);
    grid->addWidget(new QLabel(tr("Frames:")), row, 0);
    grid->addWidget(pCounters, row, 1, 1, 2);
    row++;
    pSettingsFile = new QPushButton(tr("Settings &file..."), this);
    pSettingsFile->setAutoDefault(false);
    pSettingsFile->setEnabled(pSettings != nullptr);
    grid->addWidget(pSettingsFile, row, 2);
    connect(pSettingsFile, &QPushButton::clicked, this, [this] {
        SettingsFileDlg(tx, *tx.GetSettings(), this).exec();
    });
    grid->setColumnStretch(1, 1);

    connect(pStartStop, SIGNAL(clicked()), this, SLOT(OnStartStop()));
    connect(pOutput, SIGNAL(currentIndexChanged(int)), this, SLOT(OnOutputDevice(int)));
    connect(&Timer, SIGNAL(timeout()), this, SLOT(OnTimer()));
    Timer.start(500);
    resize(520, sizeHint().height());
}

MDITxDialog::~MDITxDialog()
{
}

void MDITxDialog::OnOutputDevice(int i)
{
    if (i >= 0 && size_t(i) < outputNames.size() && !bStarted)
        tx.SetOutputDevice(outputNames[size_t(i)]);
}

void MDITxDialog::OnStartStop()
{
    if (bStarted) {
        tx.Stop();
        pState->setText(tr("Stopping..."));
        return;
    }
    const std::string addr = pAddress->text().trimmed().toStdString();
    if (addr.empty()) {
        pState->setText(tr("Enter the MDI input first"));
        return;
    }
    CSettings* pSettings = tx.GetSettings();
    if (pSettings != nullptr)
        pSettings->Put("Transmitter", "mdiaddress", addr);
    if (tx.isModeE()) {
        auto& options = tx.modeEOptions();
        options.mdi = addr;
        options.iqFile = pOutput->isEnabled() ? pOutput->currentText().toStdString() : std::string();
    } else {
        tx.SetMDIInput(addr);
    }
    tx.Restart();
    bStarted = true;
    pStartStop->setText(tr("&Stop"));
    pAddress->setEnabled(false);
    pOutput->setEnabled(false);
    pSettingsFile->setEnabled(false);
    pState->setText(tr("Waiting for the content server..."));
}

void MDITxDialog::OnTimer()
{
    const bool bRunning = tx.isRunning();
#ifdef HAVE_SDR_TX
    sdrButton->refresh();
#endif
    if (bStarted && !bRunning) {
        /* stopped, by the user or because the input could not be used */
        bStarted = false;
        pStartStop->setText(tr("&Start"));
        pAddress->setEnabled(true);
        pSettingsFile->setEnabled(tx.GetSettings() != nullptr);
#ifdef HAVE_SDR_TX
        pOutput->setEnabled(tx.sdrConfig().device.empty());
#else
        pOutput->setEnabled(true);
#endif
        const std::string err = tx.GetLastError();
        pState->setText(err.empty() ? tr("Stopped") : QString::fromStdString(err));
        return;
    }
    if (bRunning) {
        if (tx.isModeE() && !tx.mdiStarted()) return;
        pState->setText(tr("Transmitting"));
        pChannel->setText(QString::fromStdString(tx.MDIChannel()));
        pCounters->setText(QString::fromStdString(tx.MDIStatus()));
    }
}

void MDITxDialog::closeEvent(QCloseEvent* e)
{
    Timer.stop();
    tx.Stop();
    e->accept();
}
