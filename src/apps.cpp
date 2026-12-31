#include "apps.h"
#include "outside.h"
#include "recent.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QHash>
#include <QPointer>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QMimeDatabase>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTextStream>
#include <QUrl>
#include <functional>
#include <algorithm>

namespace {

QString dataHome()
{
    const QString d = qEnvironmentVariable("XDG_DATA_HOME");
    return d.isEmpty() ? QDir::homePath() + QStringLiteral("/.local/share") : d;
}
QStringList dataDirs()
{
    QString d = qEnvironmentVariable("XDG_DATA_DIRS");
    if (d.isEmpty())
        d = QStringLiteral("/usr/local/share:/usr/share");
    return d.split(QLatin1Char(':'), Qt::SkipEmptyParts);
}
QString configHome()
{
    const QString d = qEnvironmentVariable("XDG_CONFIG_HOME");
    return d.isEmpty() ? QDir::homePath() + QStringLiteral("/.config") : d;
}
QStringList configDirs()
{
    QString d = qEnvironmentVariable("XDG_CONFIG_DIRS");
    if (d.isEmpty())
        d = QStringLiteral("/etc/xdg");
    return d.split(QLatin1Char(':'), Qt::SkipEmptyParts);
}
QStringList currentDesktops()
{
    QStringList out;
    for (const QString &d : qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(QLatin1Char(':'), Qt::SkipEmptyParts))
        out << d.toLower();
    return out;
}

// Reads one group of a desktop-entry style file into key -> value (unlocalized keys only).
QHash<QString, QHash<QString, QString>> readIni(const QString &file)
{
    QHash<QString, QHash<QString, QString>> out;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return out;
    QString group;
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            group = line.mid(1, line.size() - 2);
            continue;
        }
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0)
            continue;
        const QString key = line.left(eq).trimmed();
        if (!out[group].contains(key))
            out[group].insert(key, line.mid(eq + 1).trimmed());
    }
    return out;
}

QStringList splitList(const QString &v)
{
    QStringList out;
    for (const QString &s : v.split(QLatin1Char(';'), Qt::SkipEmptyParts))
        if (!s.trimmed().isEmpty())
            out << s.trimmed();
    return out;
}

// Desktop entry string unescaping (\s \n \t \r \\).
QString unescape(const QString &v)
{
    QString out;
    for (int i = 0; i < v.size(); ++i) {
        if (v.at(i) == QLatin1Char('\\') && i + 1 < v.size()) {
            const QChar c = v.at(++i);
            if (c == QLatin1Char('s')) out += QLatin1Char(' ');
            else if (c == QLatin1Char('n')) out += QLatin1Char('\n');
            else if (c == QLatin1Char('t')) out += QLatin1Char('\t');
            else if (c == QLatin1Char('r')) out += QLatin1Char('\r');
            else out += c;
        } else {
            out += v.at(i);
        }
    }
    return out;
}

QStringList terminalPrefix()
{
    QStringList cands;
    const QString env = qEnvironmentVariable("TERMINAL");
    if (!env.isEmpty())
        cands << env;
    cands << QStringLiteral("kitty") << QStringLiteral("foot") << QStringLiteral("alacritty")
          << QStringLiteral("wezterm") << QStringLiteral("ghostty") << QStringLiteral("konsole")
          << QStringLiteral("gnome-terminal") << QStringLiteral("xterm");
    for (const QString &c : cands) {
        const QString exe = QStandardPaths::findExecutable(c);
        if (exe.isEmpty())
            continue;
        const QString base = QFileInfo(c).fileName();
        if (base == QLatin1String("kitty") || base == QLatin1String("foot"))
            return {exe};
        if (base == QLatin1String("wezterm"))
            return {exe, QStringLiteral("start"), QStringLiteral("--")};
        if (base == QLatin1String("gnome-terminal"))
            return {exe, QStringLiteral("--")};
        return {exe, QStringLiteral("-e")};
    }
    return {};
}

} // namespace

QStringList Apps::terminalCommand()
{
    return terminalPrefix();
}

// The QML singleton when there is one (the first Apps made), else a private one.
static QPointer<Apps> s_instance;

Apps *Apps::instance()
{
    if (!s_instance)
        s_instance = new Apps(qApp);
    return s_instance;
}

QStringList Apps::openWithDefaults(const QStringList &paths)
{
    QStringList noApp;
    QHash<QString, QStringList> byApp;
    QStringList order;
    for (const QString &p : paths) {
        const QString id = defaultFor(p).value(QStringLiteral("id")).toString();
        if (id.isEmpty()) {
            noApp << p;
            continue;
        }
        if (!byApp.contains(id)) order << id;
        byApp[id] << p;
    }
    for (const QString &id : order)
        if (!launch(id, byApp.value(id)))
            noApp << byApp.value(id);
    return noApp;
}

Apps::Apps(QObject *parent)
    : QObject(parent)
{
    if (!s_instance)
        s_instance = this;
}

void Apps::load()
{
    // Cheap enough to redo whenever it's been a few seconds: catches new installs.
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!m_apps.isEmpty() && now - m_loadedAt < 5000)
        return;
    m_loadedAt = now;
    m_apps.clear();

    QStringList roots{dataHome()};
    roots << dataDirs();
    const QStringList desktops = currentDesktops();
    for (const QString &root : roots) {
        const QString appsDir = root + QStringLiteral("/applications");
        QDirIterator it(appsDir, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString file = it.next();
            QString id = file.mid(appsDir.size() + 1);
            id.replace(QLatin1Char('/'), QLatin1Char('-'));
            if (m_apps.contains(id))
                continue; // earlier dirs (user) override later ones (system)
            const auto ini = readIni(file);
            const auto e = ini.value(QStringLiteral("Desktop Entry"));
            App a;
            a.id = id;
            a.file = file;
            a.name = e.value(QStringLiteral("Name"));
            a.comment = e.value(QStringLiteral("Comment"));
            a.exec = e.value(QStringLiteral("Exec"));
            a.icon = e.value(QStringLiteral("Icon"));
            a.mimeTypes = splitList(e.value(QStringLiteral("MimeType")));
            a.categories = splitList(e.value(QStringLiteral("Categories")));
            a.terminal = e.value(QStringLiteral("Terminal")) == QLatin1String("true");
            const bool hidden = e.value(QStringLiteral("Hidden")) == QLatin1String("true");
            bool visible = e.value(QStringLiteral("Type"), QStringLiteral("Application")) == QLatin1String("Application")
                && e.value(QStringLiteral("NoDisplay")) != QLatin1String("true");
            const QStringList only = splitList(e.value(QStringLiteral("OnlyShowIn")));
            const QStringList notIn = splitList(e.value(QStringLiteral("NotShowIn")));
            auto matches = [&desktops](const QStringList &l) {
                for (const QString &d : l)
                    if (desktops.contains(d.toLower()))
                        return true;
                return false;
            };
            if (!only.isEmpty() && !matches(only))
                visible = false;
            if (matches(notIn))
                visible = false;
            const QString tryExec = e.value(QStringLiteral("TryExec"));
            if (!tryExec.isEmpty() && QStandardPaths::findExecutable(tryExec).isEmpty()
                && !QFileInfo(tryExec).isExecutable())
                continue;
            a.visible = visible;
            // Hidden=true means "deleted": it still shadows system copies of the same id.
            if (hidden || a.exec.isEmpty() || a.name.isEmpty())
                a.visible = false, a.exec.clear();
            m_apps.insert(id, a);
        }
    }
    loadAssociations();
}

void Apps::loadAssociations()
{
    m_assoc = {};
    // Spec order: desktop-specific then generic, config before data dirs; earlier wins.
    QStringList files;
    const QStringList desktops = currentDesktops();
    QStringList dirs{configHome()};
    dirs << configDirs();
    for (const QString &d : dirs) {
        for (const QString &desk : desktops)
            files << d + QLatin1Char('/') + desk + QStringLiteral("-mimeapps.list");
        files << d + QStringLiteral("/mimeapps.list");
    }
    QStringList ddirs{dataHome()};
    ddirs << dataDirs();
    for (const QString &d : ddirs) {
        for (const QString &desk : desktops)
            files << d + QStringLiteral("/applications/") + desk + QStringLiteral("-mimeapps.list");
        files << d + QStringLiteral("/applications/mimeapps.list");
    }
    for (const QString &f : files) {
        const auto ini = readIni(f);
        auto merge = [&](const char *group, QHash<QString, QStringList> &into, bool firstWins) {
            const auto g = ini.value(QString::fromLatin1(group));
            for (auto it = g.cbegin(); it != g.cend(); ++it) {
                if (firstWins && into.contains(it.key()))
                    continue;
                into[it.key()] += splitList(it.value());
            }
        };
        merge("Default Applications", m_assoc.defaults, false);
        merge("Added Associations", m_assoc.added, false);
        merge("Removed Associations", m_assoc.removed, false);
    }
}

QString Apps::mimeOf(const QString &path) const
{
    static QMimeDatabase db;
    return db.mimeTypeForFile(path).name();
}

QStringList Apps::mimeChain(const QString &mime) const
{
    static QMimeDatabase db;
    const QMimeType t = db.mimeTypeForName(mime);
    QStringList out{mime};
    if (t.isValid()) {
        out << t.aliases();
        for (const QString &a : t.allAncestors())
            if (!out.contains(a))
                out << a;
    }
    return out;
}

// The broad kind of a type: "text" (incl. source code, which is text/plain underneath),
// "image", "audio", "video", or the type itself for anything else.
QString Apps::groupOf(const QString &mime)
{
    static QMimeDatabase db;
    for (const char *g : { "image/", "audio/", "video/" })
        if (mime.startsWith(QLatin1String(g)))
            return QString::fromLatin1(g).chopped(1);
    const QMimeType t = db.mimeTypeForName(mime);
    if (mime.startsWith(QLatin1String("text/")) || (t.isValid() && t.inherits(QStringLiteral("text/plain"))))
        return QStringLiteral("text");
    return mime;
}

bool Apps::fits(const App &a, const QString &mime) const
{
    const QString group = groupOf(mime);
    const QStringList chain = mimeChain(mime);
    const bool text = group == QLatin1String("text");
    if (text && (a.categories.contains(QLatin1String("TextEditor")) || a.categories.contains(QLatin1String("Development"))))
        return true;
    for (const QString &m : a.mimeTypes) {
        if (m == QLatin1String("application/octet-stream"))
            continue;
        // "Any text" for text; for the rest, anything of the same kind. (A player listing
        // a subtitle format doesn't make it an app for text files.)
        if (text ? (m == QLatin1String("text/plain") || (chain.contains(m) && m != QLatin1String("text/plain")))
                 : (chain.contains(m) || groupOf(m) == group))
            return true;
    }
    return false;
}

QString Apps::defaultId(const QString &mime) const
{
    const QStringList chain = mimeChain(mime);
    for (int i = 0; i < chain.size(); ++i) {
        const QString &m = chain.at(i);
        // "Any file" (application/octet-stream) is the parent of nearly everything: a default
        // set for it (often by once opening an unknown file with "always") must not become
        // the app for every file that has no default of its own.
        if (m == QLatin1String("application/octet-stream") && m != mime)
            continue;
        for (const QString &id : m_assoc.defaults.value(m)) {
            const auto it = m_apps.constFind(id);
            if (it == m_apps.constEnd() || it->exec.isEmpty())
                continue;
            // A parent type's default only counts if it's an app for this kind of file
            // (text/plain's editor for a script, not a video player).
            if (i > 0 && !fits(*it, mime))
                continue;
            return id;
        }
        // Exact type with no default: fall through to its parents (text/x-csv -> text/plain).
    }
    return {};
}

QStringList Apps::candidates(const QString &mime) const
{
    QStringList out;
    const QString def = defaultId(mime);
    if (!def.isEmpty())
        out << def;
    for (const QString &m : mimeChain(mime)) {
        // Every file is "application/octet-stream" underneath; only use it for unknown files.
        if (m == QLatin1String("application/octet-stream") && m != mime)
            continue;
        const QStringList removed = m_assoc.removed.value(m);
        for (const QString &id : m_assoc.added.value(m))
            if (!out.contains(id) && !removed.contains(id) && m_apps.contains(id) && !m_apps[id].exec.isEmpty())
                out << id;
        QStringList direct;
        for (auto it = m_apps.cbegin(); it != m_apps.cend(); ++it)
            if (!it->exec.isEmpty() && it->mimeTypes.contains(m) && !out.contains(it.key())
                && !removed.contains(it.key()))
                direct << it.key();
        // Apps made for this kind of file first (an editor for code, a viewer for pictures).
        const QString group = groupOf(mime);
        auto made = [&](const QString &id) {
            const QStringList &c = m_apps[id].categories;
            if (group == QLatin1String("text"))
                return c.contains(QLatin1String("TextEditor")) || c.contains(QLatin1String("Development"));
            if (group == QLatin1String("image"))
                return c.contains(QLatin1String("Graphics")) || c.contains(QLatin1String("Viewer"));
            if (group == QLatin1String("audio"))
                return c.contains(QLatin1String("Audio")) || c.contains(QLatin1String("Music"));
            if (group == QLatin1String("video"))
                return c.contains(QLatin1String("Video"));
            return false;
        };
        std::sort(direct.begin(), direct.end(), [&](const QString &a, const QString &b) {
            const bool ma = made(a), mb = made(b);
            if (ma != mb)
                return ma;
            return m_apps[a].name.compare(m_apps[b].name, Qt::CaseInsensitive) < 0;
        });
        out << direct;
    }
    out.removeAll(QString());
    // Apps that only claim the file through some far-off parent type and handle nothing of
    // its kind (a video player offered for a Lua script) go last, after every real match.
    std::stable_partition(out.begin(), out.end(), [&](const QString &id) {
        return id == def || fits(m_apps[id], mime);
    });
    return out;
}

QVariantMap Apps::toMap(const App &a, bool isDefault) const
{
    return {{"id", a.id}, {"name", a.name}, {"icon", a.icon}, {"comment", a.comment},
            {"isDefault", isDefault}};
}

QVariantMap Apps::typeInfo(const QString &path) const
{
    static QMimeDatabase db;
    const QMimeType t = db.mimeTypeForFile(path);
    return {{"mime", t.name()}, {"comment", t.comment()},
            {"name", t.comment().isEmpty() ? t.name() : t.comment()}};
}

QVariantList Apps::appsFor(const QString &path)
{
    load();
    const QString mime = mimeOf(path);
    const QString def = defaultId(mime);
    QVariantList out;
    for (const QString &id : candidates(mime)) {
        const App &a = m_apps[id];
        if (!a.visible && id != def)
            continue;
        out << toMap(a, id == def);
    }
    return out;
}

QVariantList Apps::allApps()
{
    load();
    QList<const App *> list;
    for (const App &a : std::as_const(m_apps))
        if (a.visible && !a.exec.isEmpty())
            list << &a;
    std::sort(list.begin(), list.end(), [](const App *a, const App *b) {
        return a->name.compare(b->name, Qt::CaseInsensitive) < 0;
    });
    QVariantList out;
    for (const App *a : list)
        out << toMap(*a, false);
    return out;
}

QVariantMap Apps::defaultFor(const QString &path)
{
    load();
    const QString id = defaultId(mimeOf(path));
    if (id.isEmpty()) {
        // No explicit default: whatever xdg-open would most likely pick (first candidate).
        const QStringList c = candidates(mimeOf(path));
        for (const QString &cid : c)
            if (m_apps[cid].visible)
                return toMap(m_apps[cid], false);
        return {};
    }
    return toMap(m_apps[id], true);
}

bool Apps::setDefault(const QString &path, const QString &appId)
{
    const QString mime = mimeOf(path);
    const QString file = configHome() + QStringLiteral("/mimeapps.list");

    // Edit in place, keeping every other line (and comments) as they were.
    QStringList lines;
    {
        QFile in(file);
        if (in.open(QIODevice::ReadOnly | QIODevice::Text))
            lines = QString::fromUtf8(in.readAll()).split(QLatin1Char('\n'));
    }
    while (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();

    auto setInGroup = [&lines](const QString &group, const QString &key, const std::function<QString(QString)> &value) {
        int start = -1;
        for (int i = 0; i < lines.size(); ++i)
            if (lines[i].trimmed() == QLatin1Char('[') + group + QLatin1Char(']')) {
                start = i;
                break;
            }
        if (start < 0) {
            if (!lines.isEmpty())
                lines << QString();
            lines << QLatin1Char('[') + group + QLatin1Char(']') << key + QLatin1Char('=') + value(QString());
            return;
        }
        int end = start + 1;
        while (end < lines.size() && !lines[end].trimmed().startsWith(QLatin1Char('[')))
            ++end;
        for (int i = start + 1; i < end; ++i) {
            const int eq = lines[i].indexOf(QLatin1Char('='));
            if (eq > 0 && lines[i].left(eq).trimmed() == key) {
                lines[i] = key + QLatin1Char('=') + value(lines[i].mid(eq + 1).trimmed());
                return;
            }
        }
        int insertAt = end;
        while (insertAt > start + 1 && lines[insertAt - 1].trimmed().isEmpty())
            --insertAt;
        lines.insert(insertAt, key + QLatin1Char('=') + value(QString()));
    };

    setInGroup(QStringLiteral("Default Applications"), mime, [&appId](const QString &) { return appId + QLatin1Char(';'); });
    setInGroup(QStringLiteral("Added Associations"), mime, [&appId](const QString &old) {
        QStringList l = splitList(old);
        l.removeAll(appId);
        l.prepend(appId);
        return l.join(QLatin1Char(';')) + QLatin1Char(';');
    });

    QDir().mkpath(configHome());
    QSaveFile out(file);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    out.write(lines.join(QLatin1Char('\n')).toUtf8() + '\n');
    if (!out.commit())
        return false;
    m_loadedAt = 0; // reload next time
    return true;
}

QStringList Apps::expandExec(const App &a, const QStringList &paths, QList<QStringList> *runs) const
{
    // Desktop Entry spec: quoting, then field codes. %f/%u run once per file,
    // %F/%U pass all files to one process, no code at all gets nothing passed.
    const QStringList args = QProcess::splitCommand(unescape(a.exec));
    bool perFile = false, multi = false;
    for (const QString &arg : args) {
        if (arg.contains(QLatin1String("%f")) || arg.contains(QLatin1String("%u")))
            perFile = true;
        if (arg == QLatin1String("%F") || arg == QLatin1String("%U"))
            multi = true;
    }
    auto build = [&](const QStringList &files) {
        QStringList out;
        for (const QString &arg : args) {
            if (arg == QLatin1String("%F")) { out << files; continue; }
            if (arg == QLatin1String("%U")) {
                for (const QString &f : files)
                    out << QString::fromUtf8(QUrl::fromLocalFile(f).toEncoded());
                continue;
            }
            if (arg == QLatin1String("%i")) {
                if (!a.icon.isEmpty())
                    out << QStringLiteral("--icon") << a.icon;
                continue;
            }
            QString r;
            for (int i = 0; i < arg.size(); ++i) {
                if (arg.at(i) != QLatin1Char('%') || i + 1 >= arg.size()) {
                    r += arg.at(i);
                    continue;
                }
                const QChar c = arg.at(++i);
                if (c == QLatin1Char('f')) r += files.value(0);
                else if (c == QLatin1Char('u'))
                    r += files.isEmpty() ? QString() : QString::fromUtf8(QUrl::fromLocalFile(files.first()).toEncoded());
                else if (c == QLatin1Char('c')) r += a.name;
                else if (c == QLatin1Char('k')) r += a.file;
                else if (c == QLatin1Char('%')) r += QLatin1Char('%');
                // %d %D %n %N %v %m are deprecated: dropped
            }
            if (!r.isEmpty())
                out << r;
        }
        return out;
    };
    if (perFile && !multi) {
        for (const QString &f : paths)
            runs->append(build({f}));
    } else {
        runs->append(build(paths));
    }
    return args;
}

bool Apps::launch(const QString &appId, const QStringList &paths)
{
    load();
    const auto it = m_apps.constFind(appId);
    if (it == m_apps.constEnd() || it->exec.isEmpty()) {
        emit message(QStringLiteral("That app isn't installed anymore"), true);
        return false;
    }
    QList<QStringList> runs;
    expandExec(*it, paths, &runs);
    const QString workDir = paths.isEmpty() ? QDir::homePath() : QFileInfo(paths.first()).absolutePath();
    bool ok = true;
    for (QStringList cmd : runs) {
        if (cmd.isEmpty())
            continue;
        if (it->terminal) {
            const QStringList t = terminalPrefix();
            if (t.isEmpty()) {
                emit message(QStringLiteral("No terminal found for %1. Set $TERMINAL.").arg(it->name), true);
                return false;
            }
            cmd = t + cmd;
        }
        const QString program = cmd.takeFirst();
        ok &= Outside::start(program, cmd, workDir);
    }
    if (!ok)
        emit message(QStringLiteral("Couldn't start %1").arg(it->name), true);
    else
        Recent::add(paths);
    return ok;
}

// ============================================================== icons

void AppIconProvider::setupIconTheme()
{
    const QString current = QIcon::themeName();
    if (!current.isEmpty() && current != QLatin1String("hicolor"))
        return;
    QString theme;
    // GTK settings (what most Hyprland setups configure, e.g. via nwg-look)
    for (const QString &f : {configHome() + QStringLiteral("/gtk-4.0/settings.ini"),
                             configHome() + QStringLiteral("/gtk-3.0/settings.ini")}) {
        const auto ini = readIni(f);
        theme = ini.value(QStringLiteral("Settings")).value(QStringLiteral("gtk-icon-theme-name"));
        if (!theme.isEmpty())
            break;
    }
    if (theme.isEmpty())
        theme = readIni(configHome() + QStringLiteral("/kdeglobals")).value(QStringLiteral("Icons")).value(QStringLiteral("Theme"));
    if (theme.isEmpty()) {
        for (const char *t : {"Papirus-Dark", "Papirus", "breeze-dark", "breeze", "Adwaita"})
            for (const QString &d : dataDirs())
                if (theme.isEmpty() && QFileInfo(d + QStringLiteral("/icons/") + QLatin1String(t)).isDir())
                    theme = QLatin1String(t);
    }
    theme.remove(QLatin1Char('"'));
    if (!theme.isEmpty())
        QIcon::setThemeName(theme);
    QIcon::setFallbackThemeName(QStringLiteral("hicolor"));
}

QImage AppIconProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    const QString name = QUrl::fromPercentEncoding(id.toUtf8());
    const int px = requestedSize.width() > 0 ? requestedSize.width() : 48;
    QImage img;
    if (name.startsWith(QLatin1Char('/'))) {
        img = QIcon(name).pixmap(px, px).toImage();
    } else if (!name.isEmpty()) {
        QIcon icon = QIcon::fromTheme(name);
        if (icon.isNull()) {
            // /usr/share/pixmaps fallback
            for (const QString &d : dataDirs())
                for (const char *ext : {".svg", ".png", ".xpm"}) {
                    const QString f = d + QStringLiteral("/pixmaps/") + name + QLatin1String(ext);
                    if (icon.isNull() && QFileInfo::exists(f))
                        icon = QIcon(f);
                }
        }
        if (!icon.isNull())
            img = icon.pixmap(px, px).toImage();
    }
    if (img.isNull()) {
        img = QImage(1, 1, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
    }
    if (size)
        *size = img.size();
    return img;
}
