// SPDX-License-Identifier: GPL-2.0-or-later
#include "GraphWidget.h"
#include "Gauges.h"
#include <QTest>
#include <QSignalSpy>
#include <cmath>

class Plot : public CGraphWidget
{
public:
    using CGraphWidget::GetPlotArea;
    Plot()
    {
        resize(560, 320);
        SetColors(Qt::white, Qt::gray);
        SetGridVisible(false);
    }
    QImage renderPlot()
    {
        QImage image(size(), QImage::Format_RGB32);
        render(&image);
        return image;
    }
};

class PlotTest : public QObject
{
    Q_OBJECT
private slots:
    void dualAxes()
    {
        Plot p;
        p.EnableAxis(Plot::Y_RIGHT, true);
        p.SetAxisScale(Plot::X_BOTTOM, -10, 10);
        p.SetAxisScale(Plot::Y_LEFT, -140, 0);
        p.SetAxisScale(Plot::Y_RIGHT, 0, 4);
        p.SetupCurve(Plot::CURVE_1, Qt::red, 3);
        p.SetupCurve(Plot::CURVE_2, Qt::blue, 3);
        p.SetCurveData(Plot::CURVE_1, {{-10,-105}, {10,-105}});
        p.SetCurveData(Plot::CURVE_2, {{-10,3}, {10,3}});
        const QRectF a = p.GetPlotArea();
        const auto image = p.renderPlot();
        QCOMPARE(image.pixelColor(a.center().toPoint() + QPoint(0, qRound(a.height()/4))), QColor(Qt::red));
        QCOMPARE(image.pixelColor(a.center().toPoint() - QPoint(0, qRound(a.height()/4))), QColor(Qt::blue));
        QSignalSpy spy(&p, &Plot::selected);
        QTest::mouseClick(&p, Qt::LeftButton, Qt::NoModifier, QPoint(1,1));
        QVERIFY(spy.isEmpty());
        QTest::mouseClick(&p, Qt::LeftButton, Qt::NoModifier, a.center().toPoint());
        QCOMPARE(spy.size(), 1);
        const QPointF selected = spy.takeFirst().at(0).toPointF();
        QVERIFY(std::abs(selected.x()) < 0.1);
        QVERIFY(std::abs(selected.y() + 70) < 0.5);
    }

    void peakHold()
    {
        Plot p;
        // The TX spectrum uses the same range on a hidden second axis.
        p.SetAxisScale(Plot::Y_LEFT, -140, 0);
        p.SetAxisScale(Plot::Y_RIGHT, -140, 0);
        p.SetupCurve(Plot::CURVE_1, Qt::cyan, 3);
        p.SetupCurve(Plot::CURVE_2, Qt::yellow, 3);
        p.SetCurveData(Plot::CURVE_2, {{0,-70}, {1,-70}});
        const auto center = p.GetPlotArea().center().toPoint();
        QCOMPARE(p.renderPlot().pixelColor(center), QColor(Qt::yellow));
        p.SetCurveData(Plot::CURVE_1, {{0,-70}, {1,-70}});
        QCOMPARE(p.renderPlot().pixelColor(center), QColor(Qt::cyan));
    }

    void waterfall()
    {
        Plot p;
        p.EnableAxis(Plot::Y_LEFT, false);
        p.SetWaterfallVisible(true);
        const auto area = p.GetPlotArea();
        for (int i = 0; i < area.height()+1; ++i)
            p.AddWaterfallLine(QList<QRgb>(p.GetPlotWidth(), qRgb(255,0,0)));
        p.AddWaterfallLine(QList<QRgb>(p.GetPlotWidth(), qRgb(0,0,255)));
        const auto image = p.renderPlot();
        const QPoint top = area.topLeft().toPoint()+QPoint(10,0);
        QCOMPARE(image.pixelColor(top), QColor(Qt::blue));
        QCOMPARE(image.pixelColor(top + QPoint(0,1)), QColor(Qt::red));
        p.Reset();
        p.SetGridVisible(false);
        QCOMPARE(p.renderPlot().pixelColor(p.GetPlotArea().center().toPoint()), QColor(Qt::white));
    }

    void constellation()
    {
        Plot p;
        p.SetAxisDivisions(Plot::X_BOTTOM, 1.5, 3, 5);
        p.SetAxisDivisions(Plot::Y_LEFT, 1.5, 3, 5);
        const auto a = p.GetPlotArea();
        QCOMPARE(a.width(), a.height());
        p.SetupCloud(Plot::CLOUD_1, Plot::SYM_RECT, 4, Qt::red);
        p.SetCloudData(Plot::CLOUD_1, {{0,0}});
        QCOMPARE(p.renderPlot().pixelColor(a.center().toPoint()), QColor(Qt::red));
    }

    void tuning()
    {
        CFrequencyCounter f;
        f.setRange(1, 300000);
        QSignalSpy spy(&f, &CFrequencyCounter::valueChanged);
        f.setValue(145300);
        QCOMPARE(f.value(), 145300.);
        QCOMPARE(spy.size(), 1);
        f.setValue(400000);
        QCOMPARE(f.value(), 300000.);
    }
};
QTEST_MAIN(PlotTest)
#include "tst_plot.moc"
