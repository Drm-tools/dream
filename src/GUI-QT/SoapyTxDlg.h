// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QPushButton>
class CTx;
struct SoapyTxConfig;
class QLabel;
class QSlider;
class TxSpectrumDlg;

// Shared by the audio transmitter and the MDI modulator.
class SoapyTxButton : public QPushButton
{
public:
    SoapyTxButton(CTx& tx, QWidget* parent);
    void refresh();
    void showSpectrum();
    void selectRadio(bool radio);
    QWidget* levelControls() const { return controls; }
private:
    CTx& tx;
    QWidget* controls;
    QSlider* slider;
    QLabel* peak;
    TxSpectrumDlg* spectrum = nullptr;
    void configure(bool selectRadio);
    QString previousDevice;
};
