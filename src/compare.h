#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QSet>
#include <QThreadPool>
#include <QVariant>
#include <QtQml/qqmlregistration.h>
#include <atomic>
#include <memory>

// What differs between two folders and everything in them. The rows are the differences;
// a folder that's only on one side is one row.
//
// Files count as the same when their size and date are. Dates may be 2 seconds apart, which is
// as exact as USB sticks (FAT) keep them. With `contents`, files of the same size are read:
// then the date says nothing, only which one is newer if they differ.
class FolderCompare : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active NOTIFY changed)      // a comparison is on (or running)
    Q_PROPERTY(bool running READ running NOTIFY progressed)
    Q_PROPERTY(QString left READ left NOTIFY changed)
    Q_PROPERTY(QString right READ right NOTIFY changed)
    Q_PROPERTY(bool contents READ contents NOTIFY changed)
    Q_PROPERTY(QString phase READ phase NOTIFY progressed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(double same READ same NOTIFY changed)        // files that are
    // { onlyLeft, onlyRight, newerLeft, newerRight, different }
    Q_PROPERTY(QVariantMap totals READ totals NOTIFY changed)
    Q_PROPERTY(int unreadable READ unreadable NOTIFY changed)
    // Where the ticked rows go: "right", "left" or "both" (the newer one wins)
    Q_PROPERTY(QString direction READ direction WRITE setDirection NOTIFY ticksChanged)
    // { count, bytes, replaced, removed }
    Q_PROPERTY(QVariantMap ticked READ ticked NOTIFY ticksChanged)
    // Counts up when what mark() gives may have changed.
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    enum State { OnlyLeft, OnlyRight, NewerLeft, NewerRight, Different };
    enum Roles { NameRole = Qt::UserRole + 1, FolderRole, RelRole, StateRole, IsDirRole, FilesRole,
                 LeftSizeRole, LeftTimeRole, RightSizeRole, RightTimeRole, ActionRole, RiskyRole, CheckedRole };

    explicit FolderCompare(QObject *parent = nullptr);
    ~FolderCompare() override;

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool active() const { return !m_left.isEmpty(); }
    bool running() const { return m_running; }
    QString left() const { return m_left; }
    QString right() const { return m_right; }
    bool contents() const { return m_contents; }
    QString phase() const { return m_phase; }
    int count() const { return int(m_rows.size()); }
    double same() const { return double(m_same); }
    QVariantMap totals() const;
    int unreadable() const { return m_unreadable; }
    QString direction() const { return m_direction; }
    void setDirection(const QString &d);
    QVariantMap ticked() const;
    int revision() const { return m_revision; }

    // Why it can't be done, or "".
    Q_INVOKABLE QString start(const QString &left, const QString &right, bool contents, bool hidden);
    // The same again, after something changed. Shows the old result until there's a new one.
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void stop();
    // How something in either folder compares: "only", "newer", "older", "differs", "inside" (a
    // folder with differences in it) or "".
    Q_INVOKABLE QString mark(const QString &path) const;
    // The same place on the other side, or "" for places outside. It may not exist.
    Q_INVOKABLE QString counterpart(const QString &path) const;

    Q_INVOKABLE void toggle(int row);
    // "all", "none", or "usual": all but those that would lose something newer or unclear.
    Q_INVOKABLE void tick(const QString &which);
    // What to do for the ticked rows: { pairs: [[from, to]], extras: [paths], skipped }.
    // Left out is what no longer is as it was compared.
    Q_INVOKABLE QVariantMap plan() const;

    struct Side {
        qint64 size = -1;       // -1: not there
        qint64 mtime = 0;       // ns
        bool isDir = false;
    };
    struct Row {
        QString rel;
        State state = Different;
        Side left, right;
        qint64 files = 1;       // in a folder that's only on one side
        bool checked = false;
    };

signals:
    void changed();
    void progressed();
    void ticksChanged();

private:
    struct Action {
        enum Kind { None, CopyRight, CopyLeft, RemoveLeft, RemoveRight } kind = None;
        bool risky = false; // not ticked by itself
    };
    Action actionFor(const Row &r) const;
    void run();
    void halt();

    QString m_left, m_right;
    bool m_contents = false, m_hidden = false;
    bool m_running = false;
    QString m_phase;
    QList<Row> m_rows;
    QHash<QString, int> m_index;  // rel -> row
    QSet<QString> m_inside;       // folders with differences below them
    qint64 m_same = 0;
    int m_unreadable = 0;
    QString m_direction = QStringLiteral("right");
    int m_revision = 0;
    int m_generation = 0;
    std::shared_ptr<std::atomic_bool> m_stop;
    QThreadPool m_pool;
};
