#include "playlists.h"

#include "app.h"
#include "background.h"
#include "core/database.h"
#include "core/library.h"
#include "core/track.h"
#include "downloads.h"
#include "settings.h"
#include "ytdlp.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QLocale>
#include <QUrl>
#include <QUrlQuery>
#include <QtConcurrentRun>

#include <algorithm>

namespace Puls
{

Playlists::Playlists(Database &database, Library &library, Downloads &downloads, const Settings &settings, QObject *parent)
    : QAbstractListModel(parent)
    , m_database(database)
    , m_library(library)
    , m_downloads(downloads)
    , m_settings(settings)
{
    load();
    connect(&library, &Library::scanFinished, this, &Playlists::next);
    connect(&library, &Library::availableChanged, this, [this] {
        for (const Item &item : m_items) {
            changed(item);
        }
    });
    connect(&downloads, &Downloads::settled, this, [this](const QString &list, const QString &song) {
        if (Item *item = findByLink(list)) {
            settle(*item, {song});
        }
    });
    connect(&downloads, &Downloads::accepted, this, [this](const QString &list) {
        if (Item *item = findByLink(list)) {
            item->whole = true;
            store(*item);
        }
    });
}

Playlists::~Playlists()
{
    if (m_process) {
        m_process->disconnect();
        Background::stop(*m_process);
    }
}

void Playlists::load()
{
    m_database.attempt([this] {
        Statement playlists = m_database.prepare("SELECT id, link, name, folder, whole, checked FROM followed ORDER BY id");
        Statement songs = m_database.prepare("SELECT song FROM followed_songs WHERE playlist = ?");
        while (playlists.step()) {
            Item item;
            item.id = playlists.integer(0);
            item.link = playlists.text(1);
            item.name = playlists.text(2);
            if (!playlists.isNull(3)) {
                item.folder = playlists.text(3);
            }
            item.whole = playlists.integer(4) != 0;
            item.checked = playlists.integer(5);
            songs.bind(item.id);
            while (songs.step()) {
                item.settled.insert(songs.text(0));
            }
            m_items.push_back(std::move(item));
        }
    });
}

void Playlists::store(const Item &item)
{
    m_database.attempt([&] {
        m_database.run("UPDATE followed SET name = ?, whole = ?, checked = ? WHERE id = ?", item.name, item.whole, item.checked, item.id);
        if (item.folder) {
            m_database.run("UPDATE followed SET folder = ? WHERE id = ?", *item.folder, item.id);
        }
    });
}

// Remembers that these songs have had their turn.
void Playlists::settle(Item &item, const QStringList &songs)
{
    if (songs.isEmpty()) {
        return;
    }
    m_database.attempt([&] {
        Database::Transaction transaction(m_database);
        for (const QString &song : songs) {
            m_database.run("INSERT OR IGNORE INTO followed_songs (playlist, song) VALUES (?, ?)", item.id, song);
        }
        transaction.commit();
    });
    item.settled.unite(QSet<QString>(songs.begin(), songs.end()));
}

// --- model ----------------------------------------------------------------------------------

int Playlists::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : count();
}

QVariant Playlists::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid)) {
        return {};
    }
    const Item &item = m_items[index.row()];
    const bool waiting = m_waiting.contains(item.id);
    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
        return item.name.isEmpty() ? item.link : item.name;
    case FolderRole:
        return item.folder.value_or(QString());
    case BusyRole:
        return waiting || m_current == item.id;
    case FailedRole:
        return !item.error.isEmpty() && !waiting && m_current != item.id;
    case DetailRole: {
        if (m_current == item.id) {
            return tr("Checking what is new…");
        }
        if (waiting) {
            const QString trouble = m_library.trouble();
            return trouble.isEmpty() ? tr("Waiting") : trouble;
        }
        if (!item.error.isEmpty()) {
            return item.error;
        }
        if (item.checked == 0) {
            return tr("Not checked yet");
        }
        const QString time = QLocale().toString(QDateTime::fromMSecsSinceEpoch(item.checked).time(), QLocale::ShortFormat);
        const QString checked = tr("checked %1 at %2").arg(App::date(static_cast<double>(item.checked)), time);
        const QString folder = item.folder.value_or(QString());
        QStringList parts{folder.isEmpty() ? tr("Main folder") : folder, checked};
        if (!item.news.isEmpty()) {
            parts.append(item.news);
        }
        return parts.join(QStringLiteral("  ·  "));
    }
    default:
        return {};
    }
}

QHash<int, QByteArray> Playlists::roleNames() const
{
    return {{NameRole, "name"}, {FolderRole, "folder"}, {DetailRole, "detail"}, {BusyRole, "busy"}, {FailedRole, "failed"}};
}

Playlists::Item *Playlists::find(qint64 id)
{
    const auto found = std::find_if(m_items.begin(), m_items.end(), [id](const Item &item) { return item.id == id; });
    return found == m_items.end() ? nullptr : &*found;
}

Playlists::Item *Playlists::findByLink(const QString &link)
{
    const auto found = std::find_if(m_items.begin(), m_items.end(), [&link](const Item &item) { return item.link == link; });
    return found == m_items.end() ? nullptr : &*found;
}

void Playlists::changed(const Item &item)
{
    const QModelIndex row = index(static_cast<int>(&item - m_items.data()));
    emit dataChanged(row, row);
}

// --- what the user does ---------------------------------------------------------------------

QString Playlists::add(const QString &text, const QString &folder, bool own)
{
    const QString given = Downloads::linksIn(text).value(0);
    if (given.isEmpty()) {
        return tr("This is not a link");
    }
    const QUrl url(given);
    const QString list = youtubeListIn(given);
    if (list.isEmpty() && url.host().contains(u"youtu") && QUrlQuery(url).hasQueryItem(QStringLiteral("list"))) {
        return tr("Endless mixes and private lists such as Watch later cannot be synced");
    }
    if (list.isEmpty() && !youtubeIdIn(given).isEmpty()) {
        return tr("This link leads to a single video, not to a playlist");
    }
    Item item;
    item.link = list.isEmpty() ? given : list;
    if (findByLink(item.link)) {
        return tr("This playlist is here already");
    }
    if (!own) {
        item.folder = folder;
    }
    const bool stored = m_database.attempt([&] {
        m_database.run("INSERT INTO followed (link) VALUES (?)", item.link);
        item.id = m_database.lastInsertId();
    });
    if (!stored) {
        return tr("The playlist cannot be saved");
    }
    store(item);
    beginInsertRows({}, count(), count());
    m_items.push_back(std::move(item));
    endInsertRows();
    emit countChanged();
    request(m_items.back().id);
    return {};
}

QString Playlists::linkIn(const QString &text)
{
    const QString list = youtubeListIn(Downloads::linksIn(text).value(0));
    return findByLink(list) ? QString() : list;
}

void Playlists::remove(int row)
{
    if (row < 0 || row >= count()) {
        return;
    }
    const qint64 id = m_items[row].id;
    beginRemoveRows({}, row, row);
    m_items.erase(m_items.begin() + row);
    endRemoveRows();
    m_database.attempt([&] { m_database.run("DELETE FROM followed WHERE id = ?", id); });
    m_waiting.removeAll(id);
    if (m_current == id && m_process) {
        Background::abandon(std::move(m_process));
        m_current = 0;
    }
    emit countChanged();
    next();
}

void Playlists::setFolder(int row, const QString &folder)
{
    if (row >= 0 && row < count()) {
        m_items[row].folder = folder;
        store(m_items[row]);
        changed(m_items[row]);
    }
}

void Playlists::check(int row)
{
    if (row >= 0 && row < count()) {
        request(m_items[row].id);
    }
}

void Playlists::checkAll()
{
    for (const Item &item : m_items) {
        request(item.id);
    }
}

// --- work -----------------------------------------------------------------------------------

void Playlists::request(qint64 id)
{
    if (m_current != id && !m_waiting.contains(id)) {
        m_waiting.append(id);
        changed(*find(id));
        next();
    }
}

// One after another, there is no hurry.
void Playlists::next()
{
    // Only a library that has been read can tell what is there already. It calls when it is ready.
    while (m_current == 0 && !m_waiting.isEmpty() && m_library.isAvailable() && !m_library.isScanning()) {
        Item &item = *find(m_waiting.takeFirst());
        if (!Downloads::isAvailable()) {
            item.error = YtDlp::missing();
            changed(item);
            continue;
        }
        m_current = item.id;
        m_process = std::make_unique<QProcess>();
        connect(m_process.get(), &QProcess::finished, this, &Playlists::finish);
        connect(m_process.get(), &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                finish();
            }
        });
        changed(item);
        // YouTube does not let a playlist have more songs than that.
        YtDlp::start(*m_process, {QStringLiteral("--flat-playlist"), QStringLiteral("-J"), QStringLiteral("-I"), QStringLiteral(":5000"), QStringLiteral("--"), item.link});
    }
    emit checkingChanged();
}

void Playlists::finish()
{
    const QByteArray output = m_process->readAllStandardOutput();
    const QByteArray errors = m_process->readAllStandardError();
    Background::abandon(std::move(m_process));
    // A long playlist makes a long text, and the window should not wait for it.
    QtConcurrent::run([output] { return QJsonDocument::fromJson(output.trimmed()).object(); }).then(this, [this, errors, id = m_current](const QJsonObject &info) {
        looked(id, info, errors);
    });
}

void Playlists::looked(qint64 id, const QJsonObject &info, const QByteArray &errors)
{
    m_current = 0;
    if (Item *item = find(id)) {
        if (info.value(u"_type").toString() == u"playlist") {
            item->error.clear();
            item->name = Downloads::nameOf(info);
            if (!item->folder) {
                item->folder = Downloads::folderFor(info, m_settings.downloadFolder());
            }
            const Downloads::Answer answer = m_downloads.addSongs({item->link, *item->folder, item->settled, item->whole}, info);
            settle(*item, answer.settled);
            item->news = answer.fresh > 0 ? tr("new songs: %1").arg(answer.fresh) : tr("nothing new");
            item->checked = QDateTime::currentMSecsSinceEpoch();
            store(*item);
        } else {
            item->error = info.isEmpty() ? YtDlp::explain(errors) : tr("This link does not lead to a playlist");
        }
        changed(*item);
    }
    next();
}

} // namespace Puls
