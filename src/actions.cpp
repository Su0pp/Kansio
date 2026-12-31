#include "actions.h"
#include "outside.h"
#include "apps.h"
#include "fileops.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <QUuid>

#include <algorithm>
#include <csignal>
#include <unistd.h>

namespace {

// Runs a command with the variables expand() uses.
//   $1 command  $2 "each" or "once"  $3 the folder the user is in  $4 "hold", "app" or ""  $5... paths
const char kRunner[] = R"SH(
cmd=$1 how=$2 KANSIO_FOLDER=$3 hold=$4
shift 4
status=0
if [ "$how" = each ]; then
    for KANSIO_FILE do
        KANSIO_FOLDER=${KANSIO_FILE%/*}
        [ -n "$KANSIO_FOLDER" ] || KANSIO_FOLDER=/
        KANSIO_NAME=${KANSIO_FILE##*/}
        case $KANSIO_NAME in
            ?*.tar.?*) KANSIO_STEM=${KANSIO_NAME%.tar.*} KANSIO_EXT=tar.${KANSIO_NAME##*.} ;;
            ?*.?*) KANSIO_STEM=${KANSIO_NAME%.*} KANSIO_EXT=${KANSIO_NAME##*.} ;;
            *) KANSIO_STEM=$KANSIO_NAME KANSIO_EXT= ;;
        esac
        export KANSIO_FILE KANSIO_FOLDER KANSIO_NAME KANSIO_STEM KANSIO_EXT
        # An app stays open; the next file doesn't wait for it to be closed.
        if [ "$hold" = app ]; then
            ( cd "$KANSIO_FOLDER" && exec sh -c "$cmd" kansio "$@" ) &
            continue
        fi
        ( cd "$KANSIO_FOLDER" && exec sh -c "$cmd" kansio "$@" ) || status=$?
    done
else
    export KANSIO_FOLDER
    ( cd "$KANSIO_FOLDER" && exec sh -c "$cmd" kansio "$@" ) || status=$?
fi
if [ "$hold" = hold ]; then
    if [ "$status" = 0 ]; then printf '\nDone. '; else printf '\nFailed (exit code %s). ' "$status"; fi
    printf 'Press Enter to close.'
    read -r _
fi
exit "$status"
)SH";

QStringList splitExtensions(const QString &s)
{
    QStringList out;
    static const QRegularExpression sep(QStringLiteral("[,;\\s]+"));
    for (QString e : s.split(sep, Qt::SkipEmptyParts)) {
        while (e.startsWith(QLatin1Char('*')) || e.startsWith(QLatin1Char('.')))
            e.remove(0, 1);
        if (!e.isEmpty())
            out << e.toLower();
    }
    return out;
}

// What an item counts as in `types`.
QSet<QString> typesOf(const QString &path)
{
    if (QFileInfo(path).isDir())
        return {QStringLiteral("any"), QStringLiteral("folder")};
    QSet<QString> t{QStringLiteral("any"), QStringLiteral("file")};
    static const QMimeDatabase db;
    // By name first; files without a telling name are looked into.
    QMimeType m = db.mimeTypeForFile(path, QMimeDatabase::MatchExtension);
    if (m.isDefault())
        m = db.mimeTypeForFile(path);
    const QString n = m.name();
    for (const char *k : {"image", "video", "audio"})
        if (n.startsWith(QLatin1String(k) + QLatin1Char('/')))
            t << QLatin1String(k);
    if (m.inherits(QStringLiteral("text/plain")))
        t << QStringLiteral("text");
    if (FileOps::instance() && FileOps::instance()->isArchive(path))
        t << QStringLiteral("archive");
    return t;
}

} // namespace

struct Actions::Run {
    int job = 0;
    QString name, command;
    bool each = false;
    QStringList paths;
    QString folder;
    int at = 0, failed = 0;
    QString lastError;
    QByteArray output;
    QPointer<QProcess> proc;
    bool cancelled = false;
};

Actions::Actions(QObject *parent)
    : QObject(parent)
    , m_file(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/kansio/actions.json"))
{
    reload();
    // Made in QML after FileOps in practice; the call makes sure of it either way.
    QTimer::singleShot(0, this, [this] {
        if (FileOps *ops = FileOps::instance()) {
            connect(ops, &FileOps::pauseRequested, this, [this](int id, bool on) {
                for (Run *r : std::as_const(m_runs))
                    if (r->job == id && r->proc && r->proc->processId() > 0)
                        ::kill(-pid_t(r->proc->processId()), on ? SIGSTOP : SIGCONT);
            });
            connect(ops, &FileOps::cancelRequested, this, [this](int id) {
                for (Run *r : std::as_const(m_runs)) {
                    if (r->job != id || r->cancelled)
                        continue;
                    r->cancelled = true;
                    if (!r->proc)
                        continue;
                    // The command and everything it started (see setpgid below)
                    const pid_t pid = pid_t(r->proc->processId());
                    if (pid <= 0)
                        continue;
                    ::kill(-pid, SIGTERM);
                    ::kill(-pid, SIGCONT); // a paused one only notices once it runs again
                    QTimer::singleShot(3000, r->proc, [pid] { ::kill(-pid, SIGKILL); });
                }
            });
        }
    });
}

Actions::~Actions()
{
    for (Run *r : std::as_const(m_runs)) {
        if (r->proc) {
            r->proc->disconnect(this);
            if (r->proc->processId() > 0) {
                ::kill(-pid_t(r->proc->processId()), SIGTERM);
                ::kill(-pid_t(r->proc->processId()), SIGCONT);
            }
        }
        delete r;
    }
}

// ---------------------------------------------------------------- the list

void Actions::reload()
{
    const QFileInfo fi(m_file);
    const qint64 mtime = fi.exists() ? fi.lastModified().toMSecsSinceEpoch() : 0;
    if (mtime == m_readAt)
        return;
    m_readAt = mtime;
    QVariantList list;
    m_broken = false;
    QFile f(m_file);
    if (fi.exists()) {
        QJsonParseError err;
        const QJsonDocument doc = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll(), &err) : QJsonDocument();
        if (!doc.isArray()) {
            m_broken = true;
            // Later, once somebody can be listening.
            QTimer::singleShot(0, this, [this] {
                emit message(QStringLiteral("Couldn't read %1, so custom actions are off").arg(m_file), true);
            });
        }
        for (const QJsonValue &v : doc.array()) {
            QVariantMap a = v.toObject().toVariantMap();
            if (a.value("name").toString().trimmed().isEmpty() || a.value("command").toString().trimmed().isEmpty())
                continue;
            if (a.value("id").toString().isEmpty())
                a["id"] = QUuid::createUuid().toString(QUuid::WithoutBraces);
            if (a.value("types").toStringList().isEmpty() && a.value("extensions").toString().isEmpty())
                a["types"] = QStringList{QStringLiteral("any")};
            list << a;
        }
    }
    if (list != m_list) {
        m_list = list;
        emit listChanged();
    }
}

void Actions::write()
{
    emit listChanged();
    if (m_broken) {
        emit message(QStringLiteral("Not saved: %1 has a mistake in it. Fix or delete it first").arg(m_file), true);
        return;
    }
    QDir().mkpath(QFileInfo(m_file).path());
    QSaveFile f(m_file);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(QJsonArray::fromVariantList(m_list)).toJson());
        if (f.commit()) {
            m_readAt = QFileInfo(m_file).lastModified().toMSecsSinceEpoch();
            return;
        }
    }
    emit message(QStringLiteral("Couldn't save custom actions: %1").arg(f.errorString()), true);
}

void Actions::save(const QVariantMap &action)
{
    reload();
    // Through JSON, so it's the same as after reading it back.
    QVariantMap a = QJsonObject::fromVariantMap(action).toVariantMap();
    if (a.value("id").toString().isEmpty())
        a["id"] = QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool found = false;
    for (QVariant &v : m_list) {
        if (v.toMap().value("id") == a.value("id")) {
            v = a;
            found = true;
        }
    }
    if (!found)
        m_list << a;
    write();
}

void Actions::remove(const QString &id)
{
    reload();
    m_list.removeIf([&](const QVariant &v) { return v.toMap().value("id").toString() == id; });
    write();
}

void Actions::moveUp(const QString &id)
{
    reload();
    for (int i = 1; i < m_list.size(); ++i) {
        if (m_list[i].toMap().value("id").toString() == id) {
            m_list.swapItemsAt(i, i - 1);
            write();
            return;
        }
    }
}

QVariantList Actions::forPaths(const QStringList &paths)
{
    reload();
    if (m_list.isEmpty() || paths.isEmpty())
        return {};
    struct Item { QSet<QString> types; QString lower; };
    QList<Item> items;
    items.reserve(paths.size());
    // Which kinds are there? Looked up once per ending: a big selection has few of them.
    QHash<QString, QSet<QString>> byEnding;
    for (const QString &p : paths) {
        const QString suffix = QFileInfo(p).suffix();
        const bool dir = QFileInfo(p).isDir();
        const QString key = dir ? QStringLiteral("/") : suffix;
        const bool cache = dir || !suffix.isEmpty();
        auto it = cache ? byEnding.constFind(key) : byEnding.constEnd();
        const QSet<QString> t = it != byEnding.constEnd() ? *it : typesOf(p);
        if (cache)
            byEnding.insert(key, t);
        items.append({t, dir ? QString() : p.toLower()});
    }
    QVariantList out;
    for (const QVariant &v : std::as_const(m_list)) {
        const QVariantMap a = v.toMap();
        const QStringList types = a.value("types").toStringList();
        const QStringList exts = splitExtensions(a.value("extensions").toString());
        const bool all = std::all_of(items.cbegin(), items.cend(), [&](const Item &i) {
            for (const QString &t : types)
                if (i.types.contains(t)) return true;
            for (const QString &e : exts)
                if (i.lower.endsWith(QLatin1Char('.') + e)) return true;
            return false;
        });
        if (all)
            out << a;
    }
    return out;
}

// ---------------------------------------------------------------- the command

bool Actions::perFile(const QString &command)
{
    static const QRegularExpression re(QStringLiteral("\\{(file|name|stem|ext)\\}"));
    for (auto it = re.globalMatch(command); it.hasNext();) {
        const auto m = it.next();
        // ${name} is a shell variable, not a placeholder.
        if (m.capturedStart() == 0 || command[m.capturedStart() - 1] != QLatin1Char('$'))
            return true;
    }
    return false;
}

QString Actions::expand(const QString &command)
{
    static const QHash<QString, QString> vars{
        {QStringLiteral("file"), QStringLiteral("KANSIO_FILE")}, {QStringLiteral("name"), QStringLiteral("KANSIO_NAME")},
        {QStringLiteral("stem"), QStringLiteral("KANSIO_STEM")}, {QStringLiteral("ext"), QStringLiteral("KANSIO_EXT")},
        {QStringLiteral("folder"), QStringLiteral("KANSIO_FOLDER")}, {QStringLiteral("files"), QString()}};
    // Follows the shell's quoting, so a placeholder is written the way its place needs.
    enum Ctx { Plain, Double, Single, Paren, Tick };
    QList<Ctx> st{Plain};
    QString out;
    for (int i = 0; i < command.size(); ++i) {
        const QChar c = command[i];
        const Ctx at = st.last();
        if (c == QLatin1Char('{') && (i == 0 || command[i - 1] != QLatin1Char('$'))) {
            const int end = command.indexOf(QLatin1Char('}'), i);
            const auto v = end < 0 ? vars.constEnd() : vars.constFind(command.mid(i + 1, end - i - 1));
            if (v != vars.constEnd()) {
                const QString var = QStringLiteral("${") + *v + QLatin1Char('}');
                if (v->isEmpty())
                    out += at == Double ? QStringLiteral("$*") : at == Single ? QStringLiteral("'\"$*\"'") : QStringLiteral("\"$@\"");
                else
                    out += at == Double ? var : at == Single ? QStringLiteral("'\"") + var + QStringLiteral("\"'")
                                                             : QLatin1Char('"') + var + QLatin1Char('"');
                i = end;
                continue;
            }
        }
        out += c;
        if (at == Single) {
            if (c == QLatin1Char('\''))
                st.removeLast();
        } else if (c == QLatin1Char('\\')) {
            if (i + 1 < command.size())
                out += command[++i];
        } else if (c == QLatin1Char('"')) {
            if (at == Double) st.removeLast();
            else st << Double;
        } else if (c == QLatin1Char('`')) {
            if (st.contains(Tick)) {
                while (st.last() != Tick) st.removeLast();
                st.removeLast();
            } else {
                st << Tick;
            }
        } else if (c == QLatin1Char('(')) {
            if (at != Double || (i > 0 && command[i - 1] == QLatin1Char('$')))
                st << Paren;
        } else if (c == QLatin1Char(')')) {
            if (at == Paren) st.removeLast();
        } else if (c == QLatin1Char('\'') && at != Double) {
            st << Single;
        }
    }
    return out;
}

QVariantMap Actions::check(const QString &command) const
{
    if (command.trimmed().isEmpty())
        return {};
    auto sh = [](const QStringList &args, QString *err) {
        QProcess p;
        p.setStandardInputFile(QProcess::nullDevice());
        p.start(QStringLiteral("sh"), args);
        if (!p.waitForFinished(2000)) {
            p.kill();
            p.waitForFinished(500);
            return 0; // no verdict
        }
        if (err)
            *err = QString::fromUtf8(p.readAllStandardError()).trimmed().section(QLatin1Char('\n'), 0, 0);
        return p.exitCode();
    };
    QString err;
    // -n only reads the command, it runs nothing.
    if (sh({QStringLiteral("-n"), QStringLiteral("-c"), expand(command)}, &err) != 0) {
        err.remove(QRegularExpression(QStringLiteral("^\\S*sh: (-c: )?(line )?\\d+: ")));
        return {{QStringLiteral("error"), err.isEmpty() ? QStringLiteral("The shell can't read this") : QStringLiteral("Shell: ") + err}};
    }
    static const QRegularExpression first(QStringLiteral("^\\s*([A-Za-z0-9_./+-]+)(\\s|$)"));
    const QString program = first.match(command).captured(1);
    if (!program.isEmpty()
        && sh({QStringLiteral("-c"), QStringLiteral("command -v -- \"$1\" >/dev/null"), QStringLiteral("sh"), program}, nullptr) != 0)
        return {{QStringLiteral("warning"), QStringLiteral("“%1” isn't installed").arg(program)}};
    return {};
}

QVariantList Actions::examples() const
{
    auto a = [](const char *name, const char *icon, const char *command, const QStringList &types, const char *mode) {
        return QVariant(QVariantMap{{"name", QString::fromUtf8(name)}, {"icon", QLatin1String(icon)},
                                    {"command", QString::fromUtf8(command)}, {"types", types},
                                    {"extensions", QString()}, {"mode", QLatin1String(mode)}, {"confirm", false}});
    };
    return {
        a("Convert to Opus", "music", "ffmpeg -n -i {file} -map 0:a -c:a libopus -b:a 160k {folder}/{stem}.opus",
          {"audio"}, "background"),
        a("Make a smaller video", "videos", "ffmpeg -n -i {file} -c:v libx264 -crf 26 -c:a aac -b:a 160k {folder}/{stem}-small.mp4",
          {"video"}, "background"),
        a("Resize to half", "pictures", "magick {file} -resize 50% {folder}/{stem}-half.{ext}", {"image"}, "background"),
        a("Convert to WebP", "pictures", "magick {file} -quality 85 {folder}/{stem}.webp", {"image"}, "background"),
        a("Open in Editori", "codeTags", "editori {files}", {"text", "folder"}, "app"),
        a("Git history", "history", "git log --stat -- {file}", {"any"}, "terminal"),
    };
}

// ---------------------------------------------------------------- running

void Actions::run(const QVariantMap &action, const QStringList &paths, const QString &folder)
{
    const QString name = action.value("name").toString();
    const QString command = action.value("command").toString();
    const QString mode = action.value("mode").toString();
    const bool each = perFile(command);
    if (command.trimmed().isEmpty() || (each && paths.isEmpty()))
        return;

    if (mode == QLatin1String("app") || mode == QLatin1String("terminal")) {
        const bool term = mode == QLatin1String("terminal");
        QStringList cmd{QStringLiteral("sh"), QStringLiteral("-c"), QString::fromLatin1(kRunner), QStringLiteral("kansio"),
                        expand(command), each ? QStringLiteral("each") : QStringLiteral("once"), folder,
                        term ? QStringLiteral("hold") : QStringLiteral("app")};
        cmd += paths;
        if (term) {
            const QStringList t = Apps::terminalCommand();
            if (t.isEmpty()) {
                emit message(QStringLiteral("No terminal found. Set $TERMINAL to your terminal."), true);
                return;
            }
            cmd = t + cmd;
        }
        QProcess p;
        Outside::prepare(p);
        p.setProgram(cmd.takeFirst());
        p.setArguments(cmd);
        p.setWorkingDirectory(QFileInfo(folder).isDir() ? folder : QDir::homePath());
        p.setStandardInputFile(QProcess::nullDevice());
        p.setStandardOutputFile(QProcess::nullDevice());
        p.setStandardErrorFile(QProcess::nullDevice());
        if (!p.startDetached())
            emit message(QStringLiteral("Couldn't start “%1”").arg(name), true);
        return;
    }

    FileOps *ops = FileOps::instance();
    if (!ops)
        return;
    auto *r = new Run;
    r->name = name;
    r->command = expand(command);
    r->each = each;
    r->paths = paths;
    r->folder = folder;
    r->job = ops->beginOutsideJob(name);
    m_runs << r;
    next(r);
}

// Starts the next file's command, or ends the run.
void Actions::next(Run *r)
{
    const int total = r->each ? int(r->paths.size()) : 1;
    if (r->cancelled || r->at >= total) {
        finish(r);
        return;
    }
    const QStringList now = r->each ? QStringList{r->paths[r->at]} : r->paths;
    if (FileOps *ops = FileOps::instance()) {
        QString detail = now.size() == 1 ? QFileInfo(now.first()).fileName() : QStringLiteral("%1 items").arg(now.size());
        if (total > 1)
            detail = QStringLiteral("%1 of %2  ·  ").arg(r->at + 1).arg(total) + detail;
        ops->updateOutsideJob(r->job, detail, total > 1 ? double(r->at) / total : -1);
    }
    r->output.clear();

    auto *p = new QProcess(this);
    r->proc = p;
    Outside::prepare(*p);
    p->setProcessChannelMode(QProcess::MergedChannels);
    p->setStandardInputFile(QProcess::nullDevice());
    // A process group of its own, so cancelling reaches everything the command started.
    p->setChildProcessModifier([] { ::setpgid(0, 0); });
    connect(p, &QProcess::readyRead, this, [r, p] {
        r->output += p->readAll();
        if (r->output.size() > 8192)
            r->output = r->output.right(4096);
    });
    auto done = [this, r, p](bool ok, const QString &problem) {
        if (r->proc != p)
            return;
        r->proc.clear();
        r->output += p->readAll();
        p->deleteLater();
        ++r->at;
        if (!ok && !r->cancelled) {
            ++r->failed;
            // The last thing a program says is usually why it stopped.
            static const QRegularExpression breaks(QStringLiteral("[\\r\\n]+"));
            const QStringList lines = QString::fromUtf8(r->output).split(breaks, Qt::SkipEmptyParts);
            QString last = problem;
            for (auto it = lines.crbegin(); it != lines.crend(); ++it) {
                if (!it->trimmed().isEmpty()) { last = it->trimmed(); break; }
            }
            last.remove(QRegularExpression(QStringLiteral("^(kansio|sh): ((line )?\\d+: )?")));
            r->lastError = last.size() > 160 ? last.left(157) + QStringLiteral("…") : last;
        }
        next(r);
    };
    connect(p, &QProcess::finished, this, [done](int code, QProcess::ExitStatus st) {
        done(st == QProcess::NormalExit && code == 0,
             st == QProcess::NormalExit ? QStringLiteral("exit code %1").arg(code) : QStringLiteral("it crashed"));
    });
    connect(p, &QProcess::errorOccurred, this, [done](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) done(false, QStringLiteral("couldn't start sh"));
    });
    p->start(QStringLiteral("sh"), QStringList{QStringLiteral("-c"), QString::fromLatin1(kRunner), QStringLiteral("kansio"),
                                               r->command, r->each ? QStringLiteral("each") : QStringLiteral("once"),
                                               r->folder, QString()} + now);
}

void Actions::finish(Run *r)
{
    if (FileOps *ops = FileOps::instance())
        ops->endOutsideJob(r->job);
    if (r->cancelled)
        emit message(QStringLiteral("Stopped “%1”").arg(r->name), false);
    else if (r->failed == 0)
        emit message(QStringLiteral("“%1” is done").arg(r->name), false);
    else if (r->each && r->paths.size() > 1)
        emit message(QStringLiteral("“%1” failed for %2 of %3: %4").arg(r->name).arg(r->failed).arg(r->paths.size()).arg(r->lastError), true);
    else
        emit message(QStringLiteral("“%1” failed: %2").arg(r->name, r->lastError), true);
    m_runs.removeOne(r);
    delete r;
}
