#include "tagio.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>

#include <taglib/audioproperties.h>
#include <taglib/fileref.h>
#include <taglib/id3v2header.h>
#include <taglib/id3v2tag.h>
#include <taglib/mp4file.h>
#include <taglib/mpegfile.h>
#include <taglib/tpropertymap.h>

extern "C" {
#include <libavformat/avformat.h>
}

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/fs.h>
#include <memory>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <vector>

namespace Puls
{
namespace
{

QString fromTag(const TagLib::String &text)
{
    return QString::fromStdString(text.to8Bit(true)).trimmed();
}

TagLib::String toTag(const QString &text)
{
    return TagLib::String(text.toUtf8().constData(), TagLib::String::UTF8);
}

QString property(const TagLib::PropertyMap &properties, const char *key)
{
    const auto found = properties.find(key);
    return found == properties.end() || found->second.isEmpty() ? QString() : fromTag(found->second.front());
}

// The link is normally in the comment, but some downloaders put it elsewhere.
void findLink(const TagLib::FileRef &reference, const TagLib::PropertyMap &properties, Track &track)
{
    const auto consider = [&track](const QString &text) {
        if (track.youtubeId.isEmpty()) {
            track.youtubeId = youtubeIdIn(text);
        }
        if (track.link.isEmpty()) {
            track.link = linkIn(text);
        }
    };
    const QString comment = property(properties, "COMMENT");
    consider(comment);
    if (track.youtubeId.isEmpty() && track.link.isEmpty()) {
        // A description may mention any video, so only a field that is nothing but a link counts.
        const auto considerLone = [&consider](const TagLib::String &value) {
            const QString text = fromTag(value);
            if (text.startsWith(u"http") && !text.contains(u' ') && !text.contains(u'\n')) {
                consider(text);
            }
        };
        for (const auto &[key, values] : properties) {
            for (const TagLib::String &value : values) {
                considerLone(value);
            }
        }
        if (const auto *mp4 = dynamic_cast<TagLib::MP4::File *>(reference.file()); mp4 && mp4->tag()) {
            for (const auto &[key, item] : mp4->tag()->itemMap()) {
                if (item.type() == TagLib::MP4::Item::Type::StringList && !item.toStringList().isEmpty()) {
                    considerLone(item.toStringList().front());
                }
            }
        }
    }
    if (!track.youtubeId.isEmpty()) {
        track.link = youtubeLink(track.youtubeId);
    }
}

struct Text
{
    Q_DECLARE_TR_FUNCTIONS(Tags)
};

QString systemError(const char *what)
{
    const int error = errno; // before anything else can change it
    return QStringLiteral("%1: %2").arg(Text::tr(what), QString::fromLocal8Bit(std::strerror(error)));
}

class Descriptor
{
public:
    explicit Descriptor(int fd)
        : m_fd(fd)
    {
    }
    ~Descriptor()
    {
        if (m_fd >= 0) {
            ::close(m_fd);
        }
    }
    Descriptor(const Descriptor &) = delete;
    Descriptor &operator=(const Descriptor &) = delete;
    operator int() const { return m_fd; }

private:
    int m_fd;
};

bool copyContents(int from, int to, qint64 size)
{
    if (::ioctl(to, FICLONE, from) == 0) {
        return true; // instant copy on btrfs and xfs
    }
    qint64 left = size;
    while (left > 0) {
        const ssize_t copied = ::copy_file_range(from, nullptr, to, nullptr, static_cast<std::size_t>(left), 0);
        if (copied <= 0) {
            break;
        }
        left -= copied;
    }
    if (left == size) {
        std::vector<char> buffer(1 << 20);
        while (left > 0) {
            const ssize_t count = ::read(from, buffer.data(), buffer.size());
            const ssize_t written = count <= 0 ? -1 : ::write(to, buffer.data(), static_cast<std::size_t>(count));
            if (written != count) {
                errno = written >= 0 ? ENOSPC : errno;
                return false;
            }
            left -= count;
        }
    }
    return left == 0;
}

void copyAttributes(int from, int to)
{
    const ssize_t length = ::flistxattr(from, nullptr, 0);
    if (length <= 0) {
        return;
    }
    std::vector<char> names(static_cast<std::size_t>(length));
    const ssize_t filled = ::flistxattr(from, names.data(), names.size());
    for (ssize_t at = 0; at < filled; at += static_cast<ssize_t>(std::strlen(&names[at])) + 1) {
        const ssize_t size = ::fgetxattr(from, &names[at], nullptr, 0);
        if (size < 0) {
            continue;
        }
        std::vector<char> value(static_cast<std::size_t>(size));
        if (::fgetxattr(from, &names[at], value.data(), value.size()) == size) {
            ::fsetxattr(to, &names[at], value.data(), value.size(), 0);
        }
    }
}

struct FormatCloser
{
    void operator()(AVFormatContext *format) const { avformat_close_input(&format); }
};
using Format = std::unique_ptr<AVFormatContext, FormatCloser>;

Format openFormat(const QString &file)
{
    AVFormatContext *format = nullptr;
    return Format(avformat_open_input(&format, QFile::encodeName(file).constData(), nullptr, nullptr) == 0 ? format : nullptr);
}

// The sound as it is stored in the file, whatever is around it. Empty if there is none.
QByteArray soundIn(const QString &file)
{
    const Format format = openFormat(file);
    if (!format) {
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Blake2b_256);
    qint64 packets = 0;
    int result = 0;
    AVPacket *packet = av_packet_alloc();
    while ((result = av_read_frame(format.get(), packet)) >= 0) {
        if (format->streams[packet->stream_index]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
            hash.addData(QByteArrayView(packet->data, packet->size));
            ++packets;
        }
        av_packet_unref(packet);
    }
    av_packet_free(&packet);
    // A song that ends in a mess already may do so in the copy, too.
    return packets == 0 ? QByteArray() : hash.result() + QByteArray::number(result);
}

int lengthOf(const QString &file)
{
    const Format format = openFormat(file);
    const bool known = format && avformat_find_stream_info(format.get(), nullptr) >= 0 && format->duration != AV_NOPTS_VALUE;
    return known ? static_cast<int>(format->duration * 1000 / AV_TIME_BASE) : 0;
}

QString applyChanges(const QString &file, const TagChanges &changes)
{
    TagLib::FileRef reference(QFile::encodeName(file).constData(), true, TagLib::AudioProperties::Fast);
    if (reference.isNull()) {
        return Text::tr("I cannot edit this type of file.");
    }
    TagLib::PropertyMap properties = reference.properties();
    const auto apply = [&properties](const char *key, const std::optional<QString> &value) {
        if (!value) {
            return;
        }
        if (value->isEmpty()) {
            properties.erase(key);
        } else {
            properties.replace(key, TagLib::StringList(toTag(*value)));
        }
    };
    apply("TITLE", changes.title);
    apply("ARTIST", changes.artist);
    apply("ALBUM", changes.album);
    apply("ALBUMARTIST", changes.albumArtist);
    apply("GENRE", changes.genre);
    apply("DATE", changes.year);
    apply("TRACKNUMBER", changes.trackNumber);
    apply("COMMENT", changes.comment);
    reference.setProperties(properties);

    if (auto *mp4 = dynamic_cast<TagLib::MP4::File *>(reference.file()); mp4 && changes.description) {
        mp4->tag()->setItem("desc", TagLib::StringList(toTag(*changes.description)));
    }
    if (changes.cover) {
        TagLib::List<TagLib::VariantMap> pictures;
        if (!changes.cover->isEmpty()) {
            const bool png = changes.cover->startsWith("\x89PNG");
            TagLib::VariantMap picture;
            picture["data"] = TagLib::ByteVector(changes.cover->constData(),
                                                 static_cast<unsigned int>(changes.cover->size()));
            picture["mimeType"] = TagLib::String(png ? "image/png" : "image/jpeg");
            picture["pictureType"] = TagLib::String("Front Cover");
            pictures.append(picture);
        }
        if (!reference.setComplexProperties("PICTURE", pictures)) {
            return Text::tr("I cannot put a cover into this type of file.");
        }
    }

    bool saved = false;
    if (auto *mpeg = dynamic_cast<TagLib::MPEG::File *>(reference.file())) {
        // Keep the tag version the file already has; some devices only read 2.3.
        const bool v3 = mpeg->hasID3v2Tag() && mpeg->ID3v2Tag()->header()->majorVersion() == 3;
        saved = mpeg->save(TagLib::MPEG::File::AllTags, TagLib::File::StripNone,
                           v3 ? TagLib::ID3v2::v3 : TagLib::ID3v2::v4);
    } else {
        saved = reference.save();
    }
    return saved ? QString() : Text::tr("The metadata could not be saved.");
}

// TagLib does not notice when something cannot be written, so the copy has to prove itself.
bool isGoodCopy(const QString &copy, const QString &original, const TagChanges &changes)
{
    const QByteArray sound = soundIn(original);
    Track track;
    if (sound.isEmpty() || soundIn(copy) != sound || !readTags(copy, track)) {
        return false;
    }
    const auto agrees = [](const std::optional<QString> &wanted, const QString &found) { return !wanted || wanted->trimmed() == found; };
    return agrees(changes.title, track.title) && agrees(changes.artist, track.artist) && agrees(changes.album, track.album)
        && (!changes.cover || readCover(copy) == *changes.cover);
}

} // namespace

bool readTags(const QString &file, Track &track)
{
    const TagLib::FileRef reference(QFile::encodeName(file).constData(), true, TagLib::AudioProperties::Average);
    if (reference.isNull() || !reference.audioProperties()) {
        return false;
    }
    const TagLib::PropertyMap properties = reference.properties();
    track.title = property(properties, "TITLE");
    track.artist = property(properties, "ARTIST");
    track.album = property(properties, "ALBUM");
    track.albumArtist = property(properties, "ALBUMARTIST");
    track.genre = property(properties, "GENRE");
    track.year = property(properties, "DATE").first(std::min<qsizetype>(4, property(properties, "DATE").size())).toInt();
    track.trackNumber = property(properties, "TRACKNUMBER").section(u'/', 0, 0).toInt();
    track.link.clear();
    track.youtubeId.clear();
    findLink(reference, properties, track);

    const TagLib::AudioProperties *audio = reference.audioProperties();
    track.duration = audio->lengthInMilliseconds();
    if (track.duration <= 0) {
        track.duration = lengthOf(file); // a file that is something else than its name says
    }
    track.bitrate = audio->bitrate();
    track.sampleRate = audio->sampleRate();
    track.codec = QFileInfo(file).suffix().toLower();
    track.hasCover = !reference.complexProperties("PICTURE").isEmpty();
    track.updateSearchText();
    return true;
}

QString readComment(const QString &file)
{
    const TagLib::FileRef reference(QFile::encodeName(file).constData(), false);
    return reference.isNull() ? QString() : property(reference.properties(), "COMMENT");
}

QByteArray readCover(const QString &file)
{
    const TagLib::FileRef reference(QFile::encodeName(file).constData(), false);
    if (reference.isNull()) {
        return {};
    }
    const auto pictures = reference.complexProperties("PICTURE");
    if (pictures.isEmpty()) {
        return {};
    }
    const TagLib::ByteVector data = pictures.front().value("data").toByteVector();
    return QByteArray(data.data(), static_cast<qsizetype>(data.size()));
}

QString writeTags(const QString &wanted, const TagChanges &changes)
{
    // A link has to stay a link, so it is the file behind it that gets replaced.
    const QString file = QFileInfo(wanted).canonicalFilePath();
    const QFileInfo info(file);
    if (file.isEmpty()) {
        return Text::tr("The file cannot be found: %1").arg(wanted);
    }
    const QByteArray original = QFile::encodeName(file);
    const QByteArray folder = QFile::encodeName(info.path());
    const QString temporary = QStringLiteral("%1/.puls-%2.%3")
                                  .arg(info.path())
                                  .arg(QRandomGenerator::global()->generate64(), 0, 36)
                                  .arg(info.suffix());
    const QByteArray copy = QFile::encodeName(temporary);

    struct stat before{};
    struct stat folderBefore{};
    if (::stat(original.constData(), &before) != 0 || ::stat(folder.constData(), &folderBefore) != 0) {
        return systemError(QT_TRANSLATE_NOOP("Tags", "The file cannot be read"));
    }

    struct Cleanup
    {
        const QByteArray &path;
        bool armed = false;
        ~Cleanup()
        {
            if (armed) {
                ::unlink(path.constData());
            }
        }
    } cleanup{copy};

    {
        const Descriptor from(::open(original.constData(), O_RDONLY | O_CLOEXEC));
        const Descriptor to(::open(copy.constData(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600));
        if (from < 0 || to < 0) {
            return systemError(QT_TRANSLATE_NOOP("Tags", "The folder cannot be written to"));
        }
        cleanup.armed = true;
        if (!copyContents(from, to, before.st_size)) {
            return systemError(QT_TRANSLATE_NOOP("Tags", "The copy could not be prepared"));
        }
        copyAttributes(from, to);
    }

    if (const QString error = applyChanges(temporary, changes); !error.isEmpty()) {
        return error;
    }
    if (!isGoodCopy(temporary, file, changes)) {
        return Text::tr("The check of the edited copy failed, the original file stays unchanged.");
    }

    {
        const Descriptor to(::open(copy.constData(), O_RDWR | O_CLOEXEC));
        if (to < 0 || ::fchmod(to, before.st_mode & 07777) != 0 || ::fsync(to) != 0) {
            return systemError(QT_TRANSLATE_NOOP("Tags", "Writing could not be finished"));
        }
        const timespec times[2] = {before.st_atim, before.st_mtim};
        if (::futimens(to, times) != 0) {
            return systemError(QT_TRANSLATE_NOOP("Tags", "The time of the change could not be kept"));
        }
    }
    struct stat now{};
    if (::stat(original.constData(), &now) != 0 || now.st_ino != before.st_ino || now.st_size != before.st_size
        || now.st_mtim.tv_sec != before.st_mtim.tv_sec || now.st_mtim.tv_nsec != before.st_mtim.tv_nsec) {
        return Text::tr("Another program has changed the file meanwhile, the edit was not made.");
    }
    if (::rename(copy.constData(), original.constData()) != 0) {
        return systemError(QT_TRANSLATE_NOOP("Tags", "The original file could not be replaced"));
    }
    cleanup.armed = false;
    const timespec folderTimes[2] = {folderBefore.st_atim, folderBefore.st_mtim};
    ::utimensat(AT_FDCWD, folder.constData(), folderTimes, 0);
    return {};
}

} // namespace Puls
