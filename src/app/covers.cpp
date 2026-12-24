#include "covers.h"

#include "core/library.h"
#include "core/player.h"
#include "core/tagio.h"
#include "core/trackmodel.h"
#include "previews.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QSaveFile>
#include <QtConcurrentRun>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace Puls
{
namespace
{

QImage decode(const QByteArray &data)
{
    QBuffer buffer;
    buffer.setData(data);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    reader.setAutoTransform(true);
    return Previews::withoutBars(reader.read());
}

// Three passes of a box filter come close to a Gaussian blur.
void blur(QImage &image, int radius)
{
    const auto pass = [radius](auto get, auto set, int length) {
        std::array<int, 3> sum{};
        const auto at = [&get, length](int i) { return get(std::clamp(i, 0, length - 1)); };
        for (int i = -radius; i <= radius; ++i) {
            const QRgb pixel = at(i);
            sum[0] += qRed(pixel);
            sum[1] += qGreen(pixel);
            sum[2] += qBlue(pixel);
        }
        std::vector<QRgb> out(length);
        const int count = 2 * radius + 1;
        for (int i = 0; i < length; ++i) {
            out[i] = qRgb(sum[0] / count, sum[1] / count, sum[2] / count);
            const QRgb in = at(i + radius + 1);
            const QRgb gone = at(i - radius);
            sum[0] += qRed(in) - qRed(gone);
            sum[1] += qGreen(in) - qGreen(gone);
            sum[2] += qBlue(in) - qBlue(gone);
        }
        for (int i = 0; i < length; ++i) {
            set(i, out[i]);
        }
    };
    image.convertTo(QImage::Format_RGB32);
    for (int round = 0; round < 3; ++round) {
        for (int y = 0; y < image.height(); ++y) {
            auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
            pass([line](int i) { return line[i]; }, [line](int i, QRgb value) { line[i] = value; }, image.width());
        }
        const auto stride = image.bytesPerLine() / 4;
        auto *bits = reinterpret_cast<QRgb *>(image.bits());
        for (int x = 0; x < image.width(); ++x) {
            pass([bits, stride, x](int i) { return bits[i * stride + x]; },
                 [bits, stride, x](int i, QRgb value) { bits[i * stride + x] = value; }, image.height());
        }
    }
}

// Songs without a picture get a gradient of their own.
QImage gradientFor(qint64 track, const QSize &size)
{
    const int hue = static_cast<int>(qHash(track, 77) % 360);
    QImage image(size, QImage::Format_RGB32);
    QPainter painter(&image);
    QLinearGradient gradient(0, 0, size.width(), size.height());
    gradient.setColorAt(0.0, QColor::fromHsl(hue, 120, 120));
    gradient.setColorAt(1.0, QColor::fromHsl((hue + 50) % 360, 110, 70));
    painter.fillRect(image.rect(), gradient);
    return image;
}

} // namespace

CoverStore::CoverStore(const QString &folder)
    : m_folder(folder)
{
    QDir().mkpath(m_folder);
}

void CoverStore::setFiles(const QHash<qint64, QString> &files)
{
    const QMutexLocker lock(&m_mutex);
    m_files = files;
}

void CoverStore::setFile(qint64 track, const QString &file)
{
    const QMutexLocker lock(&m_mutex);
    m_files.insert(track, file);
}

QString CoverStore::fileOf(qint64 track)
{
    const QMutexLocker lock(&m_mutex);
    return m_files.value(track);
}

QImage CoverStore::picture(qint64 track)
{
    const QString file = fileOf(track);
    return file.isEmpty() ? QImage() : decode(readCover(file));
}

QString CoverStore::cached(qint64 track, const QString &version) const
{
    return QStringLiteral("%1/%2-%3.jpg").arg(m_folder).arg(track).arg(version);
}

QImage CoverStore::thumbnail(qint64 track, const QString &version)
{
    const QString key = QStringLiteral("%1/%2").arg(track).arg(version);
    {
        const QMutexLocker lock(&m_mutex);
        if (const QImage *image = m_memory.object(key)) {
            return *image;
        }
    }
    const QString file = cached(track, version);
    QImage image(file);
    if (image.isNull()) {
        image = picture(track);
        if (image.isNull()) {
            return {};
        }
        if (image.width() > kThumbnail.width() || image.height() > kThumbnail.height()) {
            image = image.scaled(kThumbnail, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        image.convertTo(QImage::Format_RGB32);
        const QDir folder(m_folder);
        for (const QString &old : folder.entryList({QStringLiteral("%1-*.jpg").arg(track)}, QDir::Files)) {
            QFile::remove(folder.filePath(old));
        }
        QSaveFile output(file);
        if (output.open(QIODevice::WriteOnly) && image.save(&output, "JPG", 90)) {
            output.commit();
        }
    }
    const QMutexLocker lock(&m_mutex);
    m_memory.insert(key, new QImage(image), std::max<qsizetype>(1, image.sizeInBytes() / 1024));
    return image;
}

QString CoverStore::thumbnailFile(qint64 track, const QString &version)
{
    return thumbnail(track, version).isNull() ? QString() : cached(track, version);
}

QImage CoverStore::tile(qint64 track, const QString &version, const QSize &size, int radius)
{
    const QImage cover = thumbnail(track, version);
    if (cover.isNull() || size.isEmpty()) {
        return {};
    }
    QImage result(size, QImage::Format_ARGB32_Premultiplied);
    result.fill(Qt::transparent);
    QPainter painter(&result);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);

    const QSize fitted = cover.size().scaled(size, Qt::KeepAspectRatio);
    const bool fills = std::abs(fitted.width() - size.width()) <= size.width() / 40
        && std::abs(fitted.height() - size.height()) <= size.height() / 40;
    QImage content;
    if (fills) {
        content = cover.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    } else {
        QImage back = cover.scaled(40, 24, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        blur(back, 3);
        content = back.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        QPainter inner(&content);
        inner.fillRect(content.rect(), QColor(0, 0, 0, 60));
        inner.drawImage(QPoint((size.width() - fitted.width()) / 2, (size.height() - fitted.height()) / 2),
                        cover.scaled(fitted, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    }
    painter.setBrush(content);
    painter.drawRoundedRect(result.rect(), radius, radius);
    return result;
}

QImage CoverStore::rounded(qint64 track, const QSize &box, double radius)
{
    const QImage cover = picture(track);
    if (cover.isNull() || box.isEmpty()) {
        return {};
    }
    const QSize size = cover.size().scaled(box, Qt::KeepAspectRatio);
    QImage result(size, QImage::Format_ARGB32_Premultiplied);
    result.fill(Qt::transparent);
    QPainter painter(&result);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(cover.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    painter.drawRoundedRect(result.rect(), radius * box.width(), radius * box.width());
    return result;
}

QImage CoverStore::backdrop(qint64 track, const QString &version)
{
    const QImage cover = thumbnail(track, version);
    QImage image = cover.isNull() ? gradientFor(track, {64, 36})
                                  : cover.scaled(64, 36, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    blur(image, 5);
    return image;
}

QColor CoverStore::accent(qint64 track, const QString &version)
{
    const QImage cover = thumbnail(track, version);
    const QImage image = (cover.isNull() ? gradientFor(track, {64, 36})
                                         : cover.scaled(64, 36, Qt::IgnoreAspectRatio, Qt::SmoothTransformation))
                             .convertToFormat(QImage::Format_RGB32);
    // The most colourful hue wins, not the most frequent one.
    constexpr int kBins = 36;
    std::array<double, kBins> weights{};
    std::array<double, kBins> saturations{};
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            float h = 0.0F;
            float s = 0.0F;
            float v = 0.0F;
            image.pixelColor(x, y).getHsvF(&h, &s, &v);
            if (h < 0.0F) {
                continue;
            }
            const double weight = std::pow(s, 1.5) * v;
            const int bin = std::min(kBins - 1, static_cast<int>(h * kBins));
            weights[bin] += weight;
            saturations[bin] += weight * s;
        }
    }
    const auto around = [](const std::array<double, kBins> &values, int bin) {
        return values[bin] + 0.6 * (values[(bin + 1) % kBins] + values[(bin + kBins - 1) % kBins]);
    };
    int best = 0;
    for (int bin = 1; bin < kBins; ++bin) {
        if (around(weights, bin) > around(weights, best)) {
            best = bin;
        }
    }
    if (around(weights, best) < 0.012 * image.width() * image.height()) {
        return QColor::fromHsvF(0.6F, 0.12F, 0.8F); // a black and white picture
    }
    const double saturation = saturations[best] / std::max(weights[best], 1e-6);
    return QColor::fromHsvF(static_cast<float>((best + 0.5) / kBins), static_cast<float>(std::clamp(saturation, 0.3, 0.85)), 0.9F);
}

// --- image provider -------------------------------------------------------------------------

namespace
{

class CoverResponse : public QQuickImageResponse, public QRunnable
{
public:
    CoverResponse(CoverStore &store, const QString &id, const QSize &size)
        : m_store(store)
        , m_parts(id.split(u'/'))
        , m_size(size)
    {
        setAutoDelete(false);
    }

    void run() override
    {
        if (!m_cancelled.load() && m_parts.size() >= 3) {
            const qint64 track = m_parts[0].toLongLong();
            const QString &version = m_parts[1];
            const QString &kind = m_parts[2];
            if (kind == u"tile") {
                m_image = m_store.tile(track, version, m_size, m_parts.value(3).toInt());
            } else if (kind == u"blur") {
                m_image = m_store.backdrop(track, version);
            } else if (kind == u"round") {
                const QString box = m_parts.value(4);
                m_image = m_store.rounded(track, {box.section(u'x', 0, 0).toInt(), box.section(u'x', 1, 1).toInt()},
                                          m_parts.value(3).toDouble() / 1000.0);
            }
        }
        // Not from this thread: whoever hears it deletes the picture, while the signal would still be on its way.
        QMetaObject::invokeMethod(this, &QQuickImageResponse::finished, Qt::QueuedConnection);
    }

    void cancel() override { m_cancelled.store(true); }
    QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    QString errorString() const override { return m_image.isNull() ? QStringLiteral("no cover") : QString(); }

private:
    CoverStore &m_store;
    QStringList m_parts;
    QSize m_size;
    QImage m_image;
    std::atomic<bool> m_cancelled{false};
};

} // namespace

CoverProvider::CoverProvider(CoverStore &store)
    : m_store(store)
{
    m_pool.setMaxThreadCount(std::clamp(QThread::idealThreadCount() / 2, 1, 6));
}

CoverProvider::~CoverProvider()
{
    m_pool.clear();
    m_pool.waitForDone();
}

QQuickImageResponse *CoverProvider::requestImageResponse(const QString &id, const QSize &requestedSize)
{
    auto *response = new CoverResponse(m_store, id, requestedSize);
    m_pool.start(response);
    return response;
}

// --- artwork of the current song ------------------------------------------------------------

Artwork::Artwork(CoverStore &store, const Library &library, const Player &player, QObject *parent)
    : QObject(parent)
    , m_store(store)
    , m_library(library)
    , m_player(player)
    , m_backdrop(QStringLiteral("image://cover/0/none/blur"))
    , m_accent(QColor::fromHsvF(0.58F, 0.6F, 0.9F))
{
    connect(&player, &Player::trackChanged, this, &Artwork::update);
}

void Artwork::update()
{
    const Track *track = m_library.track(m_player.trackId());
    if (!track) {
        return; // keep the colours of the last song
    }
    const QString cover = coverUrl(*track);
    const QString version = cover.isEmpty() ? QStringLiteral("none") : cover.section(u'/', -1);
    const QString backdrop = QStringLiteral("image://cover/%1/%2/blur").arg(track->id).arg(version);
    if (cover == m_cover && backdrop == m_backdrop) {
        return;
    }
    m_cover = cover;
    m_backdrop = backdrop;
    emit changed();
    QtConcurrent::run([store = &m_store, id = track->id, version] { return store->accent(id, version); })
        .then(this, [this, backdrop](const QColor &accent) {
            if (backdrop == m_backdrop && accent != m_accent) {
                m_accent = accent;
                emit accentChanged();
            }
        });
}

} // namespace Puls
