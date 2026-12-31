/******************************************************************************\
 *
 * Description:
 *	Qt Widgets plot for Dream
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

#include <QMouseEvent>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <cstring>

CGraphWidget::CGraphWidget(QWidget* parent) : QWidget(parent)
{
	setCursor(Qt::CrossCursor);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void CGraphWidget::Reset()
{
	curves = {};
	clouds = {};
	markers = {};
	labels = {};
	Scales = {};
	enabled = {true, true, false};
	showGrid = true;
	title.clear();
	ClearBand();
	SetWaterfallVisible(false);
}

void CGraphWidget::SetTitle(const QString& text)
{
	title = text;
	update();
}

void CGraphWidget::SetColors(const QColor& canvas, const QColor& lines)
{
	background = canvas;
	grid = lines;
	update();
}

void CGraphWidget::SetGridVisible(bool visible)
{
	showGrid = visible;
	update();
}

void CGraphWidget::SetAxisTitle(EAxis axis, const QString& text)
{
	labels[axis] = text;
	update();
}

void CGraphWidget::EnableAxis(EAxis axis, bool visible)
{
	enabled[axis] = visible;
	update();
}

void CGraphWidget::SetAxisScale(EAxis axis, double low, double high)
{
	if (!std::isfinite(high - low)) return;
	if (low > high) std::swap(low, high);
	if (high - low < 1e-9 * std::max(1., std::abs(high))) {
		low -= 0.5;
		high += 0.5;
	}
	if (low >= high) return;
	Scales[axis] = {low, high, 0, 1};
	update();
}

void CGraphWidget::SetAxisDivisions(EAxis axis, double range, int steps, int subdivisions)
{
	if (!(range > 0) || !std::isfinite(range) || steps <= 0) return;
	Scales[axis] = {-range, range, 2 * steps, std::max(1, subdivisions)};
	update();
}

void CGraphWidget::SetupCurve(ECurve curve, const QColor& color, double weight, const QString& legend)
{
	curves[curve] = {{}, color, legend, weight};
	update();
}

void CGraphWidget::SetCurveData(ECurve curve, const QList<QPointF>& points)
{
	curves[curve].points = points;
	update();
}

void CGraphWidget::SetupCloud(ECloud cloud, ESymbol symbol, int size, const QColor& color,
	const QString& legend)
{
	clouds[cloud] = {{}, color, legend, double(size), symbol};
	update();
}

void CGraphWidget::SetCloudData(ECloud cloud, const QList<QPointF>& points)
{
	clouds[cloud].points = points;
	update();
}

void CGraphWidget::SetupMarker(EMarker id, Qt::Orientation orientation, const QColor& color)
{
	markers[id] = {orientation, color};
	update();
}

void CGraphWidget::SetMarkerPos(EMarker id, double pos)
{
	markers[id].position = pos;
	markers[id].visible = std::isfinite(pos);
	update();
}

void CGraphWidget::SetBand(double start, double end, const QColor& color)
{
	bandStart = start;
	bandEnd = end;
	band = color;
	update();
}

void CGraphWidget::ClearBand()
{
	band = QColor();
	update();
}

void CGraphWidget::SetWaterfallVisible(bool visible)
{
	waterfall = visible;
	if (!visible) history = QImage();
	update();
}

int CGraphWidget::GetPlotWidth() const
{
	return int(GetPlotArea().width());
}

void CGraphWidget::AddWaterfallLine(const QList<QRgb>& line)
{
	const QSize extent = GetPlotArea().size().toSize();
	if (!waterfall || extent.isEmpty() || line.size() != extent.width()) return;
	if (history.size() != extent) {
		history = QImage(extent, QImage::Format_RGB32);
		if (history.isNull()) return;
		history.fill(background);
		newest = 0;
	}
	// Store each row once. Painting two slices avoids copying the full history.
	newest = (newest + history.height() - 1) % history.height();
	std::memcpy(history.scanLine(newest), line.constData(), size_t(line.size()) * sizeof(QRgb));
	update();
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
	QWidget::mousePressEvent(pEvent);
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

QRectF CGraphWidget::GetPlotArea() const
{
	const auto fm = fontMetrics();
	const int h = fm.height() + 3;
	const int edge = fm.horizontalAdvance("-000.00") + 6;
	auto margin = [&](EAxis axis) {
		return enabled[axis] ? edge + (labels[axis].isEmpty() ? 0 : h) : edge / 2;
	};
	auto hasLegend = [](const Series& series) { return !series.legend.isEmpty(); };
	const bool legend = std::any_of(curves.begin(), curves.end(), hasLegend) ||
		std::any_of(clouds.begin(), clouds.end(), hasLegend);
	const int bottom = enabled[X_BOTTOM] ? (labels[X_BOTTOM].isEmpty() ? h : 2*h) : 0;
	QRectF area = QRectF(rect()).adjusted(margin(Y_LEFT), title.isEmpty() ? h/2 : h + 4,
		-margin(Y_RIGHT), -bottom - 4 - (legend ? h : 0));
	// Equal units on the constellation axes preserve the shape of the cloud.
	if (Scales[X_BOTTOM].iDivisions && Scales[Y_LEFT].iDivisions) {
		const double side = std::min(area.width(), area.height());
		const QPointF center = area.center();
		area.setSize(QSizeF(side, side));
		area.moveCenter(center);
	}
	return area;
}

void CGraphWidget::paintEvent(QPaintEvent*)
{
	const QRectF area = GetPlotArea();
	if (area.isEmpty()) return;
	QPainter p(this);
	const auto fm = fontMetrics();
	const int h = fm.height() + 3;
	const QColor text = palette().windowText().color();
	const QColor line = grid.isValid() ? grid : palette().mid().color();
	p.fillRect(area, background.isValid() ? background : palette().base().color());
	p.setPen(text);
	p.drawText(QRect(0, 0, width(), h), Qt::AlignCenter,
		fm.elidedText(title, Qt::ElideRight, width()));

	auto map = [&](EAxis axis, double value) {
		const auto& s = Scales[axis];
		const double ratio = (value - s.dMin) / (s.dMax - s.dMin);
		return axis == X_BOTTOM ? area.left() + ratio * area.width()
		                        : area.bottom() - ratio * area.height();
	};

	if (waterfall && history.size() == area.size().toSize()) {
		const int w = history.width(), n = history.height() - newest;
		p.drawImage(area.topLeft(), history, QRect(0, newest, w, n));
		if (newest) p.drawImage(area.topLeft() + QPointF(0, n), history, QRect(0, 0, w, newest));
	}

	for (EAxis axis : {X_BOTTOM, Y_LEFT, Y_RIGHT}) {
		if (!enabled[axis]) continue;
		const bool x = axis == X_BOTTOM, right = axis == Y_RIGHT;
		const auto& s = Scales[axis];
		const int room = x ? int(area.width()) / (fm.horizontalAdvance("-000.00") + 8)
		                   : int(area.height()) / h;
		const int count = std::clamp(room, 2, 8);
		const double range = s.dMax - s.dMin;
		double step = range / count;
		int subdivisions = 1;
		if (s.iDivisions) {
			int merge = 1;
			while (merge < s.iDivisions/2 &&
				(s.iDivisions/2 % merge || s.iDivisions/merge > count)) ++merge;
			step = range * merge / s.iDivisions;
			subdivisions = s.iSubSteps * merge;
		} else {
			const double unit = std::pow(10., std::floor(std::log10(step)));
			const double n = step / unit;
			step = unit * (n <= 1 ? 1 : n <= 2 ? 2 : n <= 5 ? 5 : 10);
		}
		const double delta = step / subdivisions;
		const double first = std::ceil(s.dMin / delta - 1e-8);
		const int decimals = s.iDivisions ? 2 : std::clamp(int(-std::floor(std::log10(step))), 0, 8);
		for (int i = 0; i <= count * subdivisions + 1; ++i) {
			const double value = (first + i) * delta;
			if (value > s.dMax + delta * 1e-8) break;
			const double pos = map(axis, value);
			const bool major = std::fmod(first + i, subdivisions) == 0;
			if (showGrid && !right) {
				p.setPen(QPen(line, 0, major ? Qt::DashLine : Qt::DotLine));
				if (x) p.drawLine(QPointF(pos, area.top()), QPointF(pos, area.bottom()));
				else p.drawLine(QPointF(area.left(), pos), QPointF(area.right(), pos));
			}
			if (!major) continue;
			p.setPen(text);
			const QString label = QString::number(value == 0 ? 0 : value, 'f', decimals);
			const int w = fm.horizontalAdvance(label) + 2;
			const double left = x ? pos - w/2. : right ? area.right()+4 : area.left()-w-4;
			p.drawText(QRectF(left, x ? area.bottom()+2 : pos-h/2., w, h), Qt::AlignCenter, label);
		}
		p.save();
		p.setPen(text);
		if (x) p.translate(area.center().x(), area.bottom()+1.5*h+2);
		else {
			const double offset = fm.horizontalAdvance("-000.00") + 6 + h/2.;
			p.translate(right ? area.right()+offset : area.left()-offset, area.center().y());
			p.rotate(right ? 90 : -90);
		}
		const int length = int(x ? area.width() : area.height());
		p.drawText(QRectF(-length/2., -h/2., length, h), Qt::AlignCenter,
			fm.elidedText(labels[axis], Qt::ElideRight, length));
		p.restore();
	}

	p.setClipRect(area);
	if (band.isValid()) {
		const QRectF span(QPointF(map(X_BOTTOM, bandStart), area.top()),
		                  QPointF(map(X_BOTTOM, bandEnd), area.bottom()));
		p.fillRect(span.normalized(), band);
	}
	for (const auto& m : markers) {
		if (!m.visible) continue;
		p.setPen(QPen(m.color, 1, Qt::DashLine));
		if (m.orientation == Qt::Vertical) {
			const double x = map(X_BOTTOM, m.position);
			p.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
		} else {
			const double y = map(Y_LEFT, m.position);
			p.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
		}
	}

	// Keep the live trace visible when it coincides with peak hold.
	for (ECurve curve : {CURVE_2, CURVE_1}) {
		const auto& series = curves[curve];
		if (series.points.isEmpty()) continue;
		const EAxis y = curve == CURVE_1 ? Y_LEFT : Y_RIGHT;
		p.setPen(QPen(series.color, series.width));
		QPolygonF path;
		path.reserve(series.points.size());
		for (const auto& v : series.points) {
			if (std::isfinite(v.x()) && std::isfinite(v.y())) {
				path.append(QPointF(map(X_BOTTOM, v.x()), map(y, v.y())));
			} else {
				p.drawPolyline(path);
				path.clear();
			}
		}
		p.drawPolyline(path);
	}
	for (const auto& cloud : clouds) {
		const double r = cloud.width/2;
		p.setPen(cloud.symbol == SYM_XCROSS ? QPen(cloud.color) : QPen(Qt::NoPen));
		p.setBrush(cloud.color);
		for (const auto& v : cloud.points) {
			const QPointF point(map(X_BOTTOM, v.x()), map(Y_LEFT, v.y()));
			if (!area.contains(point)) continue;
			const QRectF box(point.x()-r, point.y()-r, cloud.width, cloud.width);
			if (cloud.symbol == SYM_ELLIPSE) p.drawEllipse(box);
			else if (cloud.symbol == SYM_RECT) p.drawRect(box);
			else {
				p.drawLine(box.topLeft(), box.bottomRight());
				p.drawLine(box.topRight(), box.bottomLeft());
			}
		}
	}
	p.setClipping(false);
	p.setBrush(Qt::NoBrush);
	p.setPen(text);
	p.drawRect(area.adjusted(-1, -1, 0, 0));

	// Keep the legend outside the measurements, including the outer QAM points.
	QList<const Series*> keys;
	for (const auto& curve : curves) if (!curve.legend.isEmpty()) keys.append(&curve);
	for (const auto& cloud : clouds) if (!cloud.legend.isEmpty()) keys.append(&cloud);
	if (keys.isEmpty()) return;
	const int slot = width() / int(keys.size());
	int total = 0;
	for (const auto* key : keys) total += std::min(slot, fm.horizontalAdvance(key->legend) + 32);
	int left = (width()-total)/2;
	for (const auto* key : keys) {
		const int w = std::min(slot, fm.horizontalAdvance(key->legend) + 32);
		p.fillRect(left+4, height()-h/2-2, 13, 4, key->color);
		p.setPen(text);
		p.drawText(QRect(left+21, height()-h, w-21, h), Qt::AlignLeft | Qt::AlignVCenter,
			fm.elidedText(key->legend, Qt::ElideRight, w-21));
		left += w;
	}
}
