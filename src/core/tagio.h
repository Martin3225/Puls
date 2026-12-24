#pragma once

#include "track.h"

#include <QByteArray>

#include <optional>

namespace Puls
{

// Fields that are set get written, the others stay as they are.
struct TagChanges
{
    std::optional<QString> title;
    std::optional<QString> artist;
    std::optional<QString> album;
    std::optional<QString> albumArtist;
    std::optional<QString> genre;
    std::optional<QString> year;
    std::optional<QString> trackNumber;
    std::optional<QString> comment;
    std::optional<QString> description;
    std::optional<QByteArray> cover; // JPEG or PNG, empty removes the picture
};

// Fills in the tag and audio fields of the track. False if the file is not readable audio.
bool readTags(const QString &file, Track &track);
QString readComment(const QString &file);
QByteArray readCover(const QString &file);

// Changes tags without touching the modification time. The work is done on a hidden copy
// which then replaces the original in one step, so neither a crash nor a full disk can damage
// the song, and a player that has the file open is not disturbed.
// Returns an empty string on success, otherwise what went wrong.
QString writeTags(const QString &file, const TagChanges &changes);

} // namespace Puls
