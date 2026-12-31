#include "qpaintercontainer.h"

#include <QFile>
#include <QFont>
#include <QFontMetricsF>
#include <QGradient>
#include <QLocale>
#include <QtMath>

namespace {

struct Font {
    QFont font;
    QFontMetricsF metrics;
    explicit Font(const QFont &f) : font(f), metrics(f) {}
};

QColor toQColor(const litehtml::web_color &c)
{
    return QColor(c.red, c.green, c.blue, c.alpha);
}

QRectF toRect(const litehtml::position &p)
{
    return QRectF(p.x, p.y, p.width, p.height);
}

// Rectangle with elliptical corners.
QPainterPath roundedPath(const QRectF &r, const litehtml::border_radiuses &b)
{
    QPainterPath p;
    p.moveTo(r.left() + b.top_left_x, r.top());
    p.lineTo(r.right() - b.top_right_x, r.top());
    p.arcTo(r.right() - 2 * b.top_right_x, r.top(),
            2 * b.top_right_x, 2 * b.top_right_y, 90, -90);
    p.lineTo(r.right(), r.bottom() - b.bottom_right_y);
    p.arcTo(r.right() - 2 * b.bottom_right_x, r.bottom() - 2 * b.bottom_right_y,
            2 * b.bottom_right_x, 2 * b.bottom_right_y, 0, -90);
    p.lineTo(r.left() + b.bottom_left_x, r.bottom());
    p.arcTo(r.left(), r.bottom() - 2 * b.bottom_left_y,
            2 * b.bottom_left_x, 2 * b.bottom_left_y, 270, -90);
    p.lineTo(r.left(), r.top() + b.top_left_y);
    p.arcTo(r.left(), r.top(), 2 * b.top_left_x, 2 * b.top_left_y, 180, -90);
    p.closeSubpath();
    return p;
}

QString localPath(const QUrl &u)
{
    if (u.scheme() == QLatin1String("qrc"))
        return QLatin1Char(':') + u.path();
    return u.toLocalFile(); // empty for remote URLs
}

// Calls draw() once per repeated copy of the layer's origin box.
template<typename Draw>
void forEachTile(const litehtml::background_layer &layer, Draw draw)
{
    const QRectF clip = toRect(layer.clip_box);
    const QRectF tile = toRect(layer.origin_box);
    if (tile.isEmpty())
        return;

    const bool rx = layer.repeat == litehtml::background_repeat_repeat
                 || layer.repeat == litehtml::background_repeat_repeat_x;
    const bool ry = layer.repeat == litehtml::background_repeat_repeat
                 || layer.repeat == litehtml::background_repeat_repeat_y;
    qreal x0 = tile.x(), y0 = tile.y();
    if (rx)
        x0 -= qCeil((x0 - clip.left()) / tile.width()) * tile.width();
    if (ry)
        y0 -= qCeil((y0 - clip.top()) / tile.height()) * tile.height();

    for (qreal y = y0; !ry || y < clip.bottom(); y += tile.height()) {
        for (qreal x = x0; !rx || x < clip.right(); x += tile.width()) {
            draw(QRectF(QPointF(x, y), tile.size()));
            if (!rx) break;
        }
        if (!ry) break;
    }
}

void addStops(QGradient &g, const litehtml::background_layer::gradient_base &source,
              bool reversed = false)
{
    for (const auto &stop : source.color_points)
        g.setColorAt(reversed ? 1.0 - stop.offset : stop.offset, toQColor(stop.color));
}

} // namespace

class QPainterContainer::PainterScope
{
public:
    PainterScope(const QPainterContainer &c, litehtml::uint_ptr hdc)
        : p(reinterpret_cast<QPainter *>(hdc))
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        for (const QPainterPath &clip : c.m_clips)
            p->setClipPath(clip, Qt::IntersectClip);
    }
    ~PainterScope() { p->restore(); }
    Q_DISABLE_COPY_MOVE(PainterScope)
    QPainter *const p;
};

// ---- fonts and text ----

litehtml::uint_ptr QPainterContainer::create_font(const litehtml::font_description &descr,
                                                  const litehtml::document *,
                                                  litehtml::font_metrics *fm)
{
    QStringList families;
    const auto names = QString::fromStdString(descr.family).split(u',', Qt::SkipEmptyParts);
    for (QString name : names) {
        name = name.trimmed();
        name.remove(u'"').remove(u'\'');
        families << name;
    }

    QFont font;
    font.setFamilies(families);
    if (families.contains(QLatin1String("monospace")))
        font.setStyleHint(QFont::Monospace);
    else if (families.contains(QLatin1String("serif")))
        font.setStyleHint(QFont::Serif);
    else
        font.setStyleHint(QFont::SansSerif);
    font.setPixelSize(qMax(1, qRound(descr.size)));
    font.setWeight(QFont::Weight(qBound(1, descr.weight, 1000)));
    font.setItalic(descr.style == litehtml::font_style_italic);
    font.setUnderline(descr.decoration_line & litehtml::text_decoration_line_underline);
    font.setStrikeOut(descr.decoration_line & litehtml::text_decoration_line_line_through);
    font.setOverline(descr.decoration_line & litehtml::text_decoration_line_overline);

    auto *f = new Font(font);
    if (fm) {
        fm->font_size = descr.size;
        fm->ascent = f->metrics.ascent();
        fm->descent = f->metrics.descent();
        fm->height = fm->ascent + fm->descent;
        fm->x_height = f->metrics.xHeight();
        fm->ch_width = f->metrics.horizontalAdvance(u'0');
        fm->draw_spaces = descr.decoration_line != litehtml::text_decoration_line_none
                          || descr.style == litehtml::font_style_italic;
        fm->sub_shift = descr.size / 5;
        fm->super_shift = descr.size / 3;
    }
    return reinterpret_cast<litehtml::uint_ptr>(f);
}

void QPainterContainer::delete_font(litehtml::uint_ptr hFont)
{
    delete reinterpret_cast<Font *>(hFont);
}

litehtml::pixel_t QPainterContainer::text_width(const char *text, litehtml::uint_ptr hFont)
{
    const auto *f = reinterpret_cast<Font *>(hFont);
    return f->metrics.horizontalAdvance(QString::fromUtf8(text));
}

void QPainterContainer::draw_text(litehtml::uint_ptr hdc, const char *text,
                                  litehtml::uint_ptr hFont, litehtml::web_color color,
                                  const litehtml::position &pos)
{
    const auto *f = reinterpret_cast<Font *>(hFont);
    PainterScope s(*this, hdc);
    s.p->setFont(f->font);
    s.p->setPen(toQColor(color));
    // pos is the line box; QPainter wants the baseline.
    s.p->drawText(QPointF(pos.x, pos.y + f->metrics.ascent()),
                  QString::fromUtf8(text));
}

litehtml::pixel_t QPainterContainer::pt_to_px(float pt) const { return pt * 96.0f / 72.0f; }
litehtml::pixel_t QPainterContainer::get_default_font_size() const { return 16; }
const char *QPainterContainer::get_default_font_name() const
{
    return m_defaultFamily.constData();
}

void QPainterContainer::transform_text(litehtml::string &text, litehtml::text_transform tt)
{
    QString s = QString::fromStdString(text);
    if (s.isEmpty())
        return;
    if (tt == litehtml::text_transform_uppercase)
        s = s.toUpper();
    else if (tt == litehtml::text_transform_lowercase)
        s = s.toLower();
    else if (tt == litehtml::text_transform_capitalize)
        s[0] = s[0].toUpper();
    text = s.toStdString();
}

// ---- painting ----

void QPainterContainer::draw_list_marker(litehtml::uint_ptr hdc,
                                         const litehtml::list_marker &marker)
{
    PainterScope s(*this, hdc);
    const QRectF r = toRect(marker.pos);
    const QColor color = toQColor(marker.color);

    if (!marker.image.empty()) {
        const QImage img = m_images.value(resolve(marker.image.c_str(), marker.baseurl));
        if (!img.isNull()) {
            s.p->drawImage(r, img);
            return;
        }
    }

    switch (marker.marker_type) {
    case litehtml::list_style_type_none:
        break;
    case litehtml::list_style_type_circle:
        s.p->setPen(color);
        s.p->drawEllipse(r);
        break;
    case litehtml::list_style_type_disc:
        s.p->setPen(Qt::NoPen);
        s.p->setBrush(color);
        s.p->drawEllipse(r);
        break;
    case litehtml::list_style_type_square:
        s.p->fillRect(r, color);
        break;
    default: // numbered; extend for roman and alphabetic styles
        if (const auto *f = reinterpret_cast<Font *>(marker.font)) {
            const QString n = QString::number(marker.index) + u'.';
            s.p->setFont(f->font);
            s.p->setPen(color);
            s.p->drawText(QPointF(r.right() - f->metrics.horizontalAdvance(n),
                                  r.top() + f->metrics.ascent()), n);
        }
    }
}

void QPainterContainer::draw_image(litehtml::uint_ptr hdc,
                                   const litehtml::background_layer &layer,
                                   const std::string &url, const std::string &base_url)
{
    const QImage img = m_images.value(resolve(url.c_str(), base_url.c_str()));
    if (img.isNull())
        return;

    PainterScope s(*this, hdc);
    s.p->setClipPath(roundedPath(toRect(layer.border_box), layer.border_radius),
                     Qt::IntersectClip);
    s.p->setClipRect(toRect(layer.clip_box), Qt::IntersectClip);
    s.p->setRenderHint(QPainter::SmoothPixmapTransform);
    forEachTile(layer, [&](const QRectF &tile) { s.p->drawImage(tile, img); });
}

// Shared by the three gradient types.
void QPainterContainer::fillLayer(litehtml::uint_ptr hdc,
                                  const litehtml::background_layer &layer,
                                  const QBrush &brush)
{
    PainterScope s(*this, hdc);
    s.p->setClipPath(roundedPath(toRect(layer.border_box), layer.border_radius),
                     Qt::IntersectClip);
    s.p->setClipRect(toRect(layer.clip_box), Qt::IntersectClip);

    const QRectF origin = toRect(layer.origin_box);
    forEachTile(layer, [&](const QRectF &tile) {
        s.p->save();
        s.p->translate(tile.topLeft() - origin.topLeft());
        s.p->fillRect(origin, brush);
        s.p->restore();
    });
}

void QPainterContainer::draw_solid_fill(litehtml::uint_ptr hdc,
                                        const litehtml::background_layer &layer,
                                        const litehtml::web_color &color)
{
    if (!color.alpha)
        return;
    PainterScope s(*this, hdc);
    s.p->setClipPath(roundedPath(toRect(layer.border_box), layer.border_radius),
                     Qt::IntersectClip);
    s.p->fillRect(toRect(layer.clip_box), toQColor(color));
}

void QPainterContainer::draw_linear_gradient(
    litehtml::uint_ptr hdc, const litehtml::background_layer &layer,
    const litehtml::background_layer::linear_gradient &gradient)
{
    QLinearGradient g(gradient.start.x, gradient.start.y, gradient.end.x, gradient.end.y);
    addStops(g, gradient);
    fillLayer(hdc, layer, g);
}

void QPainterContainer::draw_radial_gradient(
    litehtml::uint_ptr hdc, const litehtml::background_layer &layer,
    const litehtml::background_layer::radial_gradient &gradient)
{
    if (gradient.radius.x <= 0 || gradient.radius.y <= 0)
        return;
    const QPointF center(gradient.position.x, gradient.position.y);
    QRadialGradient g(center, gradient.radius.x);
    addStops(g, gradient);

    // Squash the circle into an ellipse around its center.
    QTransform t;
    t.translate(center.x(), center.y());
    t.scale(1, gradient.radius.y / gradient.radius.x);
    t.translate(-center.x(), -center.y());
    QBrush brush(g);
    brush.setTransform(t);
    fillLayer(hdc, layer, brush);
}

void QPainterContainer::draw_conic_gradient(
    litehtml::uint_ptr hdc, const litehtml::background_layer &layer,
    const litehtml::background_layer::conic_gradient &gradient)
{
    // CSS starts at the top and goes clockwise; Qt starts at 3 o'clock, anticlockwise.
    QConicalGradient g(QPointF(gradient.position.x, gradient.position.y),
                       90 - gradient.angle);
    addStops(g, gradient, true);
    fillLayer(hdc, layer, g);
}

void QPainterContainer::draw_borders(litehtml::uint_ptr hdc, const litehtml::borders &b,
                                     const litehtml::position &draw_pos, bool)
{
    const QRectF o = toRect(draw_pos);
    const QRectF i = o.adjusted(b.left.width, b.top.width, -b.right.width, -b.bottom.width);

    litehtml::border_radiuses inner = b.radius;
    inner.top_left_x = qMax(0.0f, inner.top_left_x - b.left.width);
    inner.top_left_y = qMax(0.0f, inner.top_left_y - b.top.width);
    inner.top_right_x = qMax(0.0f, inner.top_right_x - b.right.width);
    inner.top_right_y = qMax(0.0f, inner.top_right_y - b.top.width);
    inner.bottom_right_x = qMax(0.0f, inner.bottom_right_x - b.right.width);
    inner.bottom_right_y = qMax(0.0f, inner.bottom_right_y - b.bottom.width);
    inner.bottom_left_x = qMax(0.0f, inner.bottom_left_x - b.left.width);
    inner.bottom_left_y = qMax(0.0f, inner.bottom_left_y - b.bottom.width);

    PainterScope s(*this, hdc);
    s.p->setClipPath(roundedPath(o, b.radius).subtracted(roundedPath(i, inner)),
                     Qt::IntersectClip);
    s.p->setPen(Qt::NoPen);

    // One trapezoid per side gives mitred corners. All styles are drawn solid.
    auto side = [&](const litehtml::border &e, const QPolygonF &poly) {
        if (e.width <= 0 || e.style == litehtml::border_style_none
            || e.style == litehtml::border_style_hidden)
            return;
        s.p->setBrush(toQColor(e.color));
        s.p->drawPolygon(poly);
    };
    side(b.top, {o.topLeft(), o.topRight(), i.topRight(), i.topLeft()});
    side(b.right, {o.topRight(), o.bottomRight(), i.bottomRight(), i.topRight()});
    side(b.bottom, {o.bottomRight(), o.bottomLeft(), i.bottomLeft(), i.bottomRight()});
    side(b.left, {o.bottomLeft(), o.topLeft(), i.topLeft(), i.bottomLeft()});
}

// litehtml gives no hdc here, so keep a stack and apply it in PainterScope.
void QPainterContainer::set_clip(const litehtml::position &pos,
                                 const litehtml::border_radiuses &radius)
{
    m_clips.push_back(roundedPath(toRect(pos), radius));
}

void QPainterContainer::del_clip()
{
    if (!m_clips.empty())
        m_clips.pop_back();
}

// ---- resources ----

QUrl QPainterContainer::resolve(const char *src, const char *baseurl) const
{
    QUrl base = m_baseUrl;
    if (baseurl && *baseurl)
        base = base.resolved(QUrl(QString::fromUtf8(baseurl)));
    return base.resolved(QUrl(QString::fromUtf8(src)));
}

void QPainterContainer::load_image(const char *src, const char *baseurl, bool)
{
    const QUrl url = resolve(src, baseurl);
    if (m_images.contains(url))
        return; // already loaded or requested

    QImage image;
    if (onLoadImage)
        image = onLoadImage(url);
    if (image.isNull())
        image.load(localPath(url));
    m_images.insert(url, image); // a null image until setImage() is called
}

void QPainterContainer::get_image_size(const char *src, const char *baseurl,
                                       litehtml::size &sz)
{
    const QImage img = m_images.value(resolve(src, baseurl));
    sz.width = img.width();
    sz.height = img.height();
}

void QPainterContainer::import_css(litehtml::string &text, const litehtml::string &url,
                                   litehtml::string &baseurl)
{
    const QUrl full = resolve(url.c_str(), baseurl.c_str());
    QFile file(localPath(full));
    if (file.open(QIODevice::ReadOnly)) {
        text = file.readAll().toStdString();
        baseurl = full.toString().toStdString();
    }
}

// ---- document and environment ----

void QPainterContainer::set_caption(const char *caption)
{
    if (onTitleChanged)
        onTitleChanged(QString::fromUtf8(caption));
}

void QPainterContainer::set_base_url(const char *base_url)
{
    if (base_url && *base_url)
        m_baseUrl = m_baseUrl.resolved(QUrl(QString::fromUtf8(base_url)));
}

void QPainterContainer::on_anchor_click(const char *url, const litehtml::element::ptr &)
{
    if (onLinkClicked)
        onLinkClicked(resolve(url, nullptr));
}

void QPainterContainer::set_cursor(const char *cursor)
{
    if (onCursorChanged)
        onCursorChanged(qstrcmp(cursor, "pointer") == 0 ? Qt::PointingHandCursor
                                                        : Qt::ArrowCursor);
}

void QPainterContainer::get_viewport(litehtml::position &viewport) const
{
    viewport = litehtml::position(0, 0, m_viewport.width(), m_viewport.height());
}

void QPainterContainer::get_media_features(litehtml::media_features &media) const
{
    media.type = litehtml::media_type_screen;
    media.width = media.device_width = m_viewport.width();
    media.height = media.device_height = m_viewport.height();
    media.color = 8;
    media.color_index = 0;
    media.monochrome = 0;
    media.resolution = 96;
}

void QPainterContainer::get_language(litehtml::string &language,
                                     litehtml::string &culture) const
{
    const QString name = QLocale().name(); // e.g. en_GB
    language = name.section(u'_', 0, 0).toStdString();
    culture = name.section(u'_', 1, 1).toStdString();
}
