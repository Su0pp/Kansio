#pragma once

#include <QAbstractListModel>
#include <QDateTime>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QSet>
#include <QTimer>
#include <QVector>
#include <QtQml/qqmlregistration.h>

struct FileEntry {
    QString name;
    QString path;
    QString suffix;      // lower-case, without dot
    QString special;     // "home", "downloads", ... for XDG folders
    QString origPath;    // trash only: where it was deleted from
    qint64 deleted = 0;  // trash only: deletion time (ms)
    qint64 size = 0;
    qint64 mtime = 0;    // ms since epoch
    int childCount = -1; // folders only; -1 = unknown/unreadable
    bool isDir = false;
    bool isLink = false;
    bool isHidden = false;
    bool isExec = false;

    bool sameData(const FileEntry &o) const {
        return size == o.size && mtime == o.mtime && childCount == o.childCount
            && isDir == o.isDir && isLink == o.isLink && isExec == o.isExec;
    }
};

struct DirListing {
    QString path;
    QVector<FileEntry> entries;
    QString error;
    int generation = 0;
};

class FileModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QString path READ path WRITE navigate NOTIFY pathChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY showHiddenChanged)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(int sortKey READ sortKey WRITE setSortKey NOTIFY sortChanged)
    Q_PROPERTY(bool sortAscending READ sortAscending WRITE setSortAscending NOTIFY sortChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY countChanged)
    Q_PROPERTY(int selectionCount READ selectionCount NOTIFY selectionChanged)
    Q_PROPERTY(qint64 selectedSize READ selectedSize NOTIFY selectionChanged)
    Q_PROPERTY(int selectedFolders READ selectedFolders NOTIFY selectionChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY historyChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY historyChanged)
    Q_PROPERTY(bool canGoUp READ canGoUp NOTIFY pathChanged)
    Q_PROPERTY(bool isTrash READ isTrash NOTIFY pathChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        PathRole, SuffixRole, SpecialRole, SizeRole, ModifiedRole,
        ChildCountRole, IsDirRole, IsLinkRole, IsHiddenRole, IsExecRole, SelectedRole, IsCutRole, OriginalPathRole, DeletedRole
    };
    Q_ENUM(Roles)

    enum SortKey { SortName = 0, SortSize, SortModified, SortType };
    Q_ENUM(SortKey)

    enum SelectMode { Replace = 0, Toggle, Range, RangeAdd };
    Q_ENUM(SelectMode)

    explicit FileModel(QObject *parent = nullptr);
    ~FileModel() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString path() const { return m_path; }
    bool showHidden() const { return m_showHidden; }
    QString filter() const { return m_filter; }
    int sortKey() const { return m_sortKey; }
    bool sortAscending() const { return m_sortAscending; }
    bool loading() const { return m_loading; }
    QString error() const { return m_error; }
    int count() const { return m_visible.size(); }
    int totalCount() const { return m_all.size(); }
    int selectionCount() const { return m_selected.size(); }
    qint64 selectedSize() const;
    int selectedFolders() const;
    bool canGoBack() const { return !m_back.isEmpty(); }
    bool canGoForward() const { return !m_forward.isEmpty(); }
    bool canGoUp() const;
    bool isTrash() const { return m_path.startsWith(QLatin1String("trash:")); }

    void setShowHidden(bool v);
    void setFilter(const QString &f);
    void setSortKey(int k);
    void setSortAscending(bool a);

    Q_INVOKABLE void navigate(const QString &path);
    Q_INVOKABLE void back();
    Q_INVOKABLE void forward();
    Q_INVOKABLE void up();
    Q_INVOKABLE void refresh();

    // Opens the entry at `index`: folders are entered, files go to the default app.
    Q_INVOKABLE void activate(int index);
    // Opens every selected entry (or enters the folder if exactly one folder is selected).
    Q_INVOKABLE void activateSelection();

    Q_INVOKABLE void select(int index, int mode);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE bool isSelected(int index) const;
    Q_INVOKABLE QStringList selectedPaths() const;
    Q_INVOKABLE int firstSelectedIndex() const;
    Q_INVOKABLE int anchorIndex() const { return m_anchor; }
    Q_INVOKABLE QVariantMap get(int index) const;
    // Type-ahead: first entry (after `from`, wrapping) whose name starts with `prefix`.
    Q_INVOKABLE int indexOfPrefix(const QString &prefix, int from) const;
    Q_INVOKABLE int indexOfPath(const QString &path) const;

    // Paths currently cut to the clipboard (drawn dimmed).
    Q_INVOKABLE void setCutPaths(const QStringList &paths);
    // Select these paths as soon as they appear (after a paste, new folder ...).
    // With `rename`, the first one is opened for renaming.
    Q_INVOKABLE void selectWhenReady(const QStringList &paths, bool rename);

signals:
    void pathChanged();
    void showHiddenChanged();
    void filterChanged();
    void sortChanged();
    void loadingChanged();
    void errorChanged();
    void countChanged();
    void selectionChanged();
    void historyChanged();
    // Emitted after a load so the view can scroll to / focus an entry.
    void revealIndex(int index);
    // Emitted when a folder was swapped in (not on in-place refreshes).
    void folderLoaded();
    void renameRequested(int index);
    // The visible list was swapped in whole (hidden toggle, filter). `animate`
    // asks the view to replay its entry animation.
    void viewReset(bool animate);

private:
    void load(const QString &path, bool inPlace);
    void onListingReady();
    QVector<FileEntry> buildVisible() const;
    void resetVisible();
    void mergeVisible();
    bool lessThan(const FileEntry &a, const FileEntry &b) const;
    void setLoading(bool v);
    void setError(const QString &e);
    void pruneSelection();
    void emitSelectionRoles();
    void watch(const QString &path);

    QString m_path;
    QVector<FileEntry> m_all;
    QVector<FileEntry> m_visible;
    QSet<QString> m_selected;
    QSet<QString> m_cut;
    QStringList m_pendingSelect;
    bool m_pendingRename = false;
    QTimer m_pendingExpiry;
    bool applyPendingSelection();
    int m_anchor = -1;
    QString m_revealName;

    QStringList m_back;
    QStringList m_forward;

    bool m_showHidden = false;
    QString m_filter;
    int m_sortKey = SortName;
    bool m_sortAscending = true;
    bool m_loading = false;
    QString m_error;

    int m_generation = 0;
    bool m_pendingInPlace = false;
    QFutureWatcher<DirListing> m_watcher;
    QFileSystemWatcher m_fsWatcher;
    QTimer m_refreshDebounce;
};
