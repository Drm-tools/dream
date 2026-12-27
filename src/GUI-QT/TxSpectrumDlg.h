// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QDialog>
#include <functional>
#include "../sound/TxSpectrum.h"

struct SoapyTxConfig;
class CTx;
class QCheckBox;
class QComboBox;
class QLabel;
class QTimer;
class QwtPlot;
class QwtPlotCurve;

class TxSpectrumDlg : public QDialog {
public:
    TxSpectrumDlg(CTx& tx, QWidget* parent);
    TxSpectrumDlg(SoapyTxConfig& config, std::function<bool()> running, QWidget* parent);

protected:
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;

private:
    void refresh();
    void redraw();
    SoapyTxConfig& config;
    std::function<bool()> running;
    TxSpectrum spectrum;
    std::vector<double> held;
    unsigned session = 0;
    QTimer* timer;
    QwtPlot* plot;
    QwtPlotCurve *live, *maximum;
    QCheckBox* hold;
    QComboBox* span;
    QLabel *status, *metrics, *warning;
};
