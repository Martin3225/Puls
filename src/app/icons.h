#pragma once

#include <QQuickImageProvider>

namespace Puls
{

// image://icon/<name>/<aarrggbb or rrggbb>: line icons drawn at exactly the size asked for.
class IconProvider : public QQuickImageProvider
{
public:
    IconProvider();
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
};

} // namespace Puls
