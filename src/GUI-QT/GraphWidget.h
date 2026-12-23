/******************************************************************************\
 *
 * Description:
 *	Plot widget based on Qt Graphs, see res/DRMGraph.qml for the scene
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

#ifndef __GRAPHWIDGET_H
#define __GRAPHWIDGET_H

#include <QColor>
#include <QImage>
#include <QList>
#include <QPointF>
#include <QQuickPaintedItem>
#include <QQuickWidget>
#include <QString>

class QLineSeries;
class QScatterSeries;
class QValueAxis;

/* Classes ********************************************************************/

/* Scrolling image shown behind the axes, the newest line is on top */
class CWaterfallItem : public QQuickPaintedItem
{
	Q_OBJECT

public:
	CWaterfallItem(QQuickItem* parent = nullptr);

	void paint(QPainter* pPainter) override;
	void AddLine(const QList<QRgb>& vecLine);
	void Clear();

protected:
	QImage Image;
};


class CGraphWidget : public QQuickWidget
{
	Q_OBJECT

public:
	enum EAxis { X_BOTTOM, Y_LEFT, Y_RIGHT, NUM_AXES };
	/* CURVE_2 belongs to the right axis, everything else to the left one */
	enum ECurve { CURVE_1, CURVE_2, NUM_CURVES };
	enum ECloud { CLOUD_1, CLOUD_2, CLOUD_3, NUM_CLOUDS };
	enum EMarker { MARKER_1, MARKER_2, MARKER_3, MARKER_4, MARKER_5, NUM_MARKERS };
	enum ESymbol { SYM_ELLIPSE, SYM_RECT, SYM_XCROSS };

	CGraphWidget(QWidget* parent = nullptr);

	/* Remove all data, markers and legend entries */
	void Reset();

	void SetTitle(const QString& strTitle);
	void SetColors(const QColor& Background, const QColor& Grid);
	void SetGridVisible(bool bVisible);

	/* Axes */
	void SetAxisTitle(EAxis eAxis, const QString& strTitle);
	void EnableAxis(EAxis eAxis, bool bEnable);
	/* Ticks are placed at "nice" positions */
	void SetAxisScale(EAxis eAxis, double dMin, double dMax);
	/* Symmetrical scale, "iSteps" divisions on each side of the origin */
	void SetAxisDivisions(EAxis eAxis, double dRange, int iSteps, int iSubSteps);
	double GetAxisMax(EAxis eAxis) const { return Scales[eAxis].dMax; }

	/* Lines. The title is only shown in the legend */
	void SetupCurve(ECurve eCurve, const QColor& Color, double dWidth,
		const QString& strLegend = QString());
	void SetCurveData(ECurve eCurve, const QList<QPointF>& Points);

	/* Unconnected points */
	void SetupCloud(ECloud eCloud, ESymbol eSymbol, int iSize,
		const QColor& Color, const QString& strLegend = QString());
	void SetCloudData(ECloud eCloud, const QList<QPointF>& Points);

	/* Dashed lines across the whole plot (y position is for the left axis) */
	void SetupMarker(EMarker eMarker, Qt::Orientation eOrientation,
		const QColor& Color);
	void SetMarkerPos(EMarker eMarker, double dPos);

	/* Highlighted range of the x-axis */
	void SetBand(double dStart, double dEnd, const QColor& Color);
	void ClearBand();

	/* Waterfall */
	void SetWaterfallVisible(bool bVisible);
	int GetPlotWidth() const;
	void AddWaterfallLine(const QList<QRgb>& vecLine);

	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

signals:
	/* The user clicked into the plot, position is in axis coordinates */
	void selected(const QPointF& pos);

protected:
	struct SScale
	{
		double	dMin = 0.0, dMax = 1.0;
		int		iDivisions = 0; /* 0: automatic */
		int		iSubSteps = 1;
	};

	void mousePressEvent(QMouseEvent* pEvent) override;
	void resizeEvent(QResizeEvent* pEvent) override;
	void changeEvent(QEvent* pEvent) override;

	void UpdateTicks(EAxis eAxis);
	void UpdatePalette();
	QRectF GetPlotArea() const;
	void SetSceneProperty(const char* strName, const QVariant& Value);

	/* These objects are owned by the QML scene. They are null when the scene
	   could not be loaded */
	QValueAxis*		pAxes[NUM_AXES];
	QLineSeries*	pCurves[NUM_CURVES];
	QScatterSeries*	pClouds[NUM_CLOUDS];
	QObject*		pMarkers[NUM_MARKERS];
	CWaterfallItem*	pWaterfall;
	SScale			Scales[NUM_AXES];
};

#endif
