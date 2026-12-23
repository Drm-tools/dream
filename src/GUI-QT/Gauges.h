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

#ifndef __GAUGES_H
#define __GAUGES_H

#include <QWidget>

class QDoubleSpinBox;

/* Classes ********************************************************************/

/* Bar with a scale. The palette defines the colors: "ButtonText" for the bar,
   "Highlight" for the part above the alarm level, "Base" for the background
   and "WindowText" for the scale */
class CLevelMeter : public QWidget
{
	Q_OBJECT

public:
	enum EScalePosition
	{
		LeadingScale,	/* Right of or below the bar */
		TrailingScale	/* Left of or above the bar */
	};

	CLevelMeter(QWidget* parent = nullptr);

	void setOrientation(Qt::Orientation eNewOrientation);
	void setScalePosition(EScalePosition eNewPosition);
	void setScale(double dNewMin, double dNewMax);
	void setScaleStepSize(double dNewStep); /* 0: automatic */
	void setAlarmLevel(double dNewLevel);
	double value() const { return dValue; }

	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

public slots:
	void setValue(double dNewValue);

protected:
	void paintEvent(QPaintEvent* pEvent) override;
	double GetStep(int iLength) const;

	Qt::Orientation	eOrientation;
	EScalePosition	eScalePosition;
	double			dMin, dMax, dStep;
	double			dAlarmLevel;
	double			dValue;
};


/* Shows an angle in degrees, 0 is at the top and it turns clockwise */
class CPhaseDial : public QWidget
{
	Q_OBJECT

public:
	CPhaseDial(QWidget* parent = nullptr);

	double value() const { return dValue; }
	QSize sizeHint() const override;

public slots:
	void setValue(double dNewValue);

protected:
	void paintEvent(QPaintEvent* pEvent) override;

	double dValue;
};


/* Number entry with buttons for steps of 1, 10 and 100 on both sides */
class CFrequencyCounter : public QWidget
{
	Q_OBJECT

public:
	CFrequencyCounter(QWidget* parent = nullptr);

	void setRange(double dMin, double dMax);
	double value() const;

public slots:
	void setValue(double dNewValue);

signals:
	void valueChanged(double dValue);

protected:
	QDoubleSpinBox* pEdit;
};

#endif
