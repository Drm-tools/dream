#include "litehtmlwidget.h"

// class History { // TODO
void History::back() {}
void History::forward() {}
void History::clear() {}
bool History::canGoBack() { return false; }
bool History::canGoForward() { return false; }

void LiteHtmlWidget::resizeEvent(QResizeEvent *)
{
    m_container.setViewportSize(size());
    m_document->media_changed();
    m_document->render(float(width()));
}

// Qt calls this when the window needs drawing.
void LiteHtmlWidget::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), Qt::white);

    litehtml::position clip(0, 0, float(width()), float(height()));
    m_document->draw(reinterpret_cast<litehtml::uint_ptr>(&painter),
                     0, 0, &clip);
}

void LiteHtmlWidget::mousePressEvent(QMouseEvent *e)
{
    const auto p = e->position();
    litehtml::position::vector boxes;
    m_document->on_lbutton_down(float(p.x()), float(p.y()), float(p.x()), float(p.y()), boxes);
    update();
}

void LiteHtmlWidget::mouseReleaseEvent(QMouseEvent *e)
{
    const auto p = e->position();
    litehtml::position::vector boxes;
    m_document->on_lbutton_up(float(p.x()), float(p.y()), float(p.x()), float(p.y()), boxes);
    update();
}