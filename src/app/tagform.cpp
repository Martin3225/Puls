#include "tagform.h"

#include "core/moods.h"
#include "core/tagio.h"
#include "core/trackmodel.h"
#include "previews.h"
#include "services.h"

#include <QBuffer>
#include <QClipboard>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QMimeData>

namespace Puls
{
TagForm::TagForm(QObject *parent)
    : QObject(parent)
{
}

void TagForm::setBusy(bool busy)
{
    if (m_busy != busy) {
        m_busy = busy;
        emit busyChanged();
    }
}

void TagForm::setTrack(double track)
{
    m_track = static_cast<qint64>(track);
    m_fields.clear();
    m_newCover.reset();
    m_coverUrl.clear();
    if (const Track *found = services().library.track(m_track)) {
        QStringList moods;
        for (const QString &mood : found->moods) {
            moods.append(Moods::shown(mood));
        }
        m_fields = {
            {"title", found->title},
            {"artist", found->artist},
            {"album", found->album},
            {"albumArtist", found->albumArtist},
            {"genre", found->genre},
            {"year", found->year ? QString::number(found->year) : QString()},
            {"trackNumber", found->trackNumber ? QString::number(found->trackNumber) : QString()},
            {"comment", readComment(services().library.absolutePath(*found))},
            {"moods", moods.join(QStringLiteral(", "))},
            {"file", found->path},
        };
        const QString cover = coverUrl(*found);
        m_coverUrl = cover.isEmpty() ? QString() : cover + QStringLiteral("/round/24/560x560");
    }
    emit trackChanged();
    emit coverChanged();
}

// --- cover ----------------------------------------------------------------------------------

bool TagForm::useCover(const QByteArray &data)
{
    QBuffer buffer;
    buffer.setData(data);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    const QByteArray format = reader.format();
    const QImage image = reader.read();
    if (image.isNull()) {
        emit failed(tr("This is not a picture I can read."));
        return false;
    }
    // Tags can hold JPEG and PNG; everything else is converted.
    m_newCover = format == "jpeg" || format == "png" ? data : Previews::toJpeg(image);
    m_coverUrl = QStringLiteral("data:image/%1;base64,").arg(format == "png" ? QStringLiteral("png") : QStringLiteral("jpeg"))
        + QString::fromLatin1(m_newCover->toBase64());
    emit coverChanged();
    return true;
}

void TagForm::chooseCover(const QUrl &file)
{
    QFile input(file.toLocalFile());
    if (!input.open(QIODevice::ReadOnly) || input.size() > 40 * 1024 * 1024) {
        emit failed(tr("The picture cannot be opened."));
        return;
    }
    useCover(input.readAll());
}

void TagForm::pasteCover()
{
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    if (mime && mime->hasUrls() && mime->urls().constFirst().isLocalFile()) {
        chooseCover(mime->urls().constFirst());
    } else if (mime && mime->hasImage()) {
        useCover(Previews::toJpeg(qvariant_cast<QImage>(mime->imageData())));
    } else {
        emit failed(tr("There is no picture in the clipboard."));
    }
}

void TagForm::fetchCover(const QString &link)
{
    QString id = youtubeIdIn(link);
    if (const Track *found = services().library.track(m_track); id.isEmpty() && found) {
        id = found->youtubeId; // the link may be in another field
    }
    if (id.isEmpty()) {
        emit failed(tr("The song has no link to YouTube."));
        return;
    }
    setBusy(true);
    Previews::load(m_network, Previews::youtube(id), this, [this](const QByteArray &picture) {
        setBusy(false);
        if (picture.isEmpty()) {
            emit failed(tr("The thumbnail could not be downloaded."));
        } else {
            useCover(picture);
        }
    });
}

void TagForm::removeCover()
{
    m_newCover = QByteArray();
    m_coverUrl.clear();
    emit coverChanged();
}

// --- saving ---------------------------------------------------------------------------------

void TagForm::save(const QVariantMap &fields)
{
    const Track *found = services().library.track(m_track);
    if (!found || m_busy) {
        return;
    }
    TagChanges changes;
    bool any = false;
    const auto changed = [&](const char *name) -> std::optional<QString> {
        const QString key = QString::fromLatin1(name);
        const QString value = fields.value(key).toString().trimmed();
        if (!fields.contains(key) || value == m_fields.value(key).toString()) {
            return std::nullopt;
        }
        any = true;
        return value;
    };
    if (const auto moods = changed("moods")) {
        QStringList list;
        for (const QString &mood : moods->split(u',', Qt::SkipEmptyParts)) {
            if (const QString clean = mood.trimmed(); !clean.isEmpty()) {
                list.append(clean);
            }
        }
        services().library.setMoods(m_track, list);
        any = false; // moods live in the player's own database, not in the file
    }
    changes.title = changed("title");
    changes.artist = changed("artist");
    changes.album = changed("album");
    changes.albumArtist = changed("albumArtist");
    changes.genre = changed("genre");
    changes.year = changed("year");
    changes.trackNumber = changed("trackNumber");
    changes.comment = changed("comment");
    if (m_newCover) {
        changes.cover = m_newCover;
        any = true;
    }
    if (!any) {
        emit saved();
        return;
    }
    setBusy(true);
    services().library.editTags(m_track, changes).then(this, [this](const QString &error) {
        setBusy(false);
        if (error.isEmpty()) {
            emit saved();
        } else {
            emit failed(error);
        }
    });
}

} // namespace Puls
