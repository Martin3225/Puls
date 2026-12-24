#pragma once

#include <QByteArray>
#include <QNetworkAccessManager>
#include <QObject>
#include <QUrl>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <optional>

namespace Puls
{

// What the metadata editor works with: the tags of one song as they are in its file and the
// picture that is going to be saved.
class TagForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(double track READ track WRITE setTrack NOTIFY trackChanged)
    Q_PROPERTY(QVariantMap fields READ fields NOTIFY trackChanged)
    Q_PROPERTY(QString cover READ cover NOTIFY coverChanged)
    Q_PROPERTY(bool busy READ isBusy NOTIFY busyChanged)

public:
    explicit TagForm(QObject *parent = nullptr);

    double track() const { return static_cast<double>(m_track); }
    void setTrack(double track);
    QVariantMap fields() const { return m_fields; }
    QString cover() const { return m_coverUrl; }
    bool isBusy() const { return m_busy; }

    Q_INVOKABLE void chooseCover(const QUrl &file);
    Q_INVOKABLE void pasteCover();
    Q_INVOKABLE void fetchCover(const QString &link);
    Q_INVOKABLE void removeCover();
    // Writes only what differs from the file.
    Q_INVOKABLE void save(const QVariantMap &fields);

signals:
    void trackChanged();
    void coverChanged();
    void busyChanged();
    void saved();
    void failed(const QString &message);

private:
    void setBusy(bool busy);
    bool useCover(const QByteArray &data);

    qint64 m_track = 0;
    QVariantMap m_fields;
    QString m_coverUrl;
    std::optional<QByteArray> m_newCover;
    bool m_busy = false;
    QNetworkAccessManager m_network;
};

} // namespace Puls
