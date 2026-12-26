#include "downloads.h"

#include "background.h"
#include "core/files.h"
#include "core/library.h"
#include "core/paths.h"
#include "core/tagio.h"
#include "previews.h"
#include "settings.h"
#include "ytdlp.h"

#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtConcurrentRun>

#include <algorithm>
#include <cerrno>
#include <cstring>

namespace Puls
{
namespace
{

constexpr std::size_t kParallel = 2;
constexpr int kAskAbove = 50; // new songs in a playlist

QString downloadFolder()
{
    const QString folder = Paths::cache() + QStringLiteral("/downloads");
    QDir().mkpath(folder);
    return folder;
}

QString withoutTopic(QString channel)
{
    if (channel.endsWith(u" - Topic")) {
        channel.chop(8);
    }
    return channel.trimmed();
}

QString first(const QJsonObject &info, std::initializer_list<const char *> names)
{
    for (const char *name : names) {
        const QJsonValue value = info.value(QLatin1StringView(name));
        if (value.isString() && !value.toString().trimmed().isEmpty()) {
            return value.toString().trimmed();
        }
        if (value.isArray() && !value.toArray().isEmpty()) {
            QStringList parts;
            for (const QJsonValue &part : value.toArray()) {
                parts.append(part.toString());
            }
            return parts.join(QStringLiteral(", "));
        }
    }
    return {};
}

// "(Official Video)", "[4K]" and the like say nothing about the song. "(Live)" or "(Remix)" do.
QString withoutLabels(const QString &title)
{
    static const QRegularExpression labels(
        QStringLiteral("\\s*[\\(\\[]\\s*(?:(?:the|official|oficial|officiel|offizielles|oficiální|music|lyrics?|video|videoklip|audio|"
                       "visuali[sz]er|clip|hd|hq|uhd|4k|8k|\\d{3,4}p|60 ?fps|mv|m/v|with|w/|text)\\b\\W*)+[\\)\\]]"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    QString clean = title;
    clean.remove(labels);
    clean = clean.simplified();
    return clean.isEmpty() ? title.simplified() : clean;
}

// YouTube Music makes a playlist from every album and puts this in front of its name.
constexpr QStringView kAlbum = u"Album - ";

struct Placed
{
    QString error;
    QString path; // relative to the library
};

// The finished file goes to its folder in one step and under a name that is still free. A phone does
// not tell upper case from lower case, so neither does this.
Placed moveIntoLibrary(const QString &file, const QString &root, const QString &wanted, const QString &base)
{
    if (!QFileInfo(root).isDir()) { // its disk is gone, and nothing may be written in its place
        return {Downloads::tr("The music folder is not available now."), {}};
    }
    const QString inside = Files::existingFolder(root, wanted);
    const QString folder = inside.isEmpty() ? root : root + u'/' + inside;
    if (!QDir().mkpath(folder)) {
        return {Downloads::tr("The folder %1 cannot be created.").arg(folder), {}};
    }
    const QString temporary = folder + QStringLiteral("/.puls-%1.part").arg(QRandomGenerator::global()->generate(), 8, 16, QLatin1Char('0'));
    QFile source(file);
    if (!source.copy(temporary)) {
        const QString reason = source.errorString();
        QFile::remove(temporary);
        return {Downloads::tr("The song cannot be saved: %1").arg(reason), {}};
    }
    QSet<QString> taken;
    for (const QString &name : QDir(folder).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
        taken.insert(Files::nameKey(name));
    }
    const QString suffix = QFileInfo(file).suffix();
    int error = EEXIST;
    for (int attempt = 1; error == EEXIST && attempt < 1000; ++attempt) {
        const QString name = base + (attempt > 1 ? QStringLiteral(" (%1)").arg(attempt) : QString()) + u'.' + suffix;
        if (taken.contains(Files::nameKey(name))) {
            continue;
        }
        error = Files::moveWithoutReplacing(temporary, folder + u'/' + name);
        if (error == 0) {
            return {{}, inside.isEmpty() ? name : inside + u'/' + name};
        }
    }
    QFile::remove(temporary);
    return {Downloads::tr("The song cannot be saved: %1").arg(QString::fromLocal8Bit(std::strerror(error))), {}};
}

} // namespace

struct Downloads::Job
{
    explicit Job(int item)
        : number(item)
        , folder(downloadFolder() + QStringLiteral("/XXXXXX"))
    {
    }

    int number;
    bool looking = false;
    QTemporaryDir folder;
    QProcess process;
    QByteArray output;
    QByteArray errors;
};

Downloads::Downloads(Library &library, Settings &settings, QObject *parent)
    : QAbstractListModel(parent)
    , m_library(library)
    , m_settings(settings)
{
    // Whatever a crash or a power cut has left behind.
    QDir(downloadFolder()).removeRecursively();
    connect(&library, &Library::tracksReset, this, &Downloads::findFinished);
    connect(&library, &Library::scanFinished, this, &Downloads::next);
}

Downloads::~Downloads()
{
    for (const auto &job : m_jobs) {
        job->process.disconnect();
        Background::stop(job->process);
    }
}

bool Downloads::isAvailable()
{
    return !YtDlp::program().isEmpty();
}

QString Downloads::installCommand()
{
    return YtDlp::installCommand();
}

int Downloads::pending() const
{
    return static_cast<int>(std::count_if(m_items.begin(), m_items.end(), [](const Item &item) {
        return !item.isList && (item.state == Waiting || item.state == Looking || item.state == Loading || item.state == Saving);
    }));
}

// --- model ----------------------------------------------------------------------------------

int Downloads::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : count();
}

QVariant Downloads::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid)) {
        return {};
    }
    const Item &item = m_items[index.row()];
    switch (role) {
    case NumberRole:
        return item.number;
    case StateRole:
        return item.state;
    case Qt::DisplayRole:
    case TitleRole:
        return item.title.isEmpty() ? item.link : item.title;
    case PictureRole:
        return item.picture;
    case IsListRole:
        return item.isList;
    case InListRole:
        return item.list != 0;
    case TrackRole:
        return static_cast<double>(item.track);
    case ListLinkRole:
        return item.listLink;
    case ProgressRole: {
        if (!item.isList || item.state != Loading) {
            return item.progress;
        }
        int all = 0;
        double done = 0.0;
        for (const Item &song : m_items) {
            if (song.list == item.number) {
                ++all;
                done += song.state == Loading ? std::max(0.0, song.progress) * 0.95 : song.state == Saving ? 0.95 : song.state == Waiting ? 0.0 : 1.0;
            }
        }
        return all ? done / all : 0.0;
    }
    case DetailRole: {
        if (!item.note.isEmpty()) {
            return item.note;
        }
        switch (item.state) {
        case Waiting:
            return item.channel.isEmpty() ? tr("Waiting") : item.channel + tr("  ·  waiting");
        case Looking:
            return tr("Checking what the link leads to…");
        case Loading:
            if (item.isList) {
                const auto finished = std::count_if(m_items.begin(), m_items.end(), [&item](const Item &song) {
                    return song.list == item.number && song.state >= Done;
                });
                const auto all = std::count_if(m_items.begin(), m_items.end(), [&item](const Item &song) { return song.list == item.number; });
                QString text = tr("%1 of %2 done").arg(finished).arg(all);
                return item.skipped ? text + tr("  ·  %1 already in the library").arg(item.skipped) : text;
            }
            if (item.progress < 0.0) {
                return tr("Preparing the download…");
            }
            return tr("Downloading %1%").arg(qRound(item.progress * 100.0))
                + (item.speed > 0.0 ? tr("  ·  %1 MB/s").arg(QLocale().toString(item.speed / 1e6, 'f', 1)) : QString());
        case Saving:
            return tr("Saving the cover and the details…");
        case Done:
            return tr("Downloaded  ·  %1").arg(item.folder.isEmpty() ? tr("main folder") : item.folder);
        case Cancelled:
            return tr("Cancelled");
        default:
            return {};
        }
    }
    default:
        return {};
    }
}

QHash<int, QByteArray> Downloads::roleNames() const
{
    return {
        {NumberRole, "number"},   {StateRole, "status"}, {TitleRole, "title"},   {DetailRole, "detail"}, {PictureRole, "picture"},
        {ProgressRole, "progress"}, {IsListRole, "isList"}, {InListRole, "inList"}, {TrackRole, "track"},   {ListLinkRole, "listLink"},
    };
}

int Downloads::rowOf(int number) const
{
    const auto found = std::find_if(m_items.begin(), m_items.end(), [number](const Item &item) { return item.number == number; });
    return found == m_items.end() ? -1 : static_cast<int>(found - m_items.begin());
}

Downloads::Item *Downloads::find(int number)
{
    const int row = rowOf(number);
    return row < 0 ? nullptr : &m_items[row];
}

void Downloads::changed(const Item &item)
{
    changed(item.number);
    if (item.list) {
        changed(item.list);
    }
}

void Downloads::changed(int number)
{
    if (const int row = rowOf(number); row >= 0) {
        emit dataChanged(index(row), index(row));
    }
}

void Downloads::insert(int row, std::vector<Item> items)
{
    if (items.empty()) {
        return;
    }
    beginInsertRows({}, row, row + static_cast<int>(items.size()) - 1);
    m_items.insert(m_items.begin() + row, std::make_move_iterator(items.begin()), std::make_move_iterator(items.end()));
    endInsertRows();
    emit countsChanged();
}

void Downloads::setState(Item &item, State state, const QString &note)
{
    item.state = state;
    item.note = note;
    if (state != Loading) {
        item.progress = -1.0;
        item.speed = 0.0;
    }
    changed(item);
    emit countsChanged();
}

// --- links ----------------------------------------------------------------------------------

QStringList Downloads::linksIn(const QString &text)
{
    static const QRegularExpression pattern(
        QStringLiteral("(?:https?://|(?<![\\w./@-])(?:www\\.|m\\.|music\\.)?(?:youtube\\.com|youtu\\.be)/)[^\\s<>\"']+"),
        QRegularExpression::CaseInsensitiveOption);
    QStringList links;
    for (auto match = pattern.globalMatch(text); match.hasNext();) {
        QString link = match.next().captured();
        while (!link.isEmpty() && QStringLiteral(".,;:!?)]}").contains(link.back())) {
            link.chop(1); // the end of the sentence, not of the link
        }
        if (!link.startsWith(u"http", Qt::CaseInsensitive)) {
            link.prepend(QStringLiteral("https://"));
        }
        if (!links.contains(link)) {
            links.append(link);
        }
    }
    return links;
}

int Downloads::add(const QString &text)
{
    const QStringList links = linksIn(text);
    if (links.isEmpty()) {
        return 0;
    }
    if (!isAvailable()) {
        emit availableChanged();
        emit message(YtDlp::missing());
        return static_cast<int>(links.size());
    }
    if (const QString trouble = m_library.trouble(); !trouble.isEmpty() && !m_library.isScanning()) {
        emit message(trouble);
        return static_cast<int>(links.size());
    }
    std::vector<Item> items;
    for (const QString &link : links) {
        Item item;
        item.link = link;
        item.folder = m_settings.downloadFolder();
        item.videoId = youtubeIdIn(link);
        if (!item.videoId.isEmpty()) {
            item.link = youtubeLink(item.videoId);
            item.listLink = youtubeListIn(link);
        }
        if (std::any_of(items.begin(), items.end(), [&item](const Item &other) { return isSameVideo(item, other); })) {
            continue; // written in two ways
        }
        const auto same = std::find_if(m_items.begin(), m_items.end(), [&item](const Item &other) {
            return isSameVideo(item, other) && (other.state < Done || other.state == Known);
        });
        if (same != m_items.end()) {
            emit message(same->state == Known ? tr("You already have this song in the library") : tr("I am already working on this link"));
            continue;
        }
        item.number = ++m_lastNumber;
        if (!item.videoId.isEmpty()) {
            item.picture = Previews::youtube(item.videoId).constLast();
        }
        isKnown(item);
        items.push_back(std::move(item));
    }
    insert(0, std::move(items));
    next();
    return static_cast<int>(links.size());
}

bool Downloads::isSameVideo(const Item &one, const Item &other)
{
    return one.link == other.link || (!one.videoId.isEmpty() && one.videoId == other.videoId);
}

bool Downloads::isKnown(Item &item)
{
    if (item.accepted) {
        return false;
    }
    const auto place = [](const QString &folder) { return folder.isEmpty() ? tr("in the main folder") : tr("in the folder %1").arg(folder); };
    const Recording recording(item.title, item.channel, item.seconds);
    // One that is just being saved, or has been a moment ago, gets into the library with the next scan.
    for (const Item &other : m_items) {
        if (other.isList || other.number == item.number || (other.state != Saving && other.state != Done)) {
            continue;
        }
        const bool same = isSameVideo(item, other);
        if ((!same && !recording.isSameAs(other.title, other.channel, other.seconds))
            || (other.state == Done && !QFile::exists(m_library.root() + u'/' + other.path))) {
            continue;
        }
        item.state = Known;
        item.track = other.track;
        if (item.title.isEmpty()) {
            item.title = other.title;
        }
        item.note = same ? tr("You already have it %1").arg(place(other.folder)) : tr("You probably have it already: “%1” %2").arg(other.title, place(other.folder));
        return true;
    }
    const Track *same = m_library.findByYoutubeId(item.videoId);
    const Track *similar = same ? nullptr : m_library.findSimilar(recording);
    const Track *track = same ? same : similar;
    if (!track) {
        return false;
    }
    item.state = Known;
    item.track = track->id;
    if (item.title.isEmpty()) {
        item.title = track->shownTitle();
    }
    item.note = same ? tr("You already have it %1").arg(place(track->folder())) : tr("You probably have it already: “%1” %2").arg(track->shownTitle(), place(track->folder()));
    return true;
}

bool Downloads::dropKnown(Item &item)
{
    if (!isKnown(item)) {
        return false;
    }
    setState(item, Known, QString(item.note));
    settle(item);
    finishList(item.list);
    return true;
}

void Downloads::retry(int number)
{
    Item *item = find(number);
    if (item && (item->state == Failed || item->state == Cancelled)) {
        if (item->isList) {
            for (Item &song : m_items) {
                if (song.list == number && (song.state == Failed || song.state == Cancelled)) {
                    setState(song, Waiting);
                }
            }
            setState(*item, item->examined ? Loading : Waiting);
        } else {
            setState(*item, Waiting);
            if (Item *list = find(item->list)) {
                setState(*list, Loading);
            }
        }
        next();
    }
}

void Downloads::cancel(int number)
{
    std::vector<int> numbers{number};
    for (const Item &item : m_items) {
        if (item.list == number) {
            numbers.push_back(item.number);
        }
    }
    for (const int each : numbers) {
        Item *item = find(each);
        if (item && item->state < Done && item->state != Saving) {
            endJob(each);
            setState(*item, Cancelled);
        }
    }
    if (const Item *item = find(number); item && item->list) {
        finishList(item->list);
    }
    next();
}

void Downloads::accept(int number)
{
    Item *item = find(number);
    if (!item) {
        return;
    }
    if (item->isList && item->state == Asking) {
        setState(*item, Loading);
        for (Item &song : m_items) {
            if (song.list == number && song.state == Asking) {
                setState(song, Waiting);
            }
        }
        emit accepted(item->link);
    } else if (item->state == Known) {
        item->accepted = true;
        item->track = 0;
        setState(*item, Waiting);
        if (Item *list = find(item->list)) {
            setState(*list, Loading);
        }
    }
    next();
}

void Downloads::addList(int number)
{
    if (Item *item = find(number); item && !item->listLink.isEmpty()) {
        const QString link = std::exchange(item->listLink, QString());
        changed(number);
        add(link);
    }
}

void Downloads::clearFinished()
{
    const auto isFinished = [this](const Item &item) {
        if (item.state < Done) {
            return false;
        }
        const Item *list = item.list ? find(item.list) : nullptr;
        return !list || list->state >= Done;
    };
    for (int row = count() - 1; row >= 0; --row) {
        if (!m_items[row].isList && isFinished(m_items[row])) {
            beginRemoveRows({}, row, row);
            m_items.erase(m_items.begin() + row);
            endRemoveRows();
        }
    }
    for (int row = count() - 1; row >= 0; --row) {
        if (m_items[row].isList && m_items[row].state >= Done) {
            beginRemoveRows({}, row, row);
            m_items.erase(m_items.begin() + row);
            endRemoveRows();
        }
    }
    emit countsChanged();
}

QStringList Downloads::folders() const
{
    QStringList folders;
    const QDir root(m_library.root());
    QDirIterator iterator(root.path(), QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        folders.append(root.relativeFilePath(iterator.next()));
    }
    folders.sort(Qt::CaseInsensitive);
    folders.prepend(QString());
    return folders;
}

// --- work -----------------------------------------------------------------------------------

void Downloads::next()
{
    // Only a library that has been read can tell what is there already. It calls when it is ready.
    while (m_jobs.size() < kParallel && m_library.isAvailable() && !m_library.isScanning()) {
        // The oldest one first, whatever order the rows are in. If the same video is just being
        // downloaded in another row, it is better to see how that ends.
        const auto isBusy = [this](const Item &item) {
            return std::any_of(m_items.begin(), m_items.end(), [&item](const Item &other) {
                return (other.state == Looking || other.state == Loading || other.state == Saving) && !other.isList && isSameVideo(item, other);
            });
        };
        Item *oldest = nullptr;
        for (Item &item : m_items) {
            if (item.state == Waiting && (!oldest || item.number < oldest->number) && !isBusy(item)) {
                oldest = &item;
            }
        }
        if (!oldest) {
            return;
        }
        // Since it was put in the queue, the song may have come another way.
        if (dropKnown(*oldest)) {
            continue;
        }
        if (oldest->examined) {
            load(*oldest, {});
        } else {
            look(*oldest);
        }
    }
}

void Downloads::startJob(const std::shared_ptr<Job> &job, const QStringList &arguments)
{
    m_jobs.push_back(job);
    Job *raw = job.get();
    connect(&job->process, &QProcess::readyReadStandardError, this, [raw] { raw->errors += raw->process.readAllStandardError(); });
    const auto finished = [this, raw](bool ok) {
        raw->errors += raw->process.readAllStandardError();
        // Everything that follows may let go of the job, but not while its process is calling.
        QMetaObject::invokeMethod(this, [this, ok, job = raw->number] {
            const auto found = std::find_if(m_jobs.begin(), m_jobs.end(), [job](const auto &other) { return other->number == job; });
            if (found != m_jobs.end()) {
                const std::shared_ptr<Job> keep = *found;
                keep->looking ? looked(*keep, ok) : loaded(*keep, ok);
            }
        }, Qt::QueuedConnection);
    };
    connect(&job->process, &QProcess::finished, this,
            [finished](int code, QProcess::ExitStatus status) { finished(code == 0 && status == QProcess::NormalExit); });
    connect(&job->process, &QProcess::errorOccurred, this, [raw, finished](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            raw->errors += "\nERROR: " + raw->process.errorString().toUtf8();
            finished(false);
        }
    });
    if (!job->folder.isValid()) {
        raw->errors += "\nERROR: " + job->folder.errorString().toUtf8();
        finished(false);
        return;
    }
    YtDlp::start(job->process, arguments);
}

void Downloads::endJob(int number)
{
    const auto found = std::find_if(m_jobs.begin(), m_jobs.end(), [number](const auto &job) { return job->number == number; });
    if (found != m_jobs.end()) {
        const std::shared_ptr<Job> job = *found;
        m_jobs.erase(found);
        job->process.disconnect();
        Background::stop(job->process);
    }
}

void Downloads::look(Item &item)
{
    QStringList arguments{QStringLiteral("--flat-playlist"), QStringLiteral("-J")};
    if (!item.videoId.isEmpty()) {
        arguments << QStringLiteral("--no-playlist");
    } else {
        const bool endless = item.link.contains(u"list=RD") && !item.link.contains(u"list=RDCLAK");
        arguments << QStringLiteral("-I") << (endless ? QStringLiteral(":50") : QStringLiteral(":2000"));
    }
    arguments << QStringLiteral("--") << item.link;
    setState(item, Looking);
    const auto job = std::make_shared<Job>(item.number);
    job->looking = true;
    connect(&job->process, &QProcess::readyReadStandardOutput, this, [raw = job.get()] { raw->output += raw->process.readAllStandardOutput(); });
    startJob(job, arguments);
}

void Downloads::looked(Job &job, bool ok)
{
    job.output += job.process.readAllStandardOutput();
    const int number = job.number;
    const QByteArray output = job.output;
    const QByteArray errors = job.errors;
    endJob(number);
    Item *item = find(number);
    if (!item) {
        next();
        return;
    }
    const QJsonObject info = QJsonDocument::fromJson(output.trimmed()).object();
    if (!ok && info.isEmpty()) {
        fail(*item, errors);
        next();
        return;
    }
    if (info.value(u"_type").toString() == u"playlist") {
        lookedAtList(number, info);
        next();
        return;
    }
    item->examined = true;
    item->title = first(info, {"title"});
    item->channel = withoutTopic(first(info, {"channel", "uploader", "creator"}));
    item->seconds = info.value(u"duration").toDouble();
    if (item->videoId.isEmpty()) {
        item->videoId = youtubeIdIn(info.value(u"webpage_url").toString());
        item->picture = info.value(u"thumbnail").toString();
    }
    if (info.value(u"is_live").toBool()) {
        setState(*item, Failed, tr("This is a live stream, it cannot be downloaded."));
        finishList(item->list);
    } else if (!dropKnown(*item)) {
        load(*item, output);
    }
    next();
}

void Downloads::lookedAtList(int number, const QJsonObject &info)
{
    Item *list = find(number);
    if (m_settings.splitPlaylists()) {
        list->folder = folderFor(info, list->folder);
    }
    offerSongs(number, readList(*list, info, {}), false);
}

Downloads::Answer Downloads::addSongs(const Order &order, const QJsonObject &info)
{
    Item list;
    list.number = ++m_lastNumber;
    list.link = order.link;
    list.folder = order.folder;
    Songs songs = readList(list, info, order.settled);
    const Answer answer{songs.fresh + songs.busy, songs.settled};
    if (!songs.items.empty()) {
        std::vector<Item> heading;
        heading.push_back(list);
        insert(0, std::move(heading));
        offerSongs(list.number, std::move(songs), order.whole);
        next();
    }
    return answer;
}

QString Downloads::nameOf(const QJsonObject &list)
{
    const QString title = first(list, {"title"});
    return title.isEmpty() ? tr("Playlist") : title.startsWith(kAlbum) ? title.mid(kAlbum.size()) : title;
}

QString Downloads::folderFor(const QJsonObject &list, const QString &parent)
{
    const QString own = safeName(nameOf(list), 120);
    return parent.isEmpty() ? own : parent + u'/' + own;
}

// Fills in the heading and gives the songs that belong under it.
Downloads::Songs Downloads::readList(Item &list, const QJsonObject &info, const QSet<QString> &settled)
{
    list.isList = true;
    list.examined = true;
    list.title = nameOf(info);
    list.channel = withoutTopic(first(info, {"channel", "uploader"}));
    const bool isAlbum = first(info, {"title"}).startsWith(kAlbum);

    // A channel is a list of lists.
    std::vector<QJsonObject> entries;
    const auto collect = [&entries](const auto &self, const QJsonObject &object) -> void {
        for (const QJsonValue &value : object.value(u"entries").toArray()) {
            const QJsonObject entry = value.toObject();
            if (entry.contains(u"entries")) {
                self(self, entry);
            } else if (!entry.isEmpty()) {
                entries.push_back(entry);
            }
        }
    };
    collect(collect, info);

    Songs songs;
    for (const QJsonObject &entry : entries) {
        Item song;
        song.link = entry.value(u"url").toString();
        if (song.link.isEmpty()) {
            song.link = entry.value(u"webpage_url").toString();
        }
        song.videoId = youtubeIdIn(song.link);
        if (!song.videoId.isEmpty()) {
            song.link = youtubeLink(song.videoId);
        }
        if (settled.contains(song.key())) {
            continue;
        }
        song.title = first(entry, {"title"});
        const QString live = entry.value(u"live_status").toString(); // a broadcast would never end
        if (song.link.isEmpty() || song.title == u"[Private video]" || song.title == u"[Deleted video]" || live == u"is_live" || live == u"is_upcoming") {
            ++songs.gone;
            continue;
        }
        const auto same = [&song](const Item &other) { return isSameVideo(song, other); };
        const auto busy = std::find_if(m_items.begin(), m_items.end(), [&same](const Item &other) { return same(other) && other.state < Done; });
        if (busy != m_items.end()) {
            ++songs.busy;
            ++songs.skipped;
            continue;
        }
        if (m_library.findByYoutubeId(song.videoId)) {
            songs.settled.append(song.key());
            ++songs.skipped;
            continue;
        }
        if (std::any_of(songs.items.begin(), songs.items.end(), same)
            || std::any_of(m_items.begin(), m_items.end(), [&same](const Item &other) { return same(other) && (other.state == Done || other.state == Known); })) {
            ++songs.skipped;
            continue;
        }
        song.number = ++m_lastNumber;
        song.list = list.number;
        // Without a title it still has to be found out what it is.
        song.examined = !song.title.isEmpty();
        song.channel = withoutTopic(first(entry, {"channel", "uploader"}));
        song.seconds = entry.value(u"duration").toDouble();
        song.folder = list.folder;
        if (isAlbum) {
            song.album = list.title;
            song.trackNumber = static_cast<int>(&entry - entries.data()) + 1;
        }
        const QJsonArray pictures = entry.value(u"thumbnails").toArray();
        song.picture = !song.videoId.isEmpty() ? Previews::youtube(song.videoId).constLast() : pictures.last().toObject().value(u"url").toString();
        if (isKnown(song)) {
            songs.settled.append(song.key());
        } else {
            ++songs.fresh;
        }
        songs.items.push_back(std::move(song));
    }
    list.skipped = songs.skipped;
    return songs;
}

void Downloads::offerSongs(int number, Songs songs, bool whole)
{
    Item &list = *find(number);
    if (songs.fresh > kAskAbove && !whole) {
        for (Item &song : songs.items) {
            if (song.state == Waiting) {
                song.state = Asking;
            }
        }
        const QString note = tr("New songs: %1").arg(songs.fresh);
        setState(list, Asking, songs.skipped ? note + tr("  ·  %1 already in the library").arg(songs.skipped) : note);
    } else if (songs.fresh > 0) {
        setState(list, Loading);
    } else {
        setState(list, Done, songs.skipped || !songs.items.empty() ? tr("Everything is already in the library") : songs.gone ? tr("The videos in the playlist are no longer available") : tr("The playlist is empty"));
    }
    insert(rowOf(number) + 1, std::move(songs.items));
}

void Downloads::fail(Item &item, const QByteArray &errors)
{
    setState(item, Failed, YtDlp::explain(errors));
    if (YtDlp::isFinal(errors)) {
        settle(item);
    }
    finishList(item.list);
}

// Tells whoever follows the playlist of this song.
void Downloads::settle(const Item &song)
{
    if (const Item *list = song.list ? find(song.list) : nullptr) {
        emit settled(list->link, song.key());
    }
}

void Downloads::load(Item &item, const QByteArray &info)
{
    setState(item, Loading);
    // AAC goes into the file as it is. Only sound that a phone or an old player might refuse is converted.
    QStringList arguments{
        QStringLiteral("--no-playlist"), QStringLiteral("--newline"), QStringLiteral("--no-mtime"),
        QStringLiteral("--write-info-json"),
        QStringLiteral("-f"), QStringLiteral("bestaudio[ext=m4a]/bestaudio[acodec^=mp4a]/bestaudio/best"),
        QStringLiteral("-x"), QStringLiteral("--audio-format"), QStringLiteral("mp3>mp3/flac>flac/m4a"),
        QStringLiteral("--audio-quality"), QStringLiteral("0"),
        QStringLiteral("--progress-template"),
        QStringLiteral("download:PULS %(progress.downloaded_bytes)s %(progress.total_bytes)s %(progress.total_bytes_estimate)s %(progress.speed)s"),
    };
    const auto job = std::make_shared<Job>(item.number);
    arguments << QStringLiteral("-P") << job->folder.path() << QStringLiteral("-o") << QStringLiteral("song.%(ext)s");
    const QString known = job->folder.filePath(QStringLiteral("known.json"));
    QFile file(known);
    if (!info.isEmpty() && file.open(QIODevice::WriteOnly) && file.write(info) == info.size()) {
        file.close();
        arguments << QStringLiteral("--load-info-json") << known; // saves asking YouTube again
    } else {
        arguments << QStringLiteral("--") << item.link;
    }
    connect(&job->process, &QProcess::readyReadStandardOutput, this, [this, raw = job.get()] { readProgress(*raw); });
    startJob(job, arguments);
}

void Downloads::readProgress(Job &job)
{
    job.output += job.process.readAllStandardOutput();
    const qsizetype end = job.output.lastIndexOf('\n');
    if (end < 0) {
        return;
    }
    const QList<QByteArray> lines = job.output.first(end).split('\n');
    job.output.remove(0, end + 1);
    Item *item = find(job.number);
    for (auto line = lines.rbegin(); item && line != lines.rend(); ++line) {
        const QList<QByteArray> parts = line->trimmed().split(' ');
        if (parts.size() == 5 && parts[0] == "PULS") {
            const double total = parts[2] != "NA" ? parts[2].toDouble() : parts[3].toDouble();
            item->progress = total > 0.0 ? std::clamp(parts[1].toDouble() / total, 0.0, 1.0) : 0.0;
            item->speed = parts[4].toDouble();
            changed(*item);
            break;
        }
    }
}

void Downloads::loaded(Job &job, bool ok)
{
    const int number = job.number;
    const auto found = std::find_if(m_jobs.begin(), m_jobs.end(), [number](const auto &other) { return other->number == number; });
    const std::shared_ptr<Job> keep = *found; // with its folder, until the song is in the library
    m_jobs.erase(found);
    Item *item = find(number);
    if (!item) {
        next();
        return;
    }
    QString file;
    QJsonObject info;
    for (const QFileInfo &each : QDir(job.folder.path()).entryInfoList(QDir::Files)) {
        if (each.fileName() == u"song.info.json") {
            QFile json(each.filePath());
            if (json.open(QIODevice::ReadOnly)) {
                info = QJsonDocument::fromJson(json.readAll()).object();
            }
        } else if (each.completeBaseName() == u"song" && each.suffix() != u"part" && each.size() > 0) {
            file = each.filePath();
        }
    }
    if (!ok || file.isEmpty() || info.isEmpty()) {
        fail(*item, job.errors);
        next();
        return;
    }
    setState(*item, Saving);
    QStringList pictures;
    if (const QString id = youtubeIdIn(info.value(u"webpage_url").toString()); !id.isEmpty()) {
        pictures = Previews::youtube(id);
    }
    const QJsonArray offered = info.value(u"thumbnails").toArray();
    for (qsizetype i = offered.size(); i-- > 0 && pictures.size() < 7;) {
        pictures.append(offered[i].toObject().value(u"url").toString());
    }
    Previews::load(m_network, pictures, this, [this, number, keep, info, file](const QByteArray &picture) {
        save(number, keep, info, file, picture);
    });
    next();
}

void Downloads::save(int number, std::shared_ptr<Job> job, const QJsonObject &info, const QString &file, const QByteArray &picture)
{
    Item *item = find(number);
    if (!item) {
        return;
    }
    TagChanges tags = tagsFor(info);
    if (!picture.isEmpty()) {
        tags.cover = picture;
    }
    if (item->trackNumber) {
        tags.trackNumber = QString::number(item->trackNumber);
        tags.album = item->album;
    }
    if (dropKnown(*item)) {
        return;
    }
    QtConcurrent::run([file, tags, root = m_library.root(), folder = item->folder, base = fileNameFor(info)] {
        const QString error = writeTags(file, tags);
        return error.isEmpty() ? moveIntoLibrary(file, root, folder, base) : Placed{error, {}};
    }).then(this, [this, number, job](const Placed &result) {
        Item *item = find(number);
        if (!item) {
            return;
        }
        const int list = item->list;
        if (result.error.isEmpty()) {
            item->path = result.path;
            item->folder = result.path.section(u'/', 0, -2);
            const QString title = item->title;
            setState(*item, Done);
            settle(*item);
            m_library.rescan();
            if (!list) {
                emit message(tr("Downloaded: %1").arg(title));
            }
        } else {
            setState(*item, Failed, result.error);
        }
        finishList(list);
    });
}

void Downloads::finishList(int number)
{
    Item *list = number ? find(number) : nullptr;
    if (!list || list->state >= Done) {
        return;
    }
    int done = 0;
    int failed = 0;
    for (const Item &song : m_items) {
        if (song.list == number) {
            if (song.state < Done) {
                return;
            }
            done += song.state == Done;
            failed += song.state == Failed;
        }
    }
    QString note = tr("%1 downloaded").arg(done);
    if (list->skipped) {
        note += tr("  ·  %1 were already in the library").arg(list->skipped);
    }
    if (failed) {
        note += tr("  ·  %1 failed").arg(failed);
    }
    setState(*list, failed && !done ? Failed : Done, note);
    emit message(tr("The playlist %1 is finished. %2").arg(list->title, note));
}

void Downloads::findFinished()
{
    for (Item &item : m_items) {
        if (item.state == Done && item.track == 0 && !item.path.isEmpty()) {
            if (const Track *track = m_library.findByPath(item.path)) {
                item.track = track->id;
                changed(item.number);
            }
        }
    }
}

// --- names and tags -------------------------------------------------------------------------

QString Downloads::safeName(const QString &name, int bytes)
{
    QString safe;
    for (const QChar character : name.normalized(QString::NormalizationForm_C)) {
        // What Windows and Android do not allow in names, so that the song can live on a phone as well.
        safe += character.unicode() < 32 || character.unicode() == 127 || QStringLiteral("/\\:*?\"<>|").contains(character) ? QChar(u'_') : character;
    }
    safe = safe.simplified();
    while (!safe.isEmpty() && safe.toUtf8().size() > bytes) {
        safe.chop(safe.back().isLowSurrogate() ? 2 : 1);
    }
    while (safe.endsWith(u'.') || safe.endsWith(u' ')) {
        safe.chop(1);
    }
    while (safe.startsWith(u'.') || safe.startsWith(u' ')) {
        safe.remove(0, 1); // hidden files are not part of the library
    }
    return safe.isEmpty() ? QStringLiteral("_") : safe;
}

QString Downloads::fileNameFor(const QJsonObject &info)
{
    const QString title = safeName(first(info, {"title", "id"}), 170);
    const QString channel = withoutTopic(first(info, {"channel", "uploader", "creator"}));
    return channel.isEmpty() ? title : title + QStringLiteral(" [(") + safeName(channel, 60) + QStringLiteral(")]");
}

TagChanges Downloads::tagsFor(const QJsonObject &info)
{
    const QString video = first(info, {"title", "id"});
    const QString channel = withoutTopic(first(info, {"channel", "uploader", "creator"}));
    TagChanges tags;
    // Songs from YouTube Music say exactly what they are, elsewhere it is in the title of the video.
    const QString track = first(info, {"track"});
    const QString artist = first(info, {"artists", "artist"});
    static const QRegularExpression dash(QStringLiteral("\\s+[-–—]\\s+"));
    const QRegularExpressionMatch match = dash.match(video);
    if (!track.isEmpty() && !artist.isEmpty()) {
        tags.title = track;
        tags.artist = artist;
    } else if (match.hasMatch() && match.capturedStart() > 0 && match.capturedEnd() < video.size()) {
        tags.title = withoutLabels(video.mid(match.capturedEnd()));
        tags.artist = video.first(match.capturedStart()).simplified();
    } else {
        tags.title = withoutLabels(video);
        tags.artist = artist.isEmpty() ? channel : artist;
    }
    const QString album = first(info, {"album"});
    tags.album = album.isEmpty() ? channel : album;
    const QString date = first(info, {"release_date", "upload_date"});
    if (!date.isEmpty()) {
        tags.year = date;
    } else if (const int year = info.value(u"release_year").toInt()) {
        tags.year = QString::number(year);
    }
    const QString link = info.value(u"webpage_url").toString();
    const QString id = youtubeIdIn(link);
    tags.comment = id.isEmpty() ? link : youtubeLink(id);
    if (const QString description = first(info, {"description"}); !description.isEmpty()) {
        tags.description = description;
    }
    return tags;
}

} // namespace Puls
