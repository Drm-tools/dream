/******************************************************************************\
 * Rig control settings, on the input tab of the receiver window.
 *
 * This program is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation; either version 2 of the License, or (at your option) any later
 * version.
\******************************************************************************/

#include "RigPanel.h"
#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <map>
#include "Gauges.h"
#include "DialogUtil.h"

CRigPanel::CRigPanel(CRx& nrx, CRig& nrig, QWidget* parent) :
    QGroupBox(tr("Rig"), parent), rx(nrx), rig(nrig), bSubscribed(false)
{
    /* Hamlib knows some hundred models: they can be found by typing a part of the name */
    pModel = new QComboBox;
    pModel->setEditable(true);
    pModel->setInsertPolicy(QComboBox::NoInsert);
    pModel->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    pModel->setMinimumContentsLength(24);
    pModel->completer()->setCompletionMode(QCompleter::PopupCompletion);
    pModel->completer()->setFilterMode(Qt::MatchContains);

    map<rig_model_t, CHamlib::SDrRigCaps> models;
    rig.GetRigList(models);
    map<QString, rig_model_t> sorted;
    for (const auto& m : models)
        if (!m.second.strManufacturer.empty() && !m.second.strModelName.empty())
            sorted[QString::fromStdString(m.second.strManufacturer + " " + m.second.strModelName)] = m.first;
    pModel->addItem(tr("None"), RIG_MODEL_NONE);
    for (const auto& m : sorted)
        pModel->addItem(m.first, m.second);

    pPort = new QComboBox;
    pPort->setEditable(true);
    pPort->setInsertPolicy(QComboBox::NoInsert);
    pPort->setToolTip(tr("Serial port, or host:port of a rigctld server"));

    pOffset = new QSpinBox;
    /* some rigs come with an offset of 12 kHz */
    pOffset->setRange(-30, 30);
    pOffset->setSuffix(tr(" kHz"));
    pOffset->setKeyboardTracking(false);

    pEnableSMeter = new QCheckBox(tr("S-Meter"));
    pSMeter = new CLevelMeter;
    pSMeter->setOrientation(Qt::Horizontal);
    pSMeter->setScalePosition(CLevelMeter::TrailingScale);
    InitSMeter(this, pSMeter);

    QPushButton* pTest = new QPushButton(tr("Test"));
    pTest->setToolTip(tr("Open the rig again and ask for its frequency"));
    QPushButton* pSync = new QPushButton(tr("Sync Rig Freq"));
    pSync->setToolTip(tr("Use the frequency that the rig is tuned to"));
    pAnswer = new QLabel;

    QGridLayout* pGrid = new QGridLayout(this);
    pGrid->setColumnStretch(1, 1);
    pGrid->setColumnStretch(3, 1);
    pGrid->addWidget(new QLabel(tr("Connected Rig")), 0, 0);
    pGrid->addWidget(pModel, 0, 1);
    pGrid->addWidget(new QLabel(tr("Com Port")), 0, 2);
    pGrid->addWidget(pPort, 0, 3);
    pGrid->addWidget(new QLabel(tr("DRM Tuning Offset")), 1, 0);
    pGrid->addWidget(pOffset, 1, 1);
    pGrid->addWidget(pEnableSMeter, 1, 2);
    pGrid->addWidget(pSMeter, 1, 3);
    QHBoxLayout* pButtons = new QHBoxLayout;
    pButtons->addWidget(pTest);
    pButtons->addWidget(pSync);
    pButtons->addWidget(pAnswer, 1);
    pGrid->addLayout(pButtons, 2, 0, 1, 4);

    connect(pModel, SIGNAL(activated(int)), this, SLOT(OnModel(int)));
    connect(pPort, SIGNAL(activated(int)), this, SLOT(OnPort()));
    connect(pPort->lineEdit(), SIGNAL(editingFinished()), this, SLOT(OnPort()));
    connect(pOffset, QOverload<int>::of(&QSpinBox::valueChanged), this,
        [this](int iOffset) { rig.SetFreqOffset(iOffset); });
    connect(pEnableSMeter, &QCheckBox::clicked, this, &CRigPanel::Subscribe);
    connect(pTest, &QPushButton::clicked, this, &CRigPanel::OnTest);
    connect(pSync, &QPushButton::clicked, this, &CRigPanel::OnSync);
    connect(&rig, SIGNAL(sigstr(double)), this, SLOT(OnSigStr(double)));
}

void CRigPanel::showEvent(QShowEvent*)
{
    const QSignalBlocker blockModel(pModel), blockOffset(pOffset);
    const int i = pModel->findData(rig.GetHamlibModelID());
    pModel->setCurrentIndex(i < 0 ? 0 : i);
    pOffset->setValue(rig.GetFreqOffset());
    FillPorts();
    Subscribe(pEnableSMeter->isChecked());
}

void CRigPanel::hideEvent(QHideEvent*)
{
    Subscribe(false); /* don't poll the rig for nothing */
}

void CRigPanel::FillPorts()
{
    const QSignalBlocker blocker(pPort);
    map<string, string> ports;
    rig.GetPortList(ports);
    pPort->clear();
    for (const auto& p : ports)
        pPort->addItem(QString::fromStdString(p.first), QString::fromStdString(p.second));

    const QString port = QString::fromStdString(rig.GetComPort());
    int i = pPort->findData(port);
    if (i < 0)
    {
        pPort->addItem(port, port);
        i = pPort->count() - 1;
    }
    pPort->setCurrentIndex(i);
}

string CRigPanel::SelectedPort() const
{
    /* the text is a name from the list or was typed in */
    const QString text = pPort->currentText().trimmed();
    const int i = pPort->findText(text, Qt::MatchExactly);
    return (i < 0 ? text : pPort->itemData(i).toString()).toStdString();
}

void CRigPanel::Subscribe(bool bEnable)
{
    /* the rig ignores this when no model is set */
    bEnable = bEnable && rig.GetHamlibModelID() != RIG_MODEL_NONE;
    if (bEnable == bSubscribed)
        return;
    bSubscribed = bEnable;
    if (bEnable)
        rig.subscribe();
    else
        rig.unsubscribe();
}

void CRigPanel::Reopen(rig_model_t model, const string& port)
{
    const bool bNewModel = model != rig.GetHamlibModelID();
    const int iOffset = rig.GetFreqOffset();

    pAnswer->clear();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    Subscribe(false);
    const bool bNewPort = port != rig.GetComPort();
    if (bNewPort)
        rig.SetComPort(port); /* this opens the current model again */
    if (bNewModel || !bNewPort)
        rig.SetHamlibModelID(model);
    /* Opening sets the offset to the one known for the model */
    if (!bNewModel)
        rig.SetFreqOffset(iOffset);
    {
        const QSignalBlocker blocker(pOffset);
        pOffset->setValue(rig.GetFreqOffset());
    }
    Subscribe(isVisible() && pEnableSMeter->isChecked());
    QApplication::restoreOverrideCursor();
}

void CRigPanel::OnModel(int i)
{
    Reopen(rig_model_t(pModel->itemData(i).toInt()), rig.GetComPort());
}

void CRigPanel::OnPort()
{
    const string port = SelectedPort();
    if (port != rig.GetComPort())
        Reopen(rig.GetHamlibModelID(), port);
}

void CRigPanel::OnTest()
{
    Reopen(rig.GetHamlibModelID(), SelectedPort());
    int iFreqkHz = -1;
    rig.GetTunedFrequency(iFreqkHz, false);
    if (rig.GetHamlibModelID() == RIG_MODEL_NONE)
        pAnswer->setText(tr("No rig selected"));
    else if (iFreqkHz > 0)
        pAnswer->setText(tr("The rig answers: %1 kHz").arg(iFreqkHz));
    else
        pAnswer->setText(tr("No answer from the rig"));
}

void CRigPanel::OnSync()
{
    int iFreqkHz = -1;
    rig.GetTunedFrequency(iFreqkHz, rx.GetReceiverMode() == RM_DRM);
    if (iFreqkHz > 0)
        rx.SetFrequency(iFreqkHz);
    else
        pAnswer->setText(tr("No answer from the rig"));
}

void CRigPanel::OnSigStr(double rSigStr)
{
    pSMeter->setValue(rSigStr);
}
