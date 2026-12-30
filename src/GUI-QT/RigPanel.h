/******************************************************************************\
 * Rig control settings, on the input tab of the receiver window.
 *
 * This program is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation; either version 2 of the License, or (at your option) any later
 * version.
\******************************************************************************/

#ifndef RIGPANEL_H
#define RIGPANEL_H

#include <QGroupBox>
#include "../main-Qt/crx.h"
#include "../util-QT/Rig.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QSpinBox;
class CLevelMeter;

/* Settings of the radio controlled with Hamlib, including a NET rigctl
   server (rigctld). All changes take effect at once. */
class CRigPanel : public QGroupBox
{
    Q_OBJECT

public:
    CRigPanel(CRx&, CRig&, QWidget* parent = nullptr);

protected:
    CRx&        rx;
    CRig&       rig;
    bool        bSubscribed;
    QComboBox*  pModel;
    QComboBox*  pPort;
    QSpinBox*   pOffset;
    QCheckBox*  pEnableSMeter;
    CLevelMeter*  pSMeter;
    QLabel*     pAnswer;

    void FillPorts();
    void Subscribe(bool);
    void Reopen(rig_model_t, const std::string& port);
    std::string SelectedPort() const;
    virtual void showEvent(QShowEvent*);
    virtual void hideEvent(QHideEvent*);

protected slots:
    void OnModel(int);
    void OnPort();
    void OnTest();
    void OnSync();
    void OnSigStr(double);
};

#endif
