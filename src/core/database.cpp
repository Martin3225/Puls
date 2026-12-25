#include "database.h"

#include <QCoreApplication>

#include <sqlite3.h>

namespace Puls
{
namespace
{

constexpr qint64 kReportEveryMs = 10 * 60'000;

struct Text
{
    Q_DECLARE_TR_FUNCTIONS(Database)
};

[[noreturn]] void fail(sqlite3 *database)
{
    switch (sqlite3_errcode(database)) {
    case SQLITE_FULL:
        throw DatabaseError(Text::tr("the disk is full").toStdString());
    case SQLITE_READONLY:
        throw DatabaseError(Text::tr("the file is read-only").toStdString());
    case SQLITE_BUSY:
        throw DatabaseError(Text::tr("another program is using it").toStdString());
    case SQLITE_IOERR:
        throw DatabaseError(Text::tr("the disk reports an error").toStdString());
    case SQLITE_CANTOPEN:
        throw DatabaseError(Text::tr("the file cannot be opened").toStdString());
    case SQLITE_CORRUPT:
    case SQLITE_NOTADB:
        throw DatabaseError(Text::tr("the file is damaged").toStdString());
    default:
        throw DatabaseError(sqlite3_errmsg(database));
    }
}

// Tracks are never deleted, only marked as missing, so the statistics keep their history even
// when a file is gone or the disk is not mounted. `edited` says when the tags were last changed
// here, in milliseconds. A size of 0 makes the next scan read the tags again.
constexpr const char *kSchema1 = R"(
CREATE TABLE tracks (
    id INTEGER PRIMARY KEY,
    path TEXT NOT NULL UNIQUE,
    size INTEGER NOT NULL,
    mtime INTEGER NOT NULL,
    title TEXT NOT NULL DEFAULT '',
    artist TEXT NOT NULL DEFAULT '',
    album TEXT NOT NULL DEFAULT '',
    album_artist TEXT NOT NULL DEFAULT '',
    genre TEXT NOT NULL DEFAULT '',
    year INTEGER NOT NULL DEFAULT 0,
    track_number INTEGER NOT NULL DEFAULT 0,
    link TEXT NOT NULL DEFAULT '',
    youtube_id TEXT NOT NULL DEFAULT '',
    duration INTEGER NOT NULL DEFAULT 0,
    bitrate INTEGER NOT NULL DEFAULT 0,
    sample_rate INTEGER NOT NULL DEFAULT 0,
    codec TEXT NOT NULL DEFAULT '',
    has_cover INTEGER NOT NULL DEFAULT 0,
    missing INTEGER NOT NULL DEFAULT 0,
    edited INTEGER NOT NULL DEFAULT 0,
    rating INTEGER NOT NULL DEFAULT 0,
    favorite INTEGER NOT NULL DEFAULT 0,
    moods TEXT NOT NULL DEFAULT '',
    analysis INTEGER NOT NULL DEFAULT 0,
    loudness REAL NOT NULL DEFAULT 0,
    peak REAL NOT NULL DEFAULT 0,
    energy REAL NOT NULL DEFAULT 0,
    brightness REAL NOT NULL DEFAULT 0,
    tempo REAL NOT NULL DEFAULT 0
);
CREATE INDEX tracks_youtube ON tracks(youtube_id);

CREATE TABLE plays (
    id INTEGER PRIMARY KEY,
    track INTEGER NOT NULL REFERENCES tracks(id),
    started INTEGER NOT NULL,
    heard INTEGER NOT NULL,
    complete INTEGER NOT NULL
);
CREATE INDEX plays_started ON plays(started);
CREATE INDEX plays_track ON plays(track);

CREATE TABLE playlists (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL,
    rules TEXT NOT NULL DEFAULT '',
    created INTEGER NOT NULL
);
CREATE TABLE playlist_tracks (
    playlist INTEGER NOT NULL REFERENCES playlists(id) ON DELETE CASCADE,
    position INTEGER NOT NULL,
    track INTEGER NOT NULL REFERENCES tracks(id),
    PRIMARY KEY (playlist, position)
) WITHOUT ROWID;

CREATE TABLE synced (
    place TEXT NOT NULL,
    name TEXT NOT NULL,
    size INTEGER NOT NULL,
    mtime INTEGER NOT NULL,
    phone_mtime INTEGER NOT NULL,
    edited INTEGER NOT NULL,
    PRIMARY KEY (place, name)
) WITHOUT ROWID;
)";

// Playlists from the internet that the library follows. The folder is NULL until the first look says
// how the playlist is called. `followed_songs` have had their turn, so what the user deletes stays deleted.
constexpr const char *kSchema2 = R"(
CREATE TABLE followed (
    id INTEGER PRIMARY KEY,
    link TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL DEFAULT '',
    folder TEXT,
    whole INTEGER NOT NULL DEFAULT 0,
    checked INTEGER NOT NULL DEFAULT 0
);
CREATE TABLE followed_songs (
    playlist INTEGER NOT NULL REFERENCES followed(id) ON DELETE CASCADE,
    song TEXT NOT NULL,
    PRIMARY KEY (playlist, song)
) WITHOUT ROWID;
)";

} // namespace

Statement::Statement(sqlite3 *database, const char *sql)
    : m_database(database)
{
    if (sqlite3_prepare_v2(database, sql, -1, &m_statement, nullptr) != SQLITE_OK) {
        fail(database);
    }
}

Statement::~Statement()
{
    sqlite3_finalize(m_statement);
}

Statement::Statement(Statement &&other) noexcept
    : m_database(other.m_database)
    , m_statement(std::exchange(other.m_statement, nullptr))
{
}

void Statement::reset()
{
    sqlite3_reset(m_statement);
    sqlite3_clear_bindings(m_statement);
}

bool Statement::step()
{
    switch (sqlite3_step(m_statement)) {
    case SQLITE_ROW:
        return true;
    case SQLITE_DONE:
        return false;
    default:
        fail(m_database);
    }
}

void Statement::bindOne(int index, qint64 value)
{
    sqlite3_bind_int64(m_statement, index, value);
}

void Statement::bindOne(int index, double value)
{
    sqlite3_bind_double(m_statement, index, value);
}

void Statement::bindOne(int index, const QString &value)
{
    const QByteArray utf8 = value.toUtf8();
    sqlite3_bind_text(m_statement, index, utf8.constData(), static_cast<int>(utf8.size()), SQLITE_TRANSIENT);
}

void Statement::bindOne(int index, std::nullptr_t)
{
    sqlite3_bind_null(m_statement, index);
}

qint64 Statement::integer(int column) const
{
    return sqlite3_column_int64(m_statement, column);
}

double Statement::real(int column) const
{
    return sqlite3_column_double(m_statement, column);
}

QString Statement::text(int column) const
{
    return QString::fromUtf8(reinterpret_cast<const char *>(sqlite3_column_text(m_statement, column)),
                             sqlite3_column_bytes(m_statement, column));
}

bool Statement::isNull(int column) const
{
    return sqlite3_column_type(m_statement, column) == SQLITE_NULL;
}

Database::Database(const QString &file)
    : m_file(file)
{
    try {
        if (sqlite3_open(file.toUtf8().constData(), &m_database) != SQLITE_OK) {
            fail(m_database);
        }
        sqlite3_busy_timeout(m_database, 5000);
        script("PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA foreign_keys=ON;");
        migrate();
    } catch (const DatabaseError &) {
        sqlite3_close(m_database);
        throw;
    }
}

Database::~Database()
{
    sqlite3_close(m_database);
}

void Database::script(const char *sql)
{
    if (sqlite3_exec(m_database, sql, nullptr, nullptr, nullptr) != SQLITE_OK) {
        fail(m_database);
    }
}

void Database::report(const DatabaseError &error)
{
    qWarning("database: %s", error.what());
    if (onTrouble && (!m_reported.isValid() || m_reported.hasExpired(kReportEveryMs))) {
        m_reported.start();
        onTrouble(QString::fromUtf8(error.what()));
    }
}

qint64 Database::lastInsertId() const
{
    return sqlite3_last_insert_rowid(m_database);
}

void Database::migrate()
{
    const auto version = [this] {
        Statement query = prepare("PRAGMA user_version");
        query.step();
        return query.integer(0);
    };
    if (version() >= 2) {
        return;
    }
    Transaction transaction(*this);
    if (version() < 1) {
        script(kSchema1);
    }
    if (version() < 2) {
        script(kSchema2);
        script("PRAGMA user_version=2");
    }
    transaction.commit();
}

Database::Transaction::~Transaction()
{
    if (m_open) {
        sqlite3_exec(m_database.m_database, "ROLLBACK", nullptr, nullptr, nullptr);
    }
}

void Database::Transaction::commit()
{
    m_database.script("COMMIT");
    m_open = false;
}

} // namespace Puls
