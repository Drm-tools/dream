// SPDX-License-Identifier: GPL-2.0-or-later
#include "TxSpectrumDlg.h"
#include "GraphWidget.h"
#include "../main-Qt/ctx.h"
#include "../sound/SoapyTx.h"
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

// CURVE_1 is drawn on top of CURVE_2
static const auto LIVE = CGraphWidget::CURVE_1;
static const auto MAXIMUM = CGraphWidget::CURVE_2;

TxSpectrumDlg::TxSpectrumDlg(CTx& tx, QWidget* parent)
    : QDialog(parent), tx(tx), config(tx.sdrConfig())
{
    setWindowTitle(tr("Dream — TX spectrum"));
    resize(800, 480);
    auto layout = new QVBoxLayout(this);
    auto tools = new QHBoxLayout;
    layout->addLayout(tools);
    status = new QLabel;
    tools->addWidget(status, 1);
    tools->addWidget(new QLabel(tr("Span")));
    span = new QComboBox;
    for (int kHz : {25, 50, 100, 500})
        span->addItem(tr("%1 kHz").arg(kHz), kHz);
    span->addItem(tr("Full rate"), 0);
    wideband = tx.isModeE();
    span->setCurrentIndex(wideband ? 3 : 1);
    tools->addWidget(span);
    hold = new QCheckBox(tr("Peak hold"));
    hold->setToolTip(tr("Keep the highest level observed in each FFT bin (orange)."));
    tools->addWidget(hold);
    auto reset = new QPushButton(tr("Reset hold"));
    reset->setEnabled(false);
    tools->addWidget(reset);

    plot = new CGraphWidget;
    layout->addWidget(plot, 1);
    plot->SetColors(QColor("#102135"), QColor("#354a61"));
    plot->SetAxisTitle(CGraphWidget::X_BOTTOM, tr("Offset from DRM frequency (kHz)"));
    plot->SetAxisTitle(CGraphWidget::Y_LEFT, tr("Level (dBFS / bin)"));
    plot->SetAxisScale(CGraphWidget::Y_LEFT, -140, 0);
    // The held curve belongs to the right axis: hide it and use the same scale.
    plot->EnableAxis(CGraphWidget::Y_RIGHT, false);
    plot->SetAxisScale(CGraphWidget::Y_RIGHT, -140, 0);
    plot->SetupMarker(CGraphWidget::MARKER_1, Qt::Vertical, QColor("#8094a6"));
    plot->SetMarkerPos(CGraphWidget::MARKER_1, 0);
    plot->SetupCurve(LIVE, QColor("#45dbed"), 1);
    plot->SetupCurve(MAXIMUM, QColor("#ffb557"), 1);

    auto readings = new QHBoxLayout;
    layout->addLayout(readings);
    metrics = new QLabel;
    readings->addWidget(metrics, 1);
    warning = new QLabel(tr("Full scale reached"));
    warning->setStyleSheet("background: #9c2c24; color: white; padding: 3px 8px;");
    warning->hide();
    readings->addWidget(warning);
    layout->addWidget(new QLabel(tr("Digital I/Q sent to SoapySDR. Use a receiver to check the RF output.")));

    connect(span, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { redraw(); });
    connect(hold, &QCheckBox::toggled, reset, &QPushButton::setEnabled);
    connect(hold, &QCheckBox::toggled, this, [this] { held.clear(); redraw(); });
    connect(reset, &QPushButton::clicked, this, [this] { held.clear(); redraw(); });
    timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] { refresh(); });
    redraw();
}

void TxSpectrumDlg::showEvent(QShowEvent* event)
{
    QDialog::showEvent(event);
    config.levels->spectrum.request();
    timer->start(200);
    refresh();
}

void TxSpectrumDlg::hideEvent(QHideEvent* event)
{
    timer->stop();
    QDialog::hideEvent(event);
}

void TxSpectrumDlg::refresh()
{
    if (wideband != tx.isModeE()) {
        wideband = tx.isModeE();
        span->setCurrentIndex(wideband ? 3 : 1);
    }
    auto& tap = config.levels->spectrum;
    const unsigned current = tap.session.load();
    const bool enabled = !config.device.empty();
    if (current != session || (!enabled && !spectrum.dbfs.empty())) {
        session = current;
        spectrum.dbfs.clear();
        held.clear();
        metrics->clear();
        redraw();
    }
    warning->setVisible(enabled && tap.fullScale.load());
    if (!enabled || !tx.isRunning()) {
        status->setText(!enabled ? tr("Select SDR output to monitor I/Q")
                        : spectrum.dbfs.empty() ? tr("Waiting for TX") : tr("Stopped · last spectrum"));
        return;
    }
    if (spectrum.dbfs.empty())
        status->setText(tr("Waiting for I/Q…"));
    if (const auto* frame = tap.ready()) {
        if (frame->session == current) {
            spectrum.analyze(*frame);
            status->setText(tr("%1 MHz · %2 MS/s").arg(frame->reference / 1e6, 0, 'f', 6)
                            .arg(frame->rate / 1e6, 0, 'g', 6));
            metrics->setText(tr("99% bandwidth  %1 kHz     I/Q peak  %2 dBFS     Bin  %3 Hz")
                .arg(spectrum.occupiedHz / 1000, 0, 'f', 2)
                .arg(spectrum.peakDb, 0, 'f', 1).arg(spectrum.binHz, 0, 'f', 1));
            if (hold->isChecked()) {
                if (held.empty())
                    held = spectrum.dbfs;
                else
                    for (size_t i = 0; i < held.size(); ++i)
                        held[i] = std::max(held[i], spectrum.dbfs[i]);
            }
            redraw();
        }
        tap.request();
    }
}

void TxSpectrumDlg::redraw()
{
    const double half = span->currentData().toDouble() * 500;
    const int n = int(spectrum.dbfs.size());
    const double start = spectrum.firstHz, step = spectrum.binHz;
    double left = n ? start : -25000;
    double right = n ? start + n * step : 25000;
    if (half > 0) {
        left = n ? std::max(-half, left) : -half;
        right = n ? std::min(half, right) : half;
    }
    plot->SetAxisScale(CGraphWidget::X_BOTTOM, left / 1000, right / 1000);
    const int first = n ? std::max(0, int(std::ceil((left - start) / step))) : 0;
    const int last = n ? std::min(n, int(std::ceil((right - start) / step))) : 0;
    // Keep narrow spurs visible even when the full SDR span has many bins per pixel.
    const int width = plot->GetPlotWidth() > 0 ? plot->GetPlotWidth() : plot->width();
    const int stride = std::max(1, (last - first) / std::max(1, width));
    auto draw = [&](CGraphWidget::ECurve curve, const std::vector<double>& values) {
        QList<QPointF> points;
        if (!values.empty()) {
            for (int i = first; i < last; i += stride) {
                const auto peak = std::max_element(values.begin() + i, values.begin() + std::min(last, i + stride));
                points.append(QPointF((start + (peak - values.begin()) * step) / 1000, std::max(-140.0, *peak)));
            }
        }
        plot->SetCurveData(curve, points);
    };
    draw(MAXIMUM, held);
    draw(LIVE, spectrum.dbfs);
}
