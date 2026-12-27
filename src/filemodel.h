#pragma once

#include <QAbstractListModel>
#include <QDate>
#include <QDateTime>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVector>
#include <atomic>
#include <memory>
#include <QtQml/qqmlregistration.h>

struct FileEntry {
    QString name;
    QString path;
    QString suffix;      // lower-case, without dot
    QString special;     // "home", "downloads", ... for XDG folders
    QString origPath;    // trash only: where it was deleted from
    QString location;    // search results: the folder it's in
    QString snippet;     // content search: the matching line
    qint64 deleted = 0;  // trash only: deletion time (ms)
    qint64 size = 0;
    qint64 mtime = 0;    // ms since epoch
    int childCount = -1; // folders only; -1 = unknown/unreadable
    int group = 0;       // see FileModel::groupBy; in the order the groups are shown
    bool isDir = false;
    bool isLink = false;
    bool isHidden = false;
    bool isExec = false;

    bool sameData(const FileEntry &o) const {
        return size == o.size && mtime == o.mtime && childCount == o.childCount
            && isDir == o.isDir && isLink == o.isLink && isExec == o.isExec;
    }
};

Q_DECLARE_TYPEINFO(FileEntry, Q_RELOCATABLE_TYPE); // a row in or out of a big list moves the rest at once

// "Today", "Last week" ... as seen from `now`, newest first.
class DateGroups
{
public:
    DateGroups() = default;
    DateGroups(const QDateTime &now, Qt::DayOfWeek weekStart);
    int of(qint64 ms) const;
    QString label(int group) const;
    QDate day() const { return m_day; }

private:
    QDate m_day;
    QList<qint64> m_from; // where each of the named groups starts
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
    // Headings: groups come before the sort order, which applies inside each of them.
    Q_PROPERTY(int groupBy READ groupBy WRITE setGroupBy NOTIFY groupByChanged)
    // [{ label, first, count }], in order and without gaps; empty when not grouped
    Q_PROPERTY(QVariantList groups READ groups NOTIFY groupsChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY countChanged)
    // Hidden items that would show with Ctrl+H (and pass the picker's filters).
    Q_PROPERTY(int hiddenMatching READ hiddenMatching NOTIFY countChanged)
    Q_PROPERTY(int selectionCount READ selectionCount NOTIFY selectionChanged)
    Q_PROPERTY(qint64 selectedSize READ selectedSize NOTIFY selectionChanged)
    Q_PROPERTY(int selectedFolders READ selectedFolders NOTIFY selectionChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY historyChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY historyChanged)
    Q_PROPERTY(bool canGoUp READ canGoUp NOTIFY pathChanged)
    Q_PROPERTY(bool isTrash READ isTrash NOTIFY pathChanged)
    // The recent files page
    Q_PROPERTY(bool isRecent READ isRecent NOTIFY pathChanged)
    // Search results or recent files: items from many folders, nothing can be put "here".
    Q_PROPERTY(bool isGathered READ isGathered NOTIFY gatheredChanged)
    // Search mode: the list shows results from the current folder and below.
    Q_PROPERTY(bool isSearch READ isSearch NOTIFY searchChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchChanged)
    Q_PROPERTY(bool searchLimitHit READ searchLimitHit NOTIFY searchChanged)
    Q_PROPERTY(int searchedFolders READ searchedFolders NOTIFY searchChanged)
    // File picker: opening files hands them back (fileActivated) instead of launching
    // apps; `pickPatterns` (globs like "*.png" and MIME types like "image/*") limit which
    // files show; `dirsOnly` shows folders only. Folders always show.
    Q_PROPERTY(bool pickMode READ pickMode WRITE setPickMode NOTIFY pickChanged)
    Q_PROPERTY(QStringList pickPatterns READ pickPatterns WRITE setPickPatterns NOTIFY pickChanged)
    Q_PROPERTY(bool dirsOnly READ dirsOnly WRITE setDirsOnly NOTIFY pickChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        PathRole, SuffixRole, SpecialRole, SizeRole, ModifiedRole,
        ChildCountRole, IsDirRole, IsLinkRole, IsHiddenRole, IsExecRole, SelectedRole, IsCutRole, OriginalPathRole, DeletedRole, LocationRole, SnippetRole
    };
    Q_ENUM(Roles)

    enum SortKey { SortName = 0, SortSize, SortModified, SortType };
    Q_ENUM(SortKey)

    enum GroupBy { GroupNone = 0, GroupDate, GroupType };
    Q_ENUM(GroupBy)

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
    int groupBy() const { return m_groupBy; }
    QVariantList groups() const { return m_groups; }
    const FileEntry *entry(int row) const { return row >= 0 && row < m_visible.size() ? &m_visible.at(row) : nullptr; }
    bool isCut(const QString &path) const { return m_cut.contains(path); }
    bool loading() const { return m_loading; }
    QString error() const { return m_error; }
    int count() const { return m_visible.size(); }
    int totalCount() const { return m_all.size(); }
    int hiddenMatching() const
    {
        int n = 0;
        for (const FileEntry &e : m_all)
            n += e.isHidden && passesPick(e);
        return n;
    }
    int selectionCount() const { return m_selected.size(); }
    qint64 selectedSize() const;
    int selectedFolders() const;
    bool canGoBack() const { return !m_back.isEmpty(); }
    bool canGoForward() const { return !m_forward.isEmpty(); }
    bool canGoUp() const;
    bool isTrash() const { return m_path.startsWith(QLatin1String("trash:")); }
    bool isRecent() const { return m_path.startsWith(QLatin1String("recent:")); }
    bool isGathered() const { return m_searchMode || isRecent(); }
    bool isSearch() const { return m_searchMode; }
    bool searching() const { return m_searchRunning; }
    bool searchLimitHit() const { return m_searchLimitHit; }
    int searchedFolders() const { return m_searchedFolders; }

    // opts: query, contents (bool), kind ("", folder, image, audio, video, document,
    // archive, code), minSize (bytes), maxAgeDays (0 = any), recursive (default true)
    Q_INVOKABLE void search(const QVariantMap &opts);
    Q_INVOKABLE void endSearch();
    // After file operations in search mode: drop results that no longer exist,
    // or follow a rename.
    Q_INVOKABLE void pruneMissing();
    Q_INVOKABLE void renamedInPlace(const QString &oldPath, const QString &newPath);

    void setShowHidden(bool v);
    void setFilter(const QString &f);
    void setSortKey(int k);
    void setSortAscending(bool a);
    void setGroupBy(int g);
    bool pickMode() const { return m_pickMode; }
    void setPickMode(bool v);
    QStringList pickPatterns() const { return m_pickPatterns; }
    void setPickPatterns(const QStringList &p);
    bool dirsOnly() const { return m_dirsOnly; }
    void setDirsOnly(bool v);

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
    // Selection box: remember the selection at the start, then each update replaces
    // the box's part (added to the starting selection when `additive`).
    Q_INVOKABLE void beginBandSelect(bool additive);
    Q_INVOKABLE void bandSelect(int firstRow, int lastRow, const QVariantList &rows);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE bool isSelected(int index) const;
    Q_INVOKABLE QStringList selectedPaths() const;
    Q_INVOKABLE int firstSelectedIndex() const;
    Q_INVOKABLE int anchorIndex() const { return m_anchor; }
    Q_INVOKABLE QVariantMap get(int index) const;
    // Type-ahead: first entry (after `from`, wrapping) whose name starts with `prefix`.
    Q_INVOKABLE int indexOfPrefix(const QString &prefix, int from) const;
    Q_INVOKABLE int indexOfPath(const QString &path) const;
    // Every name shown, in order (the command palette searches these).
    Q_INVOKABLE QStringList names() const;

    // Paths currently cut to the clipboard (drawn dimmed).
    Q_INVOKABLE void setCutPaths(const QStringList &paths);
    // Select these paths as soon as they appear (after a paste, new folder ...).
    // With `rename`, the first one is opened for renaming.
    Q_INVOKABLE void selectWhenReady(const QStringList &paths, bool rename);

signals:
    void pathChanged();
    void gatheredChanged();
    void showHiddenChanged();
    void filterChanged();
    void sortChanged();
    void groupByChanged();
    void groupsChanged();
    void loadingChanged();
    void errorChanged();
    void countChanged();
    void selectionChanged();
    void historyChanged();
    // Emitted after a load so the view can scroll to / focus an entry.
    void revealIndex(int index);
    // Emitted when a folder was swapped in (not on in-place refreshes).
    void folderLoaded();
    void searchChanged();
    void renameRequested(int index);
    // The visible list was swapped in whole (hidden toggle, filter). `animate`
    // asks the view to replay its entry animation.
    void viewReset(bool animate);
    void pickChanged();
    // Picker: these files were opened (double-click, Enter).
    void fileActivated(const QStringList &paths);
    // No app is set up for these files: ask which one to use.
    void openWithRequested(const QStringList &paths);

private:
    void load(const QString &path, bool inPlace);
    void onListingReady();
    QVector<FileEntry> buildVisible();
    void updateGroups();
    bool passesPick(const FileEntry &e) const;
    void openFiles(const QStringList &paths);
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
    QSet<QString> m_bandBase;

    bool m_searchMode = false;
    bool m_searchRunning = false;
    bool m_searchLimitHit = false;
    int m_searchedFolders = 0;
    QVariantMap m_lastSearch;
    std::shared_ptr<std::atomic<int>> m_searchToken = std::make_shared<std::atomic<int>>(0);
    QFuture<void> m_searchFuture;
    void stopSearch();
    void applySearchBatch(int token, const QVector<FileEntry> &batch, int folders, bool done, bool limit);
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
    bool m_pickMode = false;
    bool m_dirsOnly = false;
    QStringList m_pickPatterns;
    QList<QRegularExpression> m_pickGlobs;
    QStringList m_pickMimes;
    int m_sortKey = SortName;
    bool m_sortAscending = true;
    int m_groupBy = GroupNone;
    DateGroups m_dates;
    QVariantList m_groups;
    QTimer m_midnight; // "Today" is over
    bool m_loading = false;
    QString m_error;

    int m_generation = 0;
    bool m_pendingInPlace = false;
    QFutureWatcher<DirListing> m_watcher;
    QFileSystemWatcher m_fsWatcher;
    QTimer m_refreshDebounce;
};

// One row of a FileModel, for views that aren't a ListView or GridView: point it at
// another row and everything follows.
class FileRef : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(FileModel *model READ model WRITE setModel NOTIFY modelChanged)
    Q_PROPERTY(int row READ row WRITE setRow NOTIFY rowChanged)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString filePath READ filePath NOTIFY changed)
    Q_PROPERTY(QString suffix READ suffix NOTIFY changed)
    Q_PROPERTY(QString special READ special NOTIFY changed)
    Q_PROPERTY(bool isDir READ isDir NOTIFY changed)
    Q_PROPERTY(bool isLink READ isLink NOTIFY changed)
    Q_PROPERTY(bool isHidden READ isHidden NOTIFY changed)
    Q_PROPERTY(bool isExec READ isExec NOTIFY changed)
    Q_PROPERTY(double size READ size NOTIFY changed)
    Q_PROPERTY(double modified READ modified NOTIFY changed)
    Q_PROPERTY(int childCount READ childCount NOTIFY changed)
    Q_PROPERTY(QString originalPath READ originalPath NOTIFY changed)
    Q_PROPERTY(QString location READ location NOTIFY changed)
    Q_PROPERTY(bool selected READ selected NOTIFY stateChanged)
    Q_PROPERTY(bool isCut READ isCut NOTIFY stateChanged)

public:
    using QObject::QObject;

    FileModel *model() const { return m_model; }
    void setModel(FileModel *m);
    int row() const { return m_row; }
    void setRow(int r);

    QString name() const { return entry().name; }
    QString filePath() const { return entry().path; }
    QString suffix() const { return entry().suffix; }
    QString special() const { return entry().special; }
    bool isDir() const { return entry().isDir; }
    bool isLink() const { return entry().isLink; }
    bool isHidden() const { return entry().isHidden; }
    bool isExec() const { return entry().isExec; }
    double size() const { return double(entry().size); }
    double modified() const { return double(entry().mtime); }
    int childCount() const { return entry().childCount; }
    QString originalPath() const { return entry().origPath; }
    QString location() const { return entry().location; }
    bool selected() const { return m_model && m_model->isSelected(m_row); }
    bool isCut() const { return m_model && m_model->isCut(entry().path); }

signals:
    void modelChanged();
    void rowChanged();
    void changed();
    void stateChanged();

private:
    const FileEntry &entry() const;
    void all() { emit changed(); emit stateChanged(); }

    QPointer<FileModel> m_model;
    int m_row = -1;
};
