#pragma once

#include <QObject>
#include <QFileInfo>
#include <QSettings>
#include <QVariant>
#include <QQuickItem>
#include <QQuickTextDocument>
#include <QtQml/qqmlregistration.h>

// Small filesystem / formatting helpers exposed to QML as the `Fs` singleton.
class FsHelper : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Fs)
    QML_SINGLETON

    Q_PROPERTY(QString homePath READ homePath CONSTANT)

public:
    explicit FsHelper(QObject *parent = nullptr);

    QString homePath() const;

    // Sidebar sections. Each entry: { name, path, kind }
    Q_INVOKABLE QVariantList places() const;
    Q_INVOKABLE QString urlHost(const QString &url) const;
    // Folders that a partly typed path could mean: "/usr/sh" -> "/usr/share", …
    // (hidden ones only when the name typed starts with a dot).
    Q_INVOKABLE QStringList completeDir(const QString &partial, int max = 8) const;
    // Markdown as HTML for a read-only preview: roomier spacing, the given colours, room for images
    // next to the file shown, and nothing fetched from the network.
    Q_INVOKABLE QString markdownHtml(const QString &markdown, const QString &filePath, const QString &textColor,
                                     const QString &linkColor, const QString &codeBackground,
                                     const QString &mutedColor, int maxImageWidth) const;
    // Qt draws only the part of a long text that is in view, and gets that wrong for tables
    // with pictures: their cells stay empty after scrolling. This has it draw everything.
    Q_INVOKABLE void drawWhole(QQuickItem *item) const;
    // Where the pictures of such a preview go: { x, y, width, height, source } each. The text
    // itself only keeps their places, so they load in the background and are scaled well.
    Q_INVOKABLE QVariantList textPictures(QQuickTextDocument *document) const;
    Q_INVOKABLE QVariantList bookmarks() const;
    // Bookmark editing (the GTK bookmarks file, shared with file pickers and other apps).
    Q_INVOKABLE bool isBookmarked(const QString &path) const;
    Q_INVOKABLE bool addBookmark(const QString &path);
    Q_INVOKABLE bool removeBookmark(const QString &path);
    Q_INVOKABLE bool renameBookmark(const QString &path, const QString &label);
    // Moves the bookmark for `path` up (-1) or down (+1) among the bookmarks.
    Q_INVOKABLE bool moveBookmark(const QString &path, int step);
    // Rewrites the local bookmarks in this order (network ones keep their places).
    Q_INVOKABLE bool reorderBookmarks(const QStringList &paths);
    // Each entry: { name, path, kind, total, free }
    Q_INVOKABLE QVariantList drives() const;

    Q_INVOKABLE QString normalize(const QString &path) const { return normalizePath(path); }
    Q_INVOKABLE QString parent(const QString &path) const { return parentPath(path); }
    Q_INVOKABLE bool isDir(const QString &path) const;
    // Names for mount points that aren't plain folders (a phone's GVfs folder is called
    // "mtp:host=…"); set by Drives, used for the path bar and titles.
    static void setVolumeNames(const QHash<QString, QString> &names);
    // On a phone, a network share or another remote filesystem (GVfs's FUSE folder, sshfs,
    // rclone, NFS, SMB): every file access is a round trip, so Kansio does less there.
    static bool isSlowFs(const QString &path);
    // Natural, case-insensitive order ("file2" before "file10"), the same in any locale.
    static int naturalCompare(const QString &a, const QString &b);
    Q_INVOKABLE bool exists(const QString &path) const { return QFileInfo::exists(path) || QFileInfo(path).isSymLink(); }
    // Every name in a folder (hidden ones included).
    Q_INVOKABLE QStringList listNames(const QString &dir) const;
    Q_INVOKABLE QString prettyPath(const QString &path) const;
    Q_INVOKABLE QString fileName(const QString &path) const;
    // Human name for a folder: "Home", "Trash", "Computer", or its name.
    Q_INVOKABLE QString displayName(const QString &path) const;
    // Breadcrumbs for the path bar: [{ name, path, kind }]
    Q_INVOKABLE QVariantList crumbs(const QString &path) const;

    Q_INVOKABLE int trashCount() const;
    Q_INVOKABLE int keyboardModifiers() const;
    // image://dragicon URL: stacked card with the first item's thumbnail or glyph + a count.
    Q_INVOKABLE QString dragIconUrl(const QStringList &paths, const QString &glyph,
                                    const QString &color) const;
    Q_INVOKABLE QString formatSize(qint64 bytes) const;
    Q_INVOKABLE QString formatDate(qint64 msecs) const;
    Q_INVOKABLE QString formatDateLong(qint64 msecs) const;

    Q_INVOKABLE void openPath(const QString &path) const { openPathStatic(path); }
    // image://thumb URL for an Image; radius is a percentage of the short side.
    Q_INVOKABLE QString thumbUrl(const QString &path, qint64 mtime, int radiusPercent) const;
    Q_PROPERTY(bool debugWheel READ debugWheel CONSTANT)
    bool debugWheel() const { return qEnvironmentVariableIsSet("KANSIO_DEBUG_WHEEL"); }
    Q_INVOKABLE void copyText(const QString &text) const;

    Q_INVOKABLE QVariant setting(const QString &key, const QVariant &fallback) const;
    Q_INVOKABLE void setSetting(const QString &key, const QVariant &value);

    static QString normalizePath(const QString &path);
    static QString parentPath(const QString &path);
    static void openPathStatic(const QString &path);
    // Absolute path -> kind ("home", "desktop", "documents", ...)
    static QHash<QString, QString> specialFolders();
    // Every trash directory that exists: home trash plus $topdir/.Trash-$uid, $topdir/.Trash/$uid.
    static QStringList trashDirs();
    static bool isTrashPath(const QString &p) { return p.startsWith(QLatin1String("trash:")); }
    static bool isRecentPath(const QString &p) { return p.startsWith(QLatin1String("recent:")); }
    // Pages that aren't a folder on disk.
    static bool isVirtualPath(const QString &p) { return isTrashPath(p) || isRecentPath(p); }

    // On a phone or a network share, where reading is slow
    Q_INVOKABLE bool isSlow(const QString &path) const { return isSlowFs(path); }
    Q_INVOKABLE bool hasProgram(const QString &name) const;

    // Recent files (shared with GTK apps)
    Q_INVOKABLE void removeRecent(const QStringList &paths);
    Q_INVOKABLE void renameRecent(const QString &from, const QString &to);
    Q_INVOKABLE void clearRecent();
    // "Show in folder" from other apps opens Kansio
    Q_INVOKABLE bool showsInFolder() const;
    Q_INVOKABLE bool setShowsInFolder(bool on);

signals:
    void bookmarksChanged();

private:
    QStringList readBookmarkLines() const;
    bool writeBookmarkLines(const QStringList &lines);
    int bookmarkLine(const QStringList &lines, const QString &path) const;
    mutable QSettings m_settings;
};
