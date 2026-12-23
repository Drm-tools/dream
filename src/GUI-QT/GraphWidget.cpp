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

#include "GraphWidget.h"

#include <QEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QQmlEngine>
#include <QQmlError>
#include <QQuickItem>
#include <QResizeEvent>
#include <QtGraphs/QLineSeries>
#include <QtGraphs/QScatterSeries>
#include <QtGraphs/QValueAxis>
#include <algorithm>
#include <cmath>
#include <cstring>

/* Definitions ****************************************************************/
/* Upper limit of labelled ticks and the space in pixels needed by each */
#define MAX_NUM_MAJOR_TICKS		8
#define MIN_X_TICK_DISTANCE		45
#define MIN_Y_TICK_DISTANCE		25


/* Implementation *************************************************************/

/* CWaterfallItem ----------------------------------------------------------- */
CWaterfallItem::CWaterfallItem(QQuickItem* parent) : QQuickPaintedItem(parent)
{
	setOpaquePainting(false);
}

void CWaterfallItem::paint(QPainter* pPainter)
{
	pPainter->drawImage(0, 0, Image);
}

void CWaterfallItem::AddLine(const QList<QRgb>& vecLine)
{
	const int iWidth = int(vecLine.size());
	const int iHeight = int(height());
	if (iWidth <= 0 || iHeight <= 0)
		return;

	if (Image.width() != iWidth || Image.height() != iHeight)
	{
		QImage NewImage(iWidth, iHeight, QImage::Format_ARGB32_Premultiplied);
		NewImage.fill(Qt::transparent);

		/* The frequency scale depends on the width, therefore the history can
		   only be kept if nothing but the height has changed */
		if (Image.width() == iWidth)
		{
			const int iLines = std::min(iHeight, Image.height());
			for (int i = 0; i < iLines; i++)
				std::memcpy(NewImage.scanLine(i), Image.constScanLine(i),
					size_t(iWidth) * sizeof(QRgb));
		}
		Image = NewImage;
	}

	/* Scroll down by one line and put the new one on top */
	uchar* pBits = Image.bits();
	std::memmove(pBits + Image.bytesPerLine(), pBits,
		size_t(Image.bytesPerLine()) * size_t(iHeight - 1));
	std::memcpy(pBits, vecLine.constData(), size_t(iWidth) * sizeof(QRgb));

	update();
}

void CWaterfallItem::Clear()
{
	Image = QImage();
	update();
}


/* CGraphWidget ------------------------------------------------------------- */
CGraphWidget::CGraphWidget(QWidget* parent) : QQuickWidget(parent),
	pAxes(), pCurves(), pClouds(), pMarkers(), pWaterfall(nullptr)
{
	static const int iTypeId =
		qmlRegisterType<CWaterfallItem>("Dream", 1, 0, "WaterfallItem");
	(void)iTypeId;

	setResizeMode(QQuickWidget::SizeRootObjectToView);
	setFocusPolicy(Qt::NoFocus);
	setCursor(Qt::CrossCursor);
	setSource(QUrl("qrc:/qml/DRMGraph.qml"));

	QObject* pRoot = rootObject();
	if (pRoot == nullptr)
	{
		/* Most likely the QtGraphs QML module is not installed */
		const QList<QQmlError> Errors = errors();
		for (const QQmlError& Error : Errors)
			qWarning("Plot: %s", qPrintable(Error.toString()));
		return;
	}

	pAxes[X_BOTTOM] = pRoot->property("xBottom").value<QValueAxis*>();
	pAxes[Y_LEFT] = pRoot->property("yLeft").value<QValueAxis*>();
	pAxes[Y_RIGHT] = pRoot->property("yRight").value<QValueAxis*>();
	pCurves[CURVE_1] = pRoot->property("curve1").value<QLineSeries*>();
	pCurves[CURVE_2] = pRoot->property("curve2").value<QLineSeries*>();
	pClouds[CLOUD_1] = pRoot->property("cloud1").value<QScatterSeries*>();
	pClouds[CLOUD_2] = pRoot->property("cloud2").value<QScatterSeries*>();
	pClouds[CLOUD_3] = pRoot->property("cloud3").value<QScatterSeries*>();
	pMarkers[MARKER_1] = pRoot->property("marker1").value<QObject*>();
	pMarkers[MARKER_2] = pRoot->property("marker2").value<QObject*>();
	pMarkers[MARKER_3] = pRoot->property("marker3").value<QObject*>();
	pMarkers[MARKER_4] = pRoot->property("marker4").value<QObject*>();
	pMarkers[MARKER_5] = pRoot->property("marker5").value<QObject*>();
	pWaterfall = pRoot->property("waterfall").value<CWaterfallItem*>();

	UpdatePalette();
	Reset();
}

void CGraphWidget::SetSceneProperty(const char* strName, const QVariant& Value)
{
	if (QObject* pRoot = rootObject())
		pRoot->setProperty(strName, Value);
}

QRectF CGraphWidget::GetPlotArea() const
{
	const QObject* pRoot = rootObject();
	return pRoot ? pRoot->property("plotArea").toRectF() : QRectF();
}

void CGraphWidget::Reset()
{
	for (QLineSeries* pCurve : pCurves)
	{
		if (pCurve == nullptr) continue;
		pCurve->clear();
		pCurve->setVisible(false);
		pCurve->setName(QString());
	}
	for (QScatterSeries* pCloud : pClouds)
	{
		if (pCloud == nullptr) continue;
		pCloud->clear();
		pCloud->setVisible(false);
		pCloud->setName(QString());
	}
	for (QObject* pMarker : pMarkers)
		if (pMarker != nullptr) pMarker->setProperty("active", false);
	ClearBand();
	SetWaterfallVisible(false);
	SetGridVisible(true);
}

void CGraphWidget::SetTitle(const QString& strTitle)
{
	SetSceneProperty("title", strTitle);
}

void CGraphWidget::SetColors(const QColor& Background, const QColor& Grid)
{
	SetSceneProperty("canvasColor", Background);
	SetSceneProperty("gridColor", Grid);
}

void CGraphWidget::SetGridVisible(bool bVisible)
{
	SetSceneProperty("gridVisible", bVisible);
}

void CGraphWidget::SetAxisTitle(EAxis eAxis, const QString& strTitle)
{
	static const char* const strNames[NUM_AXES] =
		{ "xTitle", "yLeftTitle", "yRightTitle" };
	SetSceneProperty(strNames[eAxis], strTitle);
}

void CGraphWidget::EnableAxis(EAxis eAxis, bool bEnable)
{
	if (eAxis == Y_RIGHT)
		SetSceneProperty("yRightVisible", bEnable);
	else if (pAxes[eAxis] != nullptr)
		pAxes[eAxis]->setVisible(bEnable);
}

void CGraphWidget::SetAxisScale(EAxis eAxis, double dMin, double dMax)
{
	if (!std::isfinite(dMin) || !std::isfinite(dMax))
		return;

	/* An axis must have an extent, but constant data does not have one */
	if (dMin > dMax)
		std::swap(dMin, dMax);
	if (dMax - dMin < 1e-9 * std::max(1.0, std::abs(dMax)))
	{
		dMin -= 0.5;
		dMax += 0.5;
	}

	SScale& Scale = Scales[eAxis];
	Scale.dMin = dMin;
	Scale.dMax = dMax;
	Scale.iDivisions = 0;
	UpdateTicks(eAxis);
}

void CGraphWidget::SetAxisDivisions(EAxis eAxis, double dRange, int iSteps,
	int iSubSteps)
{
	SScale& Scale = Scales[eAxis];
	Scale.dMin = -dRange;
	Scale.dMax = dRange;
	Scale.iDivisions = 2 * iSteps;
	Scale.iSubSteps = iSubSteps;
	UpdateTicks(eAxis);
}

void CGraphWidget::UpdateTicks(EAxis eAxis)
{
	QValueAxis* pAxis = pAxes[eAxis];
	if (pAxis == nullptr)
		return;

	const SScale& Scale = Scales[eAxis];
	const double dRange = Scale.dMax - Scale.dMin;
	const int iSpace = eAxis == X_BOTTOM ?
		width() / MIN_X_TICK_DISTANCE : height() / MIN_Y_TICK_DISTANCE;
	const int iMaxTicks = std::clamp(iSpace, 2, MAX_NUM_MAJOR_TICKS);
	double dStep;
	int iSubTicks = 0;
	if (Scale.iDivisions > 0)
	{
		/* Merge divisions if there is no room for all labels, but keep the one
		   at the origin */
		const int iSteps = Scale.iDivisions / 2;
		int iMerge = 1;
		while (iMerge < iSteps &&
			(iSteps % iMerge != 0 || Scale.iDivisions / iMerge > iMaxTicks))
			iMerge++;
		dStep = dRange / Scale.iDivisions * iMerge;
		iSubTicks = Scale.iSubSteps * iMerge - 1;
	}
	else
	{
		/* Smallest step of 1, 2 or 5 * 10^n which leaves room for the labels */
		const double dRawStep = dRange / iMaxTicks;
		const double dMagnitude = std::pow(10.0, std::floor(std::log10(dRawStep)));
		const double dNorm = dRawStep / dMagnitude * (1.0 - 1e-9);
		dStep = dMagnitude *
			(dNorm <= 1.0 ? 1.0 : dNorm <= 2.0 ? 2.0 : dNorm <= 5.0 ? 5.0 : 10.0);
	}

	/* Number of digits needed to show the step, but not more than two for
	   divisions because these are not "nice" values */
	const int iMaxDecimals = Scale.iDivisions > 0 ? 2 : 6;
	int iDecimals = 0;
	for (double dVal = dStep; iDecimals < iMaxDecimals &&
		std::abs(dVal - std::round(dVal)) > 1e-6 * dVal; dVal *= 10.0)
		iDecimals++;

	/* This is called for each update of the plot, but the setters do nothing
	   if the value stays the same */
	pAxis->setMin(Scale.dMin);
	pAxis->setMax(Scale.dMax);
	pAxis->setTickAnchor(Scale.iDivisions > 0 ? Scale.dMin : 0.0);
	pAxis->setTickInterval(dStep);
	pAxis->setSubTickCount(iSubTicks);
	pAxis->setLabelDecimals(iDecimals);
}

void CGraphWidget::SetupCurve(ECurve eCurve, const QColor& Color, double dWidth,
	const QString& strLegend)
{
	QLineSeries* pCurve = pCurves[eCurve];
	if (pCurve == nullptr)
		return;
	pCurve->setColor(Color);
	pCurve->setWidth(dWidth);
	pCurve->setName(strLegend);
	pCurve->setVisible(true);
}

void CGraphWidget::SetCurveData(ECurve eCurve, const QList<QPointF>& Points)
{
	if (pCurves[eCurve] != nullptr)
		pCurves[eCurve]->replace(Points);
}

void CGraphWidget::SetupCloud(ECloud eCloud, ESymbol eSymbol, int iSize,
	const QColor& Color, const QString& strLegend)
{
	QScatterSeries* pCloud = pClouds[eCloud];
	if (pCloud == nullptr)
		return;
	pCloud->setProperty("symbol", int(eSymbol));
	pCloud->setProperty("symbolSize", iSize);
	pCloud->setColor(Color);
	pCloud->setName(strLegend);
	pCloud->setVisible(true);
}

void CGraphWidget::SetCloudData(ECloud eCloud, const QList<QPointF>& Points)
{
	if (pClouds[eCloud] != nullptr)
		pClouds[eCloud]->replace(Points);
}

void CGraphWidget::SetupMarker(EMarker eMarker, Qt::Orientation eOrientation,
	const QColor& Color)
{
	QObject* pMarker = pMarkers[eMarker];
	if (pMarker == nullptr)
		return;
	pMarker->setProperty("vertical", eOrientation == Qt::Vertical);
	pMarker->setProperty("color", Color);
}

void CGraphWidget::SetMarkerPos(EMarker eMarker, double dPos)
{
	QObject* pMarker = pMarkers[eMarker];
	if (pMarker == nullptr)
		return;
	pMarker->setProperty("position", dPos);
	pMarker->setProperty("active", true);
}

void CGraphWidget::SetBand(double dStart, double dEnd, const QColor& Color)
{
	SetSceneProperty("bandStart", dStart);
	SetSceneProperty("bandEnd", dEnd);
	SetSceneProperty("bandColor", Color);
	SetSceneProperty("bandVisible", true);
}

void CGraphWidget::ClearBand()
{
	SetSceneProperty("bandVisible", false);
}

void CGraphWidget::SetWaterfallVisible(bool bVisible)
{
	if (pWaterfall == nullptr)
		return;
	if (!bVisible)
		pWaterfall->Clear();
	pWaterfall->setVisible(bVisible);
}

int CGraphWidget::GetPlotWidth() const
{
	return int(GetPlotArea().width());
}

void CGraphWidget::AddWaterfallLine(const QList<QRgb>& vecLine)
{
	if (pWaterfall != nullptr)
		pWaterfall->AddLine(vecLine);
}

QSize CGraphWidget::sizeHint() const
{
	return QSize(300, 250);
}

QSize CGraphWidget::minimumSizeHint() const
{
	return QSize(200, 150);
}

void CGraphWidget::mousePressEvent(QMouseEvent* pEvent)
{
	QQuickWidget::mousePressEvent(pEvent);
	const QRectF Area = GetPlotArea();
	const QPointF pos = pEvent->position();
	if (pEvent->button() != Qt::LeftButton || Area.isEmpty() || !Area.contains(pos))
		return;

	const SScale& X = Scales[X_BOTTOM];
	const SScale& Y = Scales[Y_LEFT];
	emit selected(QPointF(
		X.dMin + (pos.x() - Area.left()) / Area.width() * (X.dMax - X.dMin),
		Y.dMax - (pos.y() - Area.top()) / Area.height() * (Y.dMax - Y.dMin)));
}

void CGraphWidget::resizeEvent(QResizeEvent* pEvent)
{
	QQuickWidget::resizeEvent(pEvent);
	for (int i = 0; i < NUM_AXES; i++)
		UpdateTicks(EAxis(i));
}

void CGraphWidget::changeEvent(QEvent* pEvent)
{
	QQuickWidget::changeEvent(pEvent);
	if (pEvent->type() == QEvent::PaletteChange)
		UpdatePalette();
}

void CGraphWidget::UpdatePalette()
{
	setClearColor(palette().color(QPalette::Window));
	SetSceneProperty("backgroundColor", palette().color(QPalette::Window));
	SetSceneProperty("textColor", palette().color(QPalette::WindowText));
}
