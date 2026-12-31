#pragma once
// Targets litehtml v0.10 and Qt 6.12.1.
#include <litehtml.h>

#include <QBrush>
#include <QColor>
#include <QHash>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QSize>
#include <QUrl>
#include <functional>
#include <vector>

// Pass a QPainter* as the hdc:
//   doc->draw(reinterpret_cast<litehtml::uint_ptr>(&painter), 0, -scrollY, &clip);
class QPainterContainer : public litehtml::document_container
{
public:
    std::function<void(const QUrl &)> onLinkClicked;
    std::function<void(Qt::CursorShape)> onCursorChanged;
    std::function<void(const QString &)> onTitleChanged;

    // Return the image for a URL. Return a null QImage to fall back to
    // loading a local file or qrc resource.
    std::function<QImage(const QUrl &)> onLoadImage;

    // Supply an image later, e.g. when a download finishes. Then call
    // render() on the document and update() on the widget.
    void setImage(const QUrl &url, const QImage &image) { m_images.insert(url, image); }

    void setViewportSize(const QSize &s) { m_viewport = s; }
    void setBaseUrl(const QUrl &u) { m_baseUrl = u; }

    // fonts and text
    litehtml::uint_ptr create_font(const litehtml::font_description &descr,
                                   const litehtml::document *doc,
                                   litehtml::font_metrics *fm) override;
    void delete_font(litehtml::uint_ptr hFont) override;
    litehtml::pixel_t text_width(const char *text, litehtml::uint_ptr hFont) override;
    void draw_text(litehtml::uint_ptr hdc, const char *text, litehtml::uint_ptr hFont,
                   litehtml::web_color color, const litehtml::position &pos) override;
    litehtml::pixel_t pt_to_px(float pt) const override;
    litehtml::pixel_t get_default_font_size() const override;
    const char *get_default_font_name() const override;
    void transform_text(litehtml::string &text, litehtml::text_transform tt) override;

    // painting
    void draw_list_marker(litehtml::uint_ptr hdc, const litehtml::list_marker &marker) override;
    void draw_image(litehtml::uint_ptr hdc, const litehtml::background_layer &layer,
                    const std::string &url, const std::string &base_url) override;
    void draw_solid_fill(litehtml::uint_ptr hdc, const litehtml::background_layer &layer,
                         const litehtml::web_color &color) override;
    void draw_linear_gradient(
        litehtml::uint_ptr hdc, const litehtml::background_layer &layer,
        const litehtml::background_layer::linear_gradient &gradient) override;
    void draw_radial_gradient(
        litehtml::uint_ptr hdc, const litehtml::background_layer &layer,
        const litehtml::background_layer::radial_gradient &gradient) override;
    void draw_conic_gradient(
        litehtml::uint_ptr hdc, const litehtml::background_layer &layer,
        const litehtml::background_layer::conic_gradient &gradient) override;
    void draw_borders(litehtml::uint_ptr hdc, const litehtml::borders &borders,
                      const litehtml::position &draw_pos, bool root) override;
    void set_clip(const litehtml::position &pos,
                  const litehtml::border_radiuses &radius) override;
    void del_clip() override;

    // resources
    void load_image(const char *src, const char *baseurl, bool redraw_on_ready) override;
    void get_image_size(const char *src, const char *baseurl, litehtml::size &sz) override;
    void import_css(litehtml::string &text, const litehtml::string &url,
                    litehtml::string &baseurl) override;

    // document and environment
    void set_caption(const char *caption) override;
    void set_base_url(const char *base_url) override;
    void link(const std::shared_ptr<litehtml::document> &,
              const litehtml::element::ptr &) override {}
    void on_anchor_click(const char *url, const litehtml::element::ptr &el) override;
    void on_mouse_event(const litehtml::element::ptr &, litehtml::mouse_event) override {}
    void set_cursor(const char *cursor) override;
    void get_viewport(litehtml::position &viewport) const override;
    litehtml::element::ptr create_element(const char *, const litehtml::string_map &,
                                          const std::shared_ptr<litehtml::document> &) override
    { return nullptr; }
    void get_media_features(litehtml::media_features &media) const override;
    void get_language(litehtml::string &language, litehtml::string &culture) const override;

private:
    class PainterScope; // save/restore plus the active clips

    void fillLayer(litehtml::uint_ptr hdc, const litehtml::background_layer &layer,
                   const QBrush &brush);

    QUrl resolve(const char *src, const char *baseurl) const;

    QHash<QUrl, QImage> m_images;
    std::vector<QPainterPath> m_clips;
    QUrl m_baseUrl;
    QSize m_viewport{800, 600};
    QByteArray m_defaultFamily{"sans-serif"};
};
