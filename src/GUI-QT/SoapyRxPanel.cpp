#include "SoapyRxPanel.h"
#include "../main-Qt/crx.h"
#include "../sound/drm_soapySDR.h"
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>

// Allow driver readback after a step or Enter, even while the spin box
// still has focus. Leave a partially typed value alone.
static bool editing(QAbstractSpinBox* box)
{
    auto* text = box->findChild<QLineEdit*>();
    return box->hasFocus() && text && text->isModified();
}

SoapyRxPanel::SoapyRxPanel(CRx& rx, QWidget* parent)
    : QWidget(parent), receiver(rx)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* row = new QHBoxLayout;
    layout->addLayout(row);
    frequency = new QSpinBox(this);
    frequency->setRange(0, 100000000);
    frequency->setSpecialValueText(tr("Tune…"));
    frequency->setSuffix(tr(" kHz"));
    frequency->setKeyboardTracking(false);
    frequency->setToolTip(tr("Enter the DRM frequency in kHz. Dream applies the configured tuner offset."));
    auto* label = new QLabel(tr("SDR &frequency"), this);
    label->setBuddy(frequency);
    row->addWidget(label);
    row->addWidget(frequency);
    row->addStretch();
    mer = new QLabel(this);
    row->addWidget(mer);
    button = new QToolButton(this);
    button->setText(tr("Gain"));
    button->setCheckable(true);
    row->addWidget(button);
    error = new QLabel(this);
    error->setWordWrap(true);
    error->setTextFormat(Qt::PlainText);
    layout->addWidget(error);
    connect(frequency, &QSpinBox::valueChanged, this, [this](int khz) {
        if (input) input->controls.tune(generation, khz);
    });
    connect(button, &QToolButton::toggled, this, [this](bool show) {
        if (details) details->setVisible(show);
    });
    hide();
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &SoapyRxPanel::refresh);
    timer->start(300);
}

void SoapyRxPanel::refresh()
{
    auto* device = receiver.isModeE() ? nullptr : receiver.GetSdrInput();
    const auto state = device ? device->controls.snapshot() : SoapyRxControls::State();
    if (!state.active) {
        input = nullptr;
        hide();
        return;
    }
    const bool changed = device != input || generation != state.generation;
    if (changed) {
        input = device;
        generation = state.generation;
        delete details;
        gains.clear();
        details = new QWidget(this);
        layout()->addWidget(details);
        auto* grid = new QGridLayout(details);
        grid->setContentsMargins(0, 0, 0, 0);
        agc = new QCheckBox(tr("Automatic gain (AGC)"), details);
        agc->setVisible(state.hasAgc);
        grid->addWidget(agc, 0, 0, 1, 4);
        connect(agc, &QCheckBox::toggled, this, [this](bool enabled) {
            if (input) input->controls.setAgc(generation, enabled);
        });
        int i = 0;
        for (const auto& gain : state.gains) {
            const auto name = gain.name;
            auto* spin = new QDoubleSpinBox(details);
            spin->setRange(gain.minimum, gain.maximum);
            spin->setSingleStep(gain.step > 0 ? gain.step : 1);
            spin->setSuffix(tr(" dB"));
            spin->setKeyboardTracking(false);
            auto* label = new QLabel(name.empty() ? tr("Gain") : QString::fromStdString(name), details);
            label->setTextFormat(Qt::PlainText);
            grid->addWidget(label, 1 + i / 2, 2 * (i % 2));
            grid->addWidget(spin, 1 + i / 2, 2 * (i % 2) + 1);
            connect(spin, &QDoubleSpinBox::valueChanged, this, [this, name](double value) {
                if (input) input->controls.setGain(generation, name, value);
            });
            gains.push_back(spin);
            ++i;
        }
        button->setVisible(state.hasAgc || !gains.empty());
        details->setVisible(button->isChecked() && !button->isHidden());
    }
    auto& p = *receiver.GetParameters();
    p.Lock();
    const int khz = p.GetFrequency() > 0 ? p.GetFrequency()
        : state.initialKhz - int(p.FrontEndParameters.rTunerFrequencyOffset);
    const double quality = p.rMER;
    p.Unlock();
    if (changed || !editing(frequency)) {
        QSignalBlocker block(frequency);
        frequency->setValue(khz > 0 ? khz : 0);
    }
    mer->setText(receiver.GetAcquisitionState() == AS_WITH_SIGNAL && quality >= 0
                 ? tr("MER %1 dB").arg(quality, 0, 'f', 1) : tr("MER —"));
    const QSignalBlocker block(agc);
    agc->setChecked(state.agc);
    for (size_t i = 0; i < gains.size(); ++i) {
        auto* spin = gains[i];
        spin->setEnabled(!state.agc);
        if (!editing(spin)) {
            QSignalBlocker guard(spin);
            spin->setValue(state.gains[i].value);
        }
    }
    error->setText(QString::fromStdString(state.error));
    error->setVisible(!state.error.empty());
    if (isHidden()) show();
}
