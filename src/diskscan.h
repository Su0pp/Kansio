#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QThreadPool>
#include <QVariant>
#include <QtQml/qqmlregistration.h>
#include <atomic>
#include <memory>
#include <vector>

// A folder in the scanned tree. Only folders are kept (files are read again when a folder is
// looked at), so even a whole drive takes little memory.
struct UsageNode {
    QByteArray name;
    qint64 bytes = 0;      // on the drive, everything below included
    qint64 files = 0;
    UsageNode *parent = nullptr;
    std::vector<std::unique_ptr<UsageNode>> dirs;
};

// What takes up space in a folder.
//
// Sizes are what files take on the drive. A file with several names (hard links) counts once.
// Other drives mounted further down are left out; parts of the same btrfs drive are not.
class DiskUsage : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString path READ path NOTIFY changed)       // what was scanned
    Q_PROPERTY(bool running READ running NOTIFY progressed)
    Q_PROPERTY(double files READ files NOTIFY progressed)
    Q_PROPERTY(double bytes READ bytes NOTIFY progressed)
    Q_PROPERTY(QString current READ current NOTIFY progressed)
    Q_PROPERTY(int unreadable READ unreadable NOTIFY changed)
    // Counts up when what items() and tiles() give may have changed.
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    explicit DiskUsage(QObject *parent = nullptr);
    ~DiskUsage() override;

    QString path() const { return m_path; }
    bool running() const { return m_running; }
    double files() const { return double(m_files); }
    double bytes() const { return double(m_bytes); }
    QString current() const { return m_current; }
    int unreadable() const { return m_unreadable; }
    int revision() const { return m_revision; }

    Q_INVOKABLE void start(const QString &path);
    Q_INVOKABLE void cancel();
    // Also frees the tree.
    Q_INVOKABLE void clear();
    // What's in a scanned folder, biggest first: [{ name, path, size, share, isDir, files }].
    // Past the first few hundred, the rest is one entry without a path.
    Q_INVOKABLE QVariantList items(const QString &path);
    Q_INVOKABLE double sizeOf(const QString &path) const;
    // The same as a picture: rectangles filling w x h, each as large as its share, folders with
    // what's in them inside. [{ x, y, w, h, name, path, size, isDir, depth, holds }]
    Q_INVOKABLE QVariantList tiles(const QString &path, double w, double h);
    // Takes things that are gone off the count.
    Q_INVOKABLE void forgetMissing(const QStringList &paths);

signals:
    void changed();
    void progressed();
    void failed(const QString &error);

private:
    struct Scan;
    struct Item {
        QString name, path;
        qint64 size = 0, files = 0;
        bool isDir = false;
    };
    UsageNode *find(const QString &path) const;
    const QList<Item> &list(const QString &path);
    void halt();

    QString m_path;
    std::unique_ptr<UsageNode> m_root;
    QHash<QString, QList<Item>> m_lists; // folders looked at since the last change
    bool m_running = false;
    qint64 m_files = 0, m_bytes = 0;
    QString m_current;
    int m_unreadable = 0;
    int m_revision = 0;
    int m_generation = 0;
    std::shared_ptr<std::atomic_bool> m_stop;
    QThreadPool m_pool;
};

// Files with the same contents, in groups. Rows are groups' headers and their files in turn.
//
// Compared by size, then by the first and last 64 KiB, then by a BLAKE2b hash of everything.
// Names for the same file (hard links) aren't duplicates: removing one frees nothing.
class DuplicateFinder : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString path READ path NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY progressed)
    Q_PROPERTY(bool finished READ finished NOTIFY progressed)
    Q_PROPERTY(QString phase READ phase NOTIFY progressed)
    Q_PROPERTY(double progress READ progress NOTIFY progressed) // -1: not known yet
    Q_PROPERTY(int groups READ groups NOTIFY changed)
    Q_PROPERTY(double wasted READ wasted NOTIFY changed)        // what one copy each would free
    Q_PROPERTY(int checkedCount READ checkedCount NOTIFY changed)
    Q_PROPERTY(double checkedBytes READ checkedBytes NOTIFY changed)

public:
    enum Roles { HeaderRole = Qt::UserRole + 1, NameRole, PathRole, FolderRole, SizeRole, CopiesRole,
                 ModifiedRole, CheckedRole, LastRole };

    explicit DuplicateFinder(QObject *parent = nullptr);
    ~DuplicateFinder() override;

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString path() const { return m_path; }
    bool running() const { return m_running; }
    bool finished() const { return m_finished; }
    QString phase() const { return m_phase; }
    double progress() const { return m_progress; }
    int groups() const { return int(m_groups.size()); }
    double wasted() const;
    int checkedCount() const;
    double checkedBytes() const;

    Q_INVOKABLE void start(const QString &path, double minSize, bool hidden);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clear();
    // Ticks a file, unless it's the last one of its group that isn't: one copy always stays.
    Q_INVOKABLE bool toggle(int row);
    // Ticks all but one in every group: "oldest", "newest" or "shortest" (path) stays. "": none.
    Q_INVOKABLE void keep(const QString &which);
    // The ticked files, each checked again: it and a copy that stays must be as they were when
    // compared. Files that changed are left out.
    Q_INVOKABLE QStringList takeChecked();
    Q_INVOKABLE void forgetMissing();

    struct File {
        QString path;
        qint64 mtime = 0;       // ns, to notice changes
        quint64 dev = 0, ino = 0;
        bool checked = false;
    };
    struct Group {
        qint64 size = 0;
        QList<File> files;
    };

signals:
    void changed();
    void progressed();

private:
    void rebuild();
    void halt();

    QString m_path;
    QList<Group> m_groups;
    QList<std::pair<int, int>> m_rows; // group, file (-1: header)
    bool m_running = false, m_finished = false;
    QString m_phase;
    double m_progress = -1;
    int m_generation = 0;
    std::shared_ptr<std::atomic_bool> m_stop;
    QThreadPool m_pool;
};
