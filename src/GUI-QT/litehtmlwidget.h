#include "qpaintercontainer.h"

#include <QPaintEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QWidget>
#include <QFrame>
#include <QMouseEvent>
#include <QHash>
#include <QImage>
#include <QUrl>
#include <QDebug>
#include <litehtml.h>

class History { // TODO
public:
 void back() {}
 void forward() {}
 void clear() {}
 bool canGoBack() { return false; }
 bool canGoForward() { return false; }
};
// A window that shows one HTML document.
class LiteHtmlWidget : public QWidget
{
    Q_OBJECT
public:
    explicit LiteHtmlWidget(QObject *parent = nullptr) : m_home(""), base_url("")
    {
        m_container.setViewportSize(QSize(640, 480));
        m_document = litehtml::document::createFromString(m_home, &m_container);
        resize(640, 480);
        m_container.onTitleChanged = [this](const QString &title) { emit titleChanged(title); };
        m_container.onLinkClicked = [this](const QUrl &url)
        {
            QMetaObject::invokeMethod(this, [this, url]
            {
                const QHash<QUrl, std::string>::iterator it = m_pages.find(url);
                if (it == m_pages.end())
                    return;
                const std::string html = *it;
                m_document = litehtml::document::createFromString(html.c_str(), &m_container);
                m_document->render(float(width()));
                update(); // Qt will call paintEvent
            },
            Qt::QueuedConnection);
        };
        m_container.onLoadImage = [](const QUrl &url) -> QImage {
                // we rely on setImage
                return {};
        };
    };

    void setPage(const QUrl &url, const std::string& page) {
        m_pages.insert(url, page);
    }

    void setImage(const QUrl &url, const QImage &image) {
        m_container.setImage(url, image);
    }

    QUrl url() const { return QUrl(m_home); } // TODO make dynamic

    void clear() { } // TODO
    History* history() { return &m_history; } // TODO
    void getObjectCountAndSize(size_t& count, size_t& size)
    {
        count = m_pages.size();
        size = 0;
        for (const auto& page : m_pages)
            size += page.size();
    }
    void clearAll() { m_pages.clear(); }
    bool setDirectoryIndex(const QString& index)
    {
        m_pages[QUrl("index.html")] = index.toStdString(); return true;
    }
    void addObject(const QString& name, const QString& contentType, const std::vector<uint8_t>& data)
    {
        m_pages[QUrl(name)] = std::string(data.begin(), data.end());
    }
protected:
    // Qt calls this when the window changes size: redo the layout.
    void resizeEvent(QResizeEvent *) override
    {
        m_container.setViewportSize(size());
        m_document->media_changed();
        m_document->render(float(width()));
    }

    // Qt calls this when the window needs drawing.
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), Qt::white);

        litehtml::position clip(0, 0,float(width()), float(height()));
        m_document->draw(reinterpret_cast<litehtml::uint_ptr>(&painter),
                         0, 0, &clip);
    }

    void mousePressEvent(QMouseEvent *e) override
    {
        const auto p = e->position();
        litehtml::position::vector boxes;
        m_document->on_lbutton_down(float(p.x()), float(p.y()), float(p.x()), float(p.y()), boxes);
        update();
    }

    void mouseReleaseEvent(QMouseEvent *e) override
    {
        const auto p = e->position();
        litehtml::position::vector boxes;
        m_document->on_lbutton_up(float(p.x()), float(p.y()), float(p.x()), float(p.y()), boxes);
        update();
    }

private:
    // Order matters: the document uses the container, even while being destroyed.
    QPainterContainer m_container;
    litehtml::document::ptr m_document;
    QHash<QUrl, std::string> m_pages;
    const char *m_home;
    std::string base_url;
    History m_history;
public slots:
    void load(const QUrl&) {}
    void stop() {}
    void reload() {}
signals:
    void loadStarted() = 0;
    void loadFinished(bool) = 0;
    void titleChanged(const QString &) = 0;
};