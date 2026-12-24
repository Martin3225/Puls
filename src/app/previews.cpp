#include "previews.h"

#include <QBuffer>
#include <QImageReader>
#include <QNetworkAccessManager>
#include <QNetworkReply>

#include <algorithm>
#include <cmath>

namespace Puls::Previews
{

QStringList youtube(const QString &videoId)
{
    const QString host = qEnvironmentVariable("PULS_PREVIEWS", QStringLiteral("https://i.ytimg.com/vi")); // the tests have their own
    QStringList links;
    for (const char *name : {"maxresdefault", "hq720", "sddefault", "hqdefault"}) {
        links.append(host + u'/' + videoId + u'/' + QLatin1StringView(name) + QStringLiteral(".jpg"));
    }
    return links;
}

QByteArray toJpeg(const QImage &image)
{
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.convertToFormat(QImage::Format_RGB32).save(&buffer, "JPG", 93);
    return data;
}

// YouTube's 4:3 previews are the wide picture between two black bars. A video that really is 4:3 has
// no bars and stays as it is.
QImage withoutBars(const QImage &image)
{
    const int bar = (image.height() - image.width() * 9 / 16) / 2;
    if (std::abs(image.width() * 3 - image.height() * 4) > 8 || bar < 8) {
        return image;
    }
    for (int y = 0; y < bar - 3; ++y) {
        for (const int row : {y, image.height() - 1 - y}) {
            for (int x = 0; x < image.width(); x += 7) {
                const QRgb pixel = image.pixel(x, row);
                if (std::max({qRed(pixel), qGreen(pixel), qBlue(pixel)}) > 28) {
                    return image;
                }
            }
        }
    }
    return image.copy(0, bar, image.width(), image.height() - 2 * bar);
}

void load(QNetworkAccessManager &network, const QStringList &links, QObject *context, std::function<void(const QByteArray &)> done)
{
    if (links.isEmpty()) {
        done({});
        return;
    }
    QNetworkRequest request{QUrl(links.constFirst())};
    request.setTransferTimeout(15000);
    QNetworkReply *reply = network.get(request);
    QObject::connect(reply, &QNetworkReply::finished, context, [&network, reply, links, context, done = std::move(done)] {
        reply->deleteLater();
        QByteArray data = reply->readAll();
        QBuffer buffer(&data);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer);
        const QByteArray format = reader.format();
        const QImage image = reader.read();
        if (reply->error() != QNetworkReply::NoError || image.isNull()) {
            load(network, links.mid(1), context, done);
            return;
        }
        const QImage whole = withoutBars(image);
        // Tags hold JPEG and PNG. What is one of them already keeps its quality.
        const bool keep = whole.size() == image.size() && (format == "jpeg" || format == "png");
        buffer.close();
        done(keep ? data : toJpeg(whole));
    });
}

} // namespace Puls::Previews
