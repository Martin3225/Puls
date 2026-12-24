#pragma once

#include <QByteArray>
#include <QImage>
#include <QStringList>

#include <functional>

class QNetworkAccessManager;
class QObject;

// Pictures of videos, always whole and only without the black bars that are no part of them.
namespace Puls::Previews
{

// Where YouTube keeps the picture of a video, the best one first.
QStringList youtube(const QString &videoId);

// Tries the addresses one after another. Gives a JPEG or PNG, or nothing if none of them works.
void load(QNetworkAccessManager &network, const QStringList &links, QObject *context, std::function<void(const QByteArray &)> done);

QByteArray toJpeg(const QImage &image);
QImage withoutBars(const QImage &image);

} // namespace Puls::Previews
