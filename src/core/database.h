#pragma once

#include <QElapsedTimer>
#include <QString>

#include <functional>
#include <memory>
#include <stdexcept>
#include <tuple>
#include <utility>

struct sqlite3;
struct sqlite3_stmt;

namespace Puls
{

struct DatabaseError : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

class Statement
{
public:
    Statement(sqlite3 *database, const char *sql);
    ~Statement();
    Statement(Statement &&other) noexcept;
    Statement(const Statement &) = delete;
    Statement &operator=(const Statement &) = delete;
    Statement &operator=(Statement &&) = delete;

    template<typename... Values>
    Statement &bind(const Values &...values)
    {
        reset();
        [[maybe_unused]] int index = 0;
        (bindOne(++index, values), ...);
        return *this;
    }

    bool step(); // true while there is a row to read
    void run() { while (step()) { } }

    qint64 integer(int column) const;
    double real(int column) const;
    QString text(int column) const;
    bool isNull(int column) const;

private:
    void reset();
    void bindOne(int index, qint64 value);
    void bindOne(int index, int value) { bindOne(index, static_cast<qint64>(value)); }
    void bindOne(int index, bool value) { bindOne(index, static_cast<qint64>(value)); }
    void bindOne(int index, double value);
    void bindOne(int index, float value) { bindOne(index, static_cast<double>(value)); }
    void bindOne(int index, const QString &value);
    void bindOne(int index, std::nullptr_t);

    sqlite3 *m_database;
    sqlite3_stmt *m_statement = nullptr;
};

// One SQLite connection; use each one from a single thread.
class Database
{
public:
    explicit Database(const QString &file);
    ~Database();
    Database(const Database &) = delete;
    Database &operator=(const Database &) = delete;

    Statement prepare(const char *sql) { return Statement(m_database, sql); }
    template<typename... Values>
    void run(const char *sql, const Values &...values)
    {
        prepare(sql).bind(values...).run();
    }
    void script(const char *sql);
    qint64 lastInsertId() const;
    QString file() const { return m_file; }

    // Does the work and says whether the database has let it. A full or broken disk is reported, but
    // it is no reason to end the program: the music plays without it, too.
    template<typename Work>
    bool attempt(const Work &work)
    {
        try {
            work();
            return true;
        } catch (const DatabaseError &error) {
            report(error);
            return false;
        }
    }
    std::function<void(const QString &reason)> onTrouble; // is called once in a while, not every time

    class Transaction
    {
    public:
        explicit Transaction(Database &database)
            : m_database(database)
        {
            m_database.script("BEGIN IMMEDIATE");
        }
        ~Transaction();
        void commit();
        Transaction(const Transaction &) = delete;
        Transaction &operator=(const Transaction &) = delete;

    private:
        Database &m_database;
        bool m_open = true;
    };

private:
    void migrate();
    void report(const DatabaseError &error);

    QString m_file;
    QElapsedTimer m_reported;
    sqlite3 *m_database = nullptr;
};

} // namespace Puls
