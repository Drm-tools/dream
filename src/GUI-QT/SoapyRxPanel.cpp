#include "SoapyRxPanel.h"
#include "../creceivedata.h"
#include "../main-Qt/crx.h"
#include "../sound/drm_soapySDR.h"
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QComboBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QSignalBlocker>
#include <QRegularExpression>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <limits>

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
    frequency->setToolTip(tr("Enter the station frequency in kHz."));
    auto* label = new QLabel(tr("SDR &frequency"), this);
    label->setBuddy(frequency);
    row->addWidget(label);
    row->addWidget(frequency);
    center = new QToolButton(this);
    center->setText(tr("Center I/Q"));
    center->setToolTip(tr("Use I/Q Pos Zero for a signal centred on the tuned frequency."));
    connect(center, &QToolButton::clicked, &rx, [&rx] {
        if (!rx.isModeE() && rx.GetSdrInput() && rx.GetReceiverMode() == RM_DRM)
            rx.onSoundInChannelChanged(CS_IQ_POS_ZERO);
    });
    row->addWidget(center);
    rate = new QComboBox(this);
    rate->setInsertPolicy(QComboBox::NoInsert);
    rate->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    rate->setMinimumContentsLength(12);
    auto* rateLabel = new QLabel(tr("SDR &rate"), this);
    rateLabel->setBuddy(rate);
    row->addWidget(rateLabel);
    row->addWidget(rate);
    connect(rate, &QComboBox::activated, this, [this](int index) {
        if (input && index >= 0) input->setRate(generation, rate->itemData(index).toInt());
    });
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
        if (input) input->tune(generation, khz);
    });
    connect(button, &QToolButton::toggled, this, [this](bool show) {
        if (details) details->setVisible(show);
    });
    hide();
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &SoapyRxPanel::refresh);
    timer->start(300);
}

void SoapyRxPanel::applyRate()
{
    auto* editor = rate->lineEdit();
    if (!input || !editor || !editor->isModified()) return;
    const auto state = input->snapshot();
    if (!state.active || state.generation != generation) return;

    // Accept decimal commas as well as decimal points. One Hz is 0.001 kS/s.
    QString text = editor->text().trimmed();
    if (text.endsWith("kS/s", Qt::CaseInsensitive)) text.chop(4);
    text = text.trimmed().replace(',', '.');
    static const QRegularExpression number(QStringLiteral("^[0-9]+(?:\\.[0-9]{1,3})?$"));
    const double hz = text.toDouble() * 1000;
    editor->setModified(false);
    const int requested = number.match(text).hasMatch() && hz > 0 && hz <= std::numeric_limits<int>::max()
        ? int(std::round(hz)) : 0;
    if (requested != state.sampleRate) {
        if (input->setRate(generation, requested)) return; // refresh on driver readback
        QToolTip::showText(rate->mapToGlobal(rate->rect().bottomLeft()),
            tr("Unsupported rate. Enter kS/s within the radio's ranges, with up to three decimals."), rate);
    }
    rate->setEditText(rate->itemText(rate->findData(state.sampleRate)));
}

void SoapyRxPanel::refresh()
{
    if (!window()->isVisible()) return;
    const bool wide = receiver.isModeE();
    auto* radio = wide ? nullptr : receiver.GetSdrInput();
    auto* device = wide ? &receiver.modeESdr : (radio ? &radio->controls : nullptr);
    const auto state = device ? device->snapshot() : SoapyRxControls::State();
    if (!state.active) {
        input = nullptr;
        hide();
        return;
    }
    const int channel = receiver.GetInChanSel();
    center->setVisible(!wide && receiver.GetReceiverMode() == RM_DRM &&
                       channel != CS_IQ_POS_ZERO && channel != CS_IQ_NEG_ZERO &&
                       channel != CS_IQ_POS_SPLIT && channel != CS_IQ_NEG_SPLIT);
    const bool changed = device != input || generation != state.generation;
    if (changed) {
        input = device;
        generation = state.generation;
        const QSignalBlocker blockRate(rate);
        rate->clear();
        const bool editable = !state.rates.ranges.empty();
        if (editable != rate->isEditable()) {
            rate->setEditable(editable);
            if (editable) {
                rate->setCompleter(nullptr);
                connect(rate->lineEdit(), &QLineEdit::editingFinished, this, &SoapyRxPanel::applyRate);
            }
        }
        auto addRate = [this](int hz) {
            rate->addItem(tr("%1 kS/s").arg(hz / 1000.0, 0, 'g', 9), hz);
        };
        for (int hz : state.rates.presets) addRate(hz);
        if (rate->findData(state.sampleRate) < 0) addRate(state.sampleRate);
        rate->setCurrentIndex(rate->findData(state.sampleRate));
        rate->setEnabled(editable || rate->count() > 1);
        QString tip = tr("Hardware sample rate. Dream processes %1 kS/s. Changing the rate "
                         "restarts the stream and may reset gain.").arg(state.outputRate / 1000.0);
        if (editable) tip += tr(" Select a preset or enter kS/s and press Enter.");
        rate->setToolTip(tip);
        delete details;
        gains.clear();
        details = new QWidget(this);
        layout()->addWidget(details);
        auto* grid = new QGridLayout(details);
        grid->setContentsMargins(0, 0, 0, 0);
        agc = new QCheckBox(tr("Automatic gain (AGC)"), details);
        agc->setVisible(state.hasAgc);
        grid->addWidget(agc, 0, 0, 1, 2);
        correction = nullptr;
        if (state.hasCorrection) {
            correction = new QDoubleSpinBox(details);
            correction->setRange(-1000, 1000);
            correction->setSuffix(tr(" ppm"));
            correction->setKeyboardTracking(false);
            correction->setToolTip(tr("Receiver oscillator correction. Calibrate against a known reference."));
            auto* label = new QLabel(tr("Frequency correction"), details);
            label->setBuddy(correction);
            grid->addWidget(label, 0, 2);
            grid->addWidget(correction, 0, 3);
            connect(correction, &QDoubleSpinBox::valueChanged, this, [this](double ppm) {
                if (input) input->setCorrection(generation, ppm);
            });
        }
        connect(agc, &QCheckBox::toggled, this, [this](bool enabled) {
            if (input) input->setAgc(generation, enabled);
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
                if (input) input->setGain(generation, name, value);
            });
            gains.push_back(spin);
            ++i;
        }
        button->setText(state.hasCorrection ? tr("Gain / ppm") : tr("Gain"));
        button->setVisible(state.hasCorrection || state.hasAgc || !gains.empty());
        details->setVisible(button->isChecked() && !button->isHidden());
    }
    auto& p = *receiver.GetParameters();
    p.Lock();
    const int khz = wide ? state.initialKhz : p.GetFrequency() > 0 ? p.GetFrequency()
        : state.initialKhz - int(p.FrontEndParameters.rTunerFrequencyOffset);
    const double quality = p.rMER;
    p.Unlock();
    if (changed || !editing(frequency)) {
        QSignalBlocker block(frequency);
        frequency->setValue(khz > 0 ? khz : 0);
    }
    if (wide && khz > 0) emit modeEFrequency(khz);
    mer->setVisible(!wide && receiver.GetReceiverMode() == RM_DRM);
    mer->setText(receiver.GetAcquisitionState() == AS_WITH_SIGNAL && quality >= 0
                 ? tr("MER %1 dB").arg(quality, 0, 'f', 1) : tr("MER —"));
    const QSignalBlocker block(agc);
    agc->setChecked(state.agc);
    if (correction && !editing(correction)) {
        const QSignalBlocker guard(correction);
        correction->setValue(state.correction);
    }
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
