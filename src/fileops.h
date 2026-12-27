#pragma once

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QHash>
#include <QMutex>
#include <QObject>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <QVariant>
#include <QWaitCondition>
#include <QtQml/qqmlregistration.h>
#include <atomic>

struct TrashedItem {
    QString original;  // where it lived
    QString trashFile; // .../Trash/files/<name>
    QString infoFile;  // .../Trash/info/<name>.trashinfo
};

using PathPair = QPair<QString, QString>;

// One file operation, executed on a worker thread.
#ifdef KANSIO_TESTS
// Lets the tests (tests/) make things happen that otherwise need bad luck or big files.
namespace TestHooks {
inline std::atomic<int> slowMs{0};           // wait after every MiB copied
inline std::atomic<long long> bigJob{0};     // jobs this large take turns (0: as usual)
inline std::atomic<bool> noClone{false};     // always copy the data
inline std::atomic<bool> steady{false};      // as if to a USB drive
inline QString damage;                       // copies of files with this name come out wrong
}
#endif

class FileJob : public QObject
{
    Q_OBJECT
public:
    enum Kind { Copy, Move, MovePairs, Trash, Delete, Restore, Extract, Compress,
                Sync,   // `pairs`: each to its exact place, replacing; then `sources` to the trash
                Swap }; // `sources` to the trash, then `restoreItems` back
    // Conflict answers. Replace means "merge" when both sides are folders.
    enum Action { Ask = -1, Skip = 0, KeepBoth = 1, Replace = 2, CancelJob = 3 };

    FileJob(int id, Kind kind, QObject *parent = nullptr);

    void run();
    void cancel();
    void setPaused(bool on);
    void go(); // its turn has come (see turnWanted)
    void answerConflict(int action, bool applyAll);
    bool cancelled() const { return m_cancel.load(); }

    const int id;
    const Kind kind;
    QStringList sources;
    QString dest;
    QList<PathPair> pairs;           // MovePairs
    QList<TrashedItem> restoreItems; // Restore
    bool keepReplaced = false;       // Sync: replaced files go to the trash
    bool recordUndo = true;
    bool mayQueue = true;    // big jobs wait for others that use the same drives
    bool verify = false;     // read copies back and compare them with the original
    bool announce = false; // show a "done" message (explicit restores)

    // Archives
    QString archiveFormat;   // compress: zip, tar.gz, tar.zst, tar.xz, 7z
    QString archiveName;     // compress: name without extension
    QString passphrase;      // extract: for encrypted archives; compress: zip AES-256 / 7z AES-256
    bool hideNames = true;   // compress, 7z with a password: encrypt the file names too
    bool forceFolder = false; // extract: always into a new folder
    bool needsPassphrase = false;
    bool trashArchive = false; // extract: archives that came out fine go to the trash
    int olderThan = 0;       // Delete: a clean-up of what's been in the trash for this many days

    // Results (read after finished())
    QStringList created;     // top-level paths that now exist because of this job
    QStringList undoable;    // the subset that didn't exist before (safe to remove on undo)
    QList<PathPair> moved;   // (from, to) for Move / MovePairs
    QList<TrashedItem> trashed;
    QStringList errors;
    QStringList left;        // extract: archives still to do when a passphrase was needed
    int doneCount = 0;
    int verifiedFiles = 0;

signals:
    // `share` is how much of the whole is done (0..1), or -1 to go by the bytes or items.
    void progress(int id, qint64 doneBytes, qint64 totalBytes, int doneItems, int totalItems,
                  const QString &current, double share);
    // A big job is about to start on these drives; it waits for go().
    void turnWanted(int id, const QStringList &drives);
    void conflict(int id, const QVariantMap &info);
    void finished(int id);

private:
    struct Size { qint64 bytes = 0; int items = 0; };
    static Size measure(const QString &path);

    void runCopy();
    void runMove();
    void runMovePairs();
    void runTrash();
    void runDelete();
    void runRestore();
    void runSync();
    void runExtract();
    void runCompress();
    bool extractOne(const QString &archive);

    // Where an extraction lands (shared by libarchive and 7-Zip extraction).
    struct ExtractPlan {
        bool single = false;   // one top-level item, placed straight into dest
        bool topIsDir = true;
        bool merging = false;  // into a folder that's already there
        QString topName;       // the top-level item (single) or the new folder's name
        QString topTarget;     // where it ends up (may be a "(2)" name)
    };
    // Asks about a name that's taken. False: skipped or cancelled.
    bool planExtract(const QString &archivePath, const QSet<QString> &roots, bool rootIsDir,
                     qint64 total, int entries, ExtractPlan &plan);
    // Encrypted 7z archives, which libarchive can't decrypt: the 7-Zip program unpacks into
    // a hidden folder next to the result, then everything is moved into place.
    bool extract7z(const QString &archivePath);
    bool mergeMove(const QString &from, const QString &to, const QString &archivePath, QStringList &madeHere);
    // Runs 7-Zip with the passphrase on stdin, following its progress (0..1 of `weight`
    // bytes). Exit code, or -1 when cancelled; its messages go to `output`.
    int run7z(const QStringList &args, const QString &workDir, int passphraseCopies, qint64 weight,
              const QString &label, QString *output);

    // Returns false if the entry was skipped/failed. `dst` may be changed (keep both).
    // `replace`: a file already there is replaced without asking.
    bool copyEntry(const QString &src, QString dst, bool topLevel, QString *finalDst = nullptr,
                   bool replace = false);
    bool copyFile(const QString &src, const QString &dst);
    // Lets the copy share the original's data (btrfs, XFS and the like): done at once, and it
    // takes no space until one of them changes. False when these two can't.
    static bool cloneFile(int from, int to);
    // Bytes in `paths` that have to be copied for real, going by a trial with one file of each.
    static qint64 bytesToCopy(const QStringList &paths, const QList<qint64> &sizes, const QString &dest);
    // Reads the copy from the drive again; `sums` has a hash for each MiB of the original.
    bool matches(const QString &dst, const QList<quint64> &sums, qint64 size, const QString &name);
    // For loops to call between steps: waits here while paused. True when cancelled.
    bool stopped();
    // Waits until no other big job is using the drives of these paths. False when cancelled.
    bool takeTurn(qint64 bytes, const QStringList &paths);
    bool moveEntry(const QString &src, const QString &dst, QString *finalDst);
    bool removeRecursive(const QString &path);
    bool trashOne(const QString &path, TrashedItem &out);

    int askConflict(const QString &src, const QString &dst);
    // The same question with the details already gathered (cat: 0 files, 1 folders, 2 mixed).
    int askConflictInfo(const QVariantMap &info, int cat);
    void addError(const QString &path, const QString &what);
    void tick(const QString &current, bool force = false);

    std::atomic<bool> m_cancel{false};
    std::atomic<bool> m_paused{false};
    bool m_go = false;
    QMutex m_mutex;
    QWaitCondition m_wait;
    int m_answer = Ask;
    bool m_answerAll = false;
    int m_remember[3] = {Ask, Ask, Ask}; // file/file, dir/dir, mismatch

    qint64 m_totalBytes = 0, m_doneBytes = 0;
    qint64 m_checkedBytes = 0; // read back so far (verify)
    bool m_trashReplaced = false; // see keepReplaced
    bool m_steady = false;     // to a USB drive: see copyFile()
    int m_totalItems = 0, m_doneItems = 0;
    QElapsedTimer m_tick;
};

// Running jobs, for the progress pill.
class JobListModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Roles { JobIdRole = Qt::UserRole + 1, KindRole, LabelRole, DetailRole, ProgressRole, ShownRole, StateRole, PaceRole };

    struct Row {
        int id = 0;
        QString kind, label, detail;
        double progress = 0; // -1 = indeterminate
        bool shown = false;
        qint64 started = 0;
        QString state = QStringLiteral("running"); // or "waiting", "paused"
        QString pace;           // "120 MB/s  ·  2 min left"
    };

    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : m_rows.size(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return m_rows.size(); }

    void add(const Row &r);
    void update(int id, const QString &detail, double progress, const QString &pace = {});
    void setState(int id, const QString &state);
    QString state(int id) const;
    QString label(int id) const;
    QList<int> ids() const;
    void remove(int id);
    void reveal(qint64 nowMs, qint64 afterMs);

signals:
    void countChanged();

private:
    int indexOf(int id) const;
    QList<Row> m_rows;
};

class FileOps : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(JobListModel *jobs READ jobs CONSTANT)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoChanged)
    Q_PROPERTY(QString undoLabel READ undoLabel NOTIFY undoChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY undoChanged)
    Q_PROPERTY(QString redoLabel READ redoLabel NOTIFY undoChanged)
    // Big jobs on the same drive run one after the other.
    Q_PROPERTY(bool queueJobs MEMBER m_queue WRITE setQueueJobs NOTIFY optionsChanged)
    // Copies are read back and compared.
    Q_PROPERTY(bool verifyCopies MEMBER m_verify NOTIFY optionsChanged)
    Q_PROPERTY(bool canPaste READ canPaste NOTIFY clipboardChanged)
    Q_PROPERTY(bool clipboardIsCut READ clipboardIsCut NOTIFY clipboardChanged)
    Q_PROPERTY(QStringList cutPaths READ cutPaths NOTIFY clipboardChanged)

public:
    explicit FileOps(QObject *parent = nullptr);
    ~FileOps() override;

    JobListModel *jobs() { return &m_jobs; }
    bool canUndo() const { return !m_undo.isEmpty(); }
    QString undoLabel() const;
    bool canRedo() const { return !m_redo.isEmpty(); }
    QString redoLabel() const;
    void setQueueJobs(bool on);
    bool canPaste() const { return !m_clipPaths.isEmpty(); }
    bool clipboardIsCut() const { return m_clipCut; }
    QStringList cutPaths() const { return m_clipCut ? m_clipPaths : QStringList(); }

    // Clipboard (interoperates with Nautilus, Dolphin, Thunar via the usual mime types)
    Q_INVOKABLE void setClipboard(const QStringList &paths, bool cut);
    Q_INVOKABLE int paste(const QString &destDir);

    Q_INVOKABLE int copy(const QStringList &paths, const QString &destDir);
    Q_INVOKABLE int move(const QStringList &paths, const QString &destDir);
    Q_INVOKABLE int trash(const QStringList &paths);
    Q_INVOKABLE int deletePermanently(const QStringList &paths);
    // Paths are items inside a trash "files" directory.
    Q_INVOKABLE int restore(const QStringList &trashPaths);
    Q_INVOKABLE int emptyTrash();
    // Deletes what was put in the trash more than `days` days ago (0: nothing). Things
    // without a readable deletion date stay.
    Q_INVOKABLE int cleanTrash(int days);
    Q_INVOKABLE int oldInTrash(int days) const { return int(olderInTrash(days).size()); }
    static QStringList olderInTrash(int days);

    // Archives. Extract puts a single top-level item straight into destDir and
    // anything else into a new folder named after the archive.
    // `trashArchive`: each archive goes to the trash once everything in it is out.
    Q_INVOKABLE int extract(const QStringList &archives, const QString &destDir, bool intoFolder,
                            const QString &passphrase = QString(), bool trashArchive = false);
    Q_INVOKABLE int compress(const QStringList &paths, const QString &destDir, const QString &name,
                             const QString &format, const QString &passphrase = QString(),
                             bool hideNames = true);
    // True for files libarchive can most likely open (by extension / type).
    Q_INVOKABLE bool isArchive(const QString &path) const;
    // 7-Zip is installed (needed for password-protected 7z archives)
    Q_INVOKABLE bool has7z() const;

    // Synchronous. Returns an error message, or "" on success.
    Q_INVOKABLE QString rename(const QString &path, const QString &newName);
    // [[path, newName], ...] in one go (collision-safe, one undo step). "" on success.
    Q_INVOKABLE QString batchRename(const QVariantList &pairs);
    // Returns the new folder's path, or "" (and emits message) on failure.
    Q_INVOKABLE QString createFolder(const QString &dir);
    // An empty "New file.txt", or a copy of a template (from the Templates folder).
    Q_INVOKABLE QString createFile(const QString &dir, const QString &templatePath = QString());
    // The files in the Templates folder (XDG_TEMPLATES_DIR, usually ~/Templates):
    // [{ path, name }], name without its extension.
    Q_INVOKABLE QVariantList templates() const;
    // "" if `name` is fine for a file in `dir` (ignoring `currentName`).
    Q_INVOKABLE QString validateName(const QString &dir, const QString &name,
                                     const QString &currentName) const;

    // Drag and drop. `urls` are file:// URLs as strings. Modifiers: Ctrl copy, Shift move,
    // Ctrl+Shift link; none = move within a drive, copy across drives.
    // Returns the action taken: 0 none, 1 copy, 2 move, 3 link, 4 trash.
    Q_INVOKABLE int drop(const QStringList &urls, const QString &destDir, int modifiers);
    // What drop() would do, for the drag highlight. Same return values.
    Q_INVOKABLE int dropAction(const QStringList &urls, const QString &destDir, int modifiers) const;
    // "file:///a\r\nfile:///b\r\n" for text/uri-list
    Q_INVOKABLE QString uriList(const QStringList &paths) const;
    Q_INVOKABLE void undo() { step(false); }
    Q_INVOKABLE void redo() { step(true); }
    Q_INVOKABLE void setPaused(int jobId, bool on);
    Q_INVOKABLE void setAllPaused(bool on);
    // A waiting job starts without waiting any longer.
    Q_INVOKABLE void startNow(int jobId);
    Q_INVOKABLE void cancel(int jobId);
    Q_INVOKABLE void resolveConflict(int jobId, int action, bool applyAll);
    Q_INVOKABLE bool openTerminal(const QString &dir);

    // Permissions and ownership. `mode` is the rwx bits (0..0777) or -1 to leave them;
    // `owner` / `group` are names or "" to leave them. With `recursive`, folders' contents
    // get the same: folders exactly, files the same read/write, and "run" only where a
    // file could already be run (like chmod's X). Runs in the background; items that need
    // an administrator come back in permissionsDone's `needAdmin`.
    Q_INVOKABLE void changePermissions(const QStringList &paths, int mode, const QString &owner,
                                       const QString &group, bool recursive);
    // The same through polkit (one password prompt).
    Q_INVOKABLE void changePermissionsAsAdmin(const QStringList &paths, int mode, const QString &owner,
                                              const QString &group, bool recursive);
    // [{ name, uid, me }] people who can log in (and root); [{ name, gid, mine }] groups,
    // the ones you're in first.
    Q_INVOKABLE QVariantList users() const;
    Q_INVOKABLE QVariantList groups() const;
    // What the permissions dialog starts from: { mode, mixed, owner, group, anyDir, allDir,
    // anyFile, mine } (mode / owner / group of the first item; mixed when items differ).
    Q_INVOKABLE QVariantMap permissionsOf(const QStringList &paths) const;

    // Progress cards for work done outside FileOps (custom actions). Cancelling one emits
    // cancelRequested(); whoever started it then ends it.
    int beginOutsideJob(const QString &label);
    void updateOutsideJob(int id, const QString &detail, double progress);
    void endOutsideJob(int id);
    static FileOps *instance();
    // Copies files and folders to exact places: [[from, to]]. Files there are replaced (and kept
    // in the trash with `keepReplaced`), `extras` go to the trash. All of it one step to undo.
    Q_INVOKABLE int copyDifferences(const QVariantList &pairs, const QStringList &extras, bool keepReplaced);
    // "120 MB/s  ·  2 min left" from the last few seconds' samples; empty while it's too early.
    static QString paceText(const QList<std::pair<qint64, double>> &samples, double total);

signals:
    void cancelRequested(int jobId);
    void pauseRequested(int jobId, bool on);
    void optionsChanged();
    void undoChanged();
    void clipboardChanged();
    void conflict(int jobId, const QVariantMap &info);
    // `created` are the new top-level paths in `dest` (selected by the view afterwards).
    void jobDone(int jobId, const QString &kind, const QString &dest, const QStringList &created);
    void message(const QString &text, bool undoable, bool isError);
    // An archive is encrypted: ask for its passphrase, then call extract() again.
    void passphraseNeeded(const QStringList &archives, const QString &destDir, bool intoFolder, bool retry,
                          bool trashArchive);
    void permissionsDone(int changed, const QStringList &needAdmin, const QString &error);

private:
    struct UndoEntry {
        enum Type { Rename, NewFolder, NewFile, Copy, Move, Trash, Links,
                    Swap } type;    // undone and redone alike: `paths` go to the trash, `trashed` come back
        QString label;          // "copy": what "Undo copy" and "Redo copy" say
        QStringList paths = {};
        QList<PathPair> pairs = {};  // always (old place, new place); Links: (target, link)
        QList<TrashedItem> trashed = {};
        QByteArray content = {};     // NewFile: for making it again
        int mode = 0;
    };
    // An undo or redo that's running as a job.
    struct HistoryJob {
        UndoEntry entry;
        bool redo = false;
        int epoch = 0;
    };
    // A big job, waiting for its turn or having it.
    struct Pace {
        QList<std::pair<qint64, double>> samples; // time (ms), bytes done by then
        qint64 shownAt = 0;
        QString text;
    };
    struct Turn {
        int id = 0;
        QStringList drives;
        bool granted = false;
        bool paused = false;
    };

    int start(FileJob *job, const QString &label);
    void onProgress(int id, qint64 doneBytes, qint64 totalBytes, int doneItems, int totalItems,
                    const QString &current, double share);
    void onFinished(int id);
    void pushUndo(const UndoEntry &e);  // something new was done: there's nothing to redo now
    void keep(const UndoEntry &e, bool forRedo);
    void step(bool redo);
    void undoOne(UndoEntry e);
    void redoOne(const UndoEntry &e);
    void startHistory(FileJob *job, const QString &label, const UndoEntry &e, bool redo);
    void finishHistory(FileJob *job, const HistoryJob &h);
    void schedule();
    void readClipboard();

    JobListModel m_jobs;
    QHash<int, FileJob *> m_running;
    QSet<int> m_outside;
    int m_nextId = 1;
    QList<UndoEntry> m_undo, m_redo;
    QHash<int, HistoryJob> m_history;  // at most one runs
    QList<bool> m_steps;               // undo (false) / redo (true) asked for meanwhile
    int m_epoch = 0;                   // counts new entries
    QList<Turn> m_turns;
    QHash<int, Pace> m_pace;
    bool m_queue = true;
    bool m_verify = false;
    // Jobs may sit paused or waiting, so they don't take threads from the rest of the app.
    QThreadPool m_pool;
    QStringList m_clipPaths;
    bool m_clipCut = false;
    QTimer m_revealTimer;
    QElapsedTimer m_clock;
};
