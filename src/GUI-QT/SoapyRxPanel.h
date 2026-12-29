#ifndef SOAPY_RX_PANEL_H
#define SOAPY_RX_PANEL_H

#include <QWidget>
#include <vector>

class CRx;
class CSoapySDRIn;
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

private:
    void refresh();
    CRx& receiver;
    CSoapySDRIn* input = nullptr;
    unsigned generation = 0;
    QSpinBox* frequency;
    QLabel* mer;
    QLabel* error;
    QToolButton* button;
    QWidget* details = nullptr;
    QCheckBox* agc = nullptr;
    std::vector<QDoubleSpinBox*> gains;
};
#endif
