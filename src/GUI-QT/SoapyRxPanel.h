#ifndef SOAPY_RX_PANEL_H
#define SOAPY_RX_PANEL_H

#include <QWidget>
#include <vector>

class CRx;
class CSoapySDRIn;
class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QToolButton;

/* Gain and signal quality of a SoapySDR receiver. Only visible while one is
   the input. The frequency field is that of the receiver tab. */
class SoapyRxPanel : public QWidget
{
    Q_OBJECT
public:
    SoapyRxPanel(CRx& rx, QWidget* parent = nullptr);
    /* Tunes in the working thread, and shows an error of the driver here.
       False if no SoapySDR receiver is in use. */
    bool tune(int khz);
    /* What the device was tuned to when it was opened, 0 if not known */
    int initialFrequency() const { return input ? initialKhz : 0; }

private:
    void refresh();
    CRx& receiver;
    CSoapySDRIn* input = nullptr;
    unsigned generation = 0;
    int initialKhz = 0;
    QLabel* mer;
    QLabel* error;
    QToolButton* button;
    QWidget* details = nullptr;
    QCheckBox* agc = nullptr;
    std::vector<QDoubleSpinBox*> gains;
};
#endif
