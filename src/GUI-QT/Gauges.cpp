/******************************************************************************\
 *
 * Description:
 *	Level meter, phase dial and frequency counter
 *
 ******************************************************************************
 *
 * This program is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation; either version 2 of the License, or (at your option) any later
 * version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 * FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
 * details.
 *
 * You should have received a copy of the GNU General Public License along with
 * this program; if not, write to the Free Software Foundation, Inc.,
 * 59 Temple Place, Suite 330, Boston, MA 02111-1307 USA
 *
\******************************************************************************/

#include "Gauges.h"

#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>
#include <algorithm>
#include <cmath>

/* Definitions ****************************************************************/
#define METER_BAR_WIDTH			10
#define METER_BORDER			2
#define METER_TICK_LENGTH		6
#define METER_SPACING			3

#define DIAL_FRAME_WIDTH		4
#define DIAL_TICK_STEP			45 /* Degrees */


/* Implementation *************************************************************/

/* CLevelMeter -------------------------------------------------------------- */
CLevelMeter::CLevelMeter(QWidget* parent) : QWidget(parent),
	eOrientation(Qt::Horizontal), eScalePosition(TrailingScale),
	dMin(0.0), dMax(100.0), dStep(0.0), dAlarmLevel(100.0), dValue(0.0)
{
	setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::Fixed);
}

void CLevelMeter::setOrientation(Qt::Orientation eNewOrientation)
{
	if (eOrientation == eNewOrientation)
		return;
	eOrientation = eNewOrientation;

	setSizePolicy(sizePolicy().transposed());
	updateGeometry();
	update();
}

void CLevelMeter::setScalePosition(EScalePosition eNewPosition)
{
	eScalePosition = eNewPosition;
	update();
}

void CLevelMeter::setScale(double dNewMin, double dNewMax)
{
	dMin = dNewMin;
	dMax = dNewMax;
	updateGeometry();
	update();
}

void CLevelMeter::setScaleStepSize(double dNewStep)
{
	dStep = dNewStep;
	update();
}

void CLevelMeter::setAlarmLevel(double dNewLevel)
{
	dAlarmLevel = dNewLevel;
	update();
}

void CLevelMeter::setValue(double dNewValue)
{
	if (dValue == dNewValue)
		return;
	dValue = dNewValue;
	update();
}

QSize CLevelMeter::sizeHint() const
{
	return minimumSizeHint().expandedTo(eOrientation == Qt::Horizontal ?
		QSize(150, 0) : QSize(0, 100));
}

QSize CLevelMeter::minimumSizeHint() const
{
	const QFontMetrics Metrics(font());
	const int iThickness = METER_BAR_WIDTH + 2 * METER_BORDER + METER_TICK_LENGTH +
		2 * METER_SPACING;
	if (eOrientation == Qt::Horizontal)
		return QSize(80, iThickness + Metrics.height());

	const int iLabelWidth = std::max(
		Metrics.horizontalAdvance(QString::number(dMin)),
		Metrics.horizontalAdvance(QString::number(dMax)));
	return QSize(iThickness + iLabelWidth, 60);
}

double CLevelMeter::GetStep(int iLength) const
{
	/* Find a step which leaves enough room for the labels */
	const QFontMetrics Metrics(font());
	const double dLabel = eOrientation == Qt::Horizontal ?
		Metrics.horizontalAdvance(QString::number(dMin)) + 8 :
		Metrics.height() + 2;
	const double dMinStep = (dMax - dMin) * dLabel / std::max(iLength, 1);
	if (dStep > 0.0)
		return dStep * std::max(1.0, std::ceil(dMinStep / dStep));

	const double dMagnitude = std::pow(10.0, std::floor(std::log10(dMinStep)));
	for (const double dFactor : {1.0, 2.0, 5.0})
		if (dFactor * dMagnitude >= dMinStep)
			return dFactor * dMagnitude;
	return 10.0 * dMagnitude;
}

void CLevelMeter::paintEvent(QPaintEvent*)
{
	if (!(dMax > dMin))
		return;

	QPainter Painter(this);
	const QFontMetrics Metrics(font());
	const bool bHorizontal = eOrientation == Qt::Horizontal;
	const int iFrame = METER_BAR_WIDTH + 2 * METER_BORDER;

	/* Leave space for one half of the first and the last label */
	const int iMargin = bHorizontal ? std::max(
		Metrics.horizontalAdvance(QString::number(dMin)),
		Metrics.horizontalAdvance(QString::number(dMax))) / 2 + 1 :
		Metrics.height() / 2;
	const int iLength = (bHorizontal ? width() : height()) - 2 * iMargin;
	if (iLength <= 0)
		return;

	/* Bar and scale are centered in the widget */
	const int iScale = METER_TICK_LENGTH + 2 * METER_SPACING +
		(bHorizontal ? Metrics.height() : minimumSizeHint().width() - iFrame -
		METER_TICK_LENGTH - 2 * METER_SPACING);
	const int iOffset = std::max(0,
		((bHorizontal ? height() : width()) - iFrame - iScale) / 2);
	const bool bScaleFirst = eScalePosition == TrailingScale;
	const int iBarPos = iOffset + (bScaleFirst ? iScale : 0);

	const auto ToPixel = [&](double dVal)
	{
		const double dRatio = (std::clamp(dVal, dMin, dMax) - dMin) / (dMax - dMin);
		return iMargin + (bHorizontal ? dRatio : 1.0 - dRatio) * iLength;
	};
	const auto BarRect = [&](double dFrom, double dTo)
	{
		const double dA = ToPixel(dFrom), dB = ToPixel(dTo);
		return bHorizontal ?
			QRectF(dA, iBarPos + METER_BORDER, dB - dA, METER_BAR_WIDTH) :
			QRectF(iBarPos + METER_BORDER, dB, METER_BAR_WIDTH, dA - dB);
	};

	/* Bar */
	const QRectF Pipe = BarRect(dMin, dMax);
	Painter.fillRect(Pipe, palette().brush(QPalette::Base));
	if (dValue > dMin)
	{
		Painter.fillRect(BarRect(dMin, std::min(dValue, dAlarmLevel)),
			palette().brush(QPalette::ButtonText));
		if (dValue > dAlarmLevel)
			Painter.fillRect(BarRect(std::max(dMin, dAlarmLevel), dValue),
				palette().brush(QPalette::Highlight));
	}
	Painter.setPen(palette().color(QPalette::WindowText));
	Painter.drawRect(Pipe.adjusted(-1, -1, 0, 0));

	/* Scale */
	Painter.setPen(palette().color(QPalette::WindowText));
	const double dUsedStep = GetStep(iLength);
	const int iFirst = int(std::ceil(dMin / dUsedStep - 1e-6));
	const int iLast = int(std::floor(dMax / dUsedStep + 1e-6));
	const int iDir = bScaleFirst ? -1 : 1;
	const int iTickStart = bScaleFirst ?
		iBarPos - METER_SPACING : iBarPos + iFrame + METER_SPACING - 1;
	const int iTickEnd = iTickStart + iDir * METER_TICK_LENGTH;
	for (int i = iFirst; i <= iLast; i++)
	{
		const QString strLabel = QString::number(i * dUsedStep);
		const int iPos = int(std::lround(ToPixel(i * dUsedStep)));
		const int iLabelWidth = Metrics.horizontalAdvance(strLabel);
		if (bHorizontal)
		{
			Painter.drawLine(iPos, iTickStart, iPos, iTickEnd);
			Painter.drawText(iPos - iLabelWidth / 2, bScaleFirst ?
				iTickEnd - Metrics.descent() : iTickEnd + Metrics.ascent(), strLabel);
		}
		else
		{
			Painter.drawLine(iTickStart, iPos, iTickEnd, iPos);
			Painter.drawText(bScaleFirst ?
				iTickEnd - METER_SPACING - iLabelWidth : iTickEnd + METER_SPACING,
				iPos + (Metrics.ascent() - Metrics.descent()) / 2, strLabel);
		}
	}
}


/* CPhaseDial --------------------------------------------------------------- */
CPhaseDial::CPhaseDial(QWidget* parent) : QWidget(parent), dValue(0.0)
{
	setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
}

QSize CPhaseDial::sizeHint() const
{
	return QSize(80, 80);
}

void CPhaseDial::setValue(double dNewValue)
{
	if (dValue == dNewValue)
		return;
	dValue = dNewValue;
	update();
}

void CPhaseDial::paintEvent(QPaintEvent*)
{
	QPainter Painter(this);
	Painter.setRenderHint(QPainter::Antialiasing);

	const double dRadius = std::min(width(), height()) / 2.0 - DIAL_FRAME_WIDTH;
	if (dRadius <= 0.0)
		return;
	Painter.translate(width() / 2.0, height() / 2.0);

	/* Sunken frame */
	//QLinearGradient Gradient(-dRadius, -dRadius, dRadius, dRadius);
	//Gradient.setColorAt(0.2, palette().color(QPalette::Dark));
	//Gradient.setColorAt(0.8, palette().color(QPalette::Light));
	//Painter.setPen(QPen(QBrush(Gradient), DIAL_FRAME_WIDTH));
	/* Flat frame */
	Painter.setPen(QPen(palette().color(QPalette::Text), 1));
	Painter.setBrush(palette().brush(QPalette::Base));
	Painter.drawEllipse(QPointF(), dRadius, dRadius);

	/* Ticks */
	Painter.setPen(QPen(palette().color(QPalette::Text), 1));
	for (int i = 0; i < 360; i += DIAL_TICK_STEP)
	{
		Painter.drawLine(QPointF(0.0, -dRadius * 0.92), QPointF(0.0, -dRadius * 0.75));
		Painter.rotate(DIAL_TICK_STEP);
	}

	/* Needle */
	Painter.rotate(dValue);
	const double dLength = dRadius * 0.85;
	const double dWidth = std::max(3.0, dRadius * 0.12);
	QPainterPath Needle;
	Needle.moveTo(0.0, -dLength);
	Needle.lineTo(dWidth, -dLength * 0.6);
	Needle.lineTo(dWidth * 0.35, -dLength * 0.65);
	Needle.lineTo(dWidth * 0.35, 0.0);
	Needle.lineTo(-dWidth * 0.35, 0.0);
	Needle.lineTo(-dWidth * 0.35, -dLength * 0.65);
	Needle.lineTo(-dWidth, -dLength * 0.6);
	Needle.closeSubpath();
	Painter.setPen(Qt::NoPen);
	Painter.setBrush(palette().color(QPalette::Text));
	Painter.drawPath(Needle);
	Painter.drawEllipse(QPointF(), dWidth, dWidth);
}


/* CFrequencyCounter -------------------------------------------------------- */
CFrequencyCounter::CFrequencyCounter(QWidget* parent) : QWidget(parent),
	pEdit(new QDoubleSpinBox(this))
{
	pEdit->setDecimals(0);
	pEdit->setButtonSymbols(QAbstractSpinBox::NoButtons);
	pEdit->setAlignment(Qt::AlignRight);
	/* Do not tune to each digit while the user is typing */
	pEdit->setKeyboardTracking(false);

	QHBoxLayout* pLayout = new QHBoxLayout(this);
	pLayout->setContentsMargins(0, 0, 0, 0);
	pLayout->setSpacing(0);

	const auto AddButton = [&](double dStep)
	{
		QToolButton* pButton = new QToolButton(this);
		const int iArrows = std::abs(dStep) >= 100.0 ? 3 : std::abs(dStep) >= 10.0 ? 2 : 1;
		pButton->setText(QString(iArrows, dStep < 0.0 ? QChar(0x2039) : QChar(0x203A)));
		pButton->setToolTip(QString("%1%2").arg(dStep > 0.0 ? "+" : "").arg(dStep));
		pButton->setAutoRepeat(true);
		pButton->setFocusPolicy(Qt::NoFocus);
		pButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
		pButton->setFixedWidth(
			pButton->fontMetrics().horizontalAdvance(pButton->text()) + 10);
		connect(pButton, &QToolButton::clicked, this,
			[this, dStep]() { pEdit->setValue(pEdit->value() + dStep); });
		pLayout->addWidget(pButton);
	};

	for (const double dStep : {-100.0, -10.0, -1.0})
		AddButton(dStep);
	pLayout->addWidget(pEdit, 1);
	for (const double dStep : {1.0, 10.0, 100.0})
		AddButton(dStep);

	setFocusProxy(pEdit);
	connect(pEdit, &QDoubleSpinBox::valueChanged,
		this, &CFrequencyCounter::valueChanged);
}

void CFrequencyCounter::setRange(double dMin, double dMax)
{
	pEdit->setRange(dMin, dMax);
	pEdit->setMinimumWidth(pEdit->sizeHint().width());
}

double CFrequencyCounter::value() const
{
	return pEdit->value();
}

void CFrequencyCounter::setValue(double dNewValue)
{
	pEdit->setValue(dNewValue);
}
