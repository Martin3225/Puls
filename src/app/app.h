#pragma once

#include "coverage.h"
#include "inhibition.h"

#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <memory>

class QJSEngine;
class QQmlEngine;
class KWindowShadow;

namespace Puls
{

// The window and small services for the interface.
class App : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Whether anybody can see the window. Everything that moves stops when it is false.
    Q_PROPERTY(bool visible READ isVisible NOTIFY visibleChanged)
    Q_PROPERTY(QString version READ version CONSTANT)
    // Keeps the screen on while somebody watches a video or the full-screen picture.
    Q_PROPERTY(bool screenOn READ isScreenOn WRITE setScreenOn NOTIFY screenOnChanged)

public:
    explicit App(QObject *parent);
    ~App() override;
    static App *create(QQmlEngine *, QJSEngine *);

    void attach(QQuickWindow *window);
    QQuickWindow *window() const { return m_window; }
    bool isVisible() const { return m_visible; }
    QString version() const { return QStringLiteral(PULS_VERSION); }

    // Shadow around the frameless window, drawn by the compositor.
    Q_INVOKABLE void setShadow(bool enabled, int radius);

    Q_INVOKABLE static QString time(double seconds);
    Q_INVOKABLE static QString longTime(double seconds);
    Q_INVOKABLE static QString date(double msecs);
    Q_INVOKABLE static QString size(double bytes);
    // Czech plural: 1 skladba, 2 skladby, 5 skladeb.
    Q_INVOKABLE static QString plural(int count, const QString &one, const QString &few, const QString &many);
    Q_INVOKABLE static QString songs(int count);

    Q_INVOKABLE QVariantMap details(double track) const;
    Q_INVOKABLE bool copyLink(double track);
    Q_INVOKABLE void openLink(double track);
    Q_INVOKABLE void showInFolder(double track);
    Q_INVOKABLE void openUrl(const QString &url);
    Q_INVOKABLE void copyText(const QString &text);
    Q_INVOKABLE QString clipboardText() const;
    // A free name for a picture in the user's folder for pictures, empty if there is none.
    Q_INVOKABLE static QString pictureFile(const QString &name);
    Q_INVOKABLE void playNext(double track);
    Q_INVOKABLE void enqueue(double track);
    // What has been dropped on the window or given to the program: music plays, links are to be downloaded.
    Q_INVOKABLE void open(const QList<QUrl> &urls);
    Q_INVOKABLE void notify(const QString &text);
    // Ends the program for good. QCoreApplication::quit() would first close the window, and that only
    // hides it when the music is to go on.
    Q_INVOKABLE static void quit();
    Q_INVOKABLE void raise();
    bool isScreenOn() const { return m_screenWanted; }
    void setScreenOn(bool on);

signals:
    void visibleChanged();
    void screenOnChanged();
    void toast(const QString &text);
    void linksOpened(const QString &text);

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void refreshVisible();

    QPointer<QQuickWindow> m_window;
    std::unique_ptr<KWindowShadow> m_shadow;
    std::unique_ptr<Coverage> m_coverage;
    bool m_visible = false;
    bool m_screenWanted = false;
    Inhibition m_screen{Inhibition::Screen, tr("Běží video nebo vizualizace"), this};
};

} // namespace Puls
