#ifndef SOAPY_RX_PANEL_H
#define SOAPY_RX_PANEL_H

#include <QWidget>
#include <vector>

class CRx;
class SoapyRxControls;
class QComboBox;
class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QSpinBox;
class QToolButton;

class SoapyRxPanel : public QWidget
{
    Q_OBJECT
public:
    SoapyRxPanel(CRx& rx, QWidget* parent);

signals:
    void modeEFrequency(int khz);

private:
    void refresh();
    void applyRate();
    CRx& receiver;
    SoapyRxControls* input = nullptr;
    QComboBox* rate;
    unsigned generation = 0;
    QSpinBox* frequency;
    QLabel* mer;
    QLabel* error;
    QToolButton* button;
    QToolButton* center;
    QWidget* details = nullptr;
    QCheckBox* agc = nullptr;
    QDoubleSpinBox* correction = nullptr;
    std::vector<QDoubleSpinBox*> gains;
};
#endif
