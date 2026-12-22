#include "recent.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <QXmlStreamReader>

#include <algorithm>
#include <functional>

namespace Recent {

namespace {

QString uriFor(const QString &path)
{
    return QString::fromLatin1(QUrl::fromLocalFile(path).toEncoded(QUrl::FullyEncoded));
}

QString attributeValue(const QString &tag, const QString &name)
{
    const QRegularExpression rx(QStringLiteral("\\b%1=\"([^\"]*)\"").arg(name));
    QString v = rx.match(tag).captured(1);
    v.replace(QLatin1String("&lt;"), QLatin1String("<")).replace(QLatin1String("&gt;"), QLatin1String(">"))
     .replace(QLatin1String("&quot;"), QLatin1String("\"")).replace(QLatin1String("&apos;"), QLatin1String("'"))
     .replace(QLatin1String("&amp;"), QLatin1String("&"));
    return v;
}

// Walks over every <bookmark> in the file as text, so whatever other apps put inside them
// survives untouched. `edit` gets the local path and the element; returning an empty string
// drops it. `extra` is added at the end.
bool rewrite(const std::function<QString(const QString &path, const QString &element)> &edit, const QString &extra)
{
    QString text;
    QFile f(file());
    if (f.open(QIODevice::ReadOnly))
        text = QString::fromUtf8(f.readAll());
    f.close();
    if (!text.contains(QLatin1String("</xbel>"))) {
        // Something is there but it isn't a list we understand: leave it alone.
        if (!text.trimmed().isEmpty() && !text.contains(QLatin1String("<xbel")))
            return false;
        text = QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<xbel version=\"1.0\"\n"
                              "      xmlns:bookmark=\"http://www.freedesktop.org/standards/desktop-bookmarks\"\n"
                              "      xmlns:mime=\"http://www.freedesktop.org/standards/shared-mime-info\"\n>\n</xbel>\n");
    }
    // (`<bookmark:application>` is something else: the space matters.)
    static const QRegularExpression element(QStringLiteral("[ \\t]*<bookmark\\s[^>]*?(?:/>|>.*?</bookmark>)[ \\t]*\\n?"),
                                            QRegularExpression::DotMatchesEverythingOption);
    QString out;
    qsizetype at = 0;
    auto it = element.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        out += QStringView(text).mid(at, m.capturedStart() - at);
        const QString el = m.captured(0);
        const QUrl url(attributeValue(el.left(el.indexOf(QLatin1Char('>'))), QStringLiteral("href")));
        out += url.isLocalFile() ? edit(url.toLocalFile(), el) : el;
        at = m.capturedEnd();
    }
    out += QStringView(text).mid(at);
    out.insert(out.lastIndexOf(QLatin1String("</xbel>")), extra);

    QDir().mkpath(QFileInfo(file()).absolutePath());
    QSaveFile save(file());
    if (!save.open(QIODevice::WriteOnly))
        return false;
    save.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    save.write(out.toUtf8());
    return save.commit();
}

QString setAttribute(QString element, const QString &name, const QString &value)
{
    const qsizetype end = element.indexOf(QLatin1Char('>'));
    QString tag = element.left(end);
    const QRegularExpression rx(QStringLiteral("\\b%1=\"[^\"]*\"").arg(name));
    const QString attr = name + QStringLiteral("=\"") + value.toHtmlEscaped() + QLatin1Char('"');
    if (tag.contains(rx))
        tag.replace(rx, attr);
    else
        tag.insert(tag.endsWith(QLatin1Char('/')) ? tag.size() - 1 : tag.size(), QLatin1Char(' ') + attr);
    return tag + element.mid(end);
}

} // namespace

QString file()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/recently-used.xbel");
}

bool enabled()
{
    return QSettings().value(QStringLiteral("view/recent"), true).toBool();
}

QVector<Item> items()
{
    QHash<QString, qint64> newest;
    QFile f(file());
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QXmlStreamReader xml(&f);
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement || xml.qualifiedName() != QLatin1String("bookmark"))
            continue;
        const auto a = xml.attributes();
        const QUrl url(a.value(QLatin1String("href")).toString());
        if (!url.isLocalFile())
            continue;
        qint64 when = 0;
        for (const char *key : { "added", "modified", "visited" }) {
            const QDateTime t = QDateTime::fromString(a.value(QLatin1String(key)).toString(), Qt::ISODate);
            if (t.isValid())
                when = std::max(when, t.toMSecsSinceEpoch());
        }
        qint64 &slot = newest[QDir::cleanPath(url.toLocalFile())];
        slot = std::max(slot, when);
    }
    QVector<Item> out;
    out.reserve(newest.size());
    for (auto it = newest.cbegin(); it != newest.cend(); ++it)
        out.append({ it.key(), it.value() });
    std::sort(out.begin(), out.end(), [](const Item &a, const Item &b) {
        return a.when != b.when ? a.when > b.when : a.path < b.path;
    });
    return out;
}

void add(const QStringList &paths)
{
    if (!enabled() || paths.isEmpty())
        return;
    QSet<QString> left;
    for (const QString &p : paths)
        if (QFileInfo(p).isFile())
            left.insert(p);
    if (left.isEmpty())
        return;
    const QString now = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzz000Z"));
    const QSet<QString> all = left;
    // Known files only get a new time; the rest are added below, so read once first.
    for (const Item &i : items())
        left.remove(i.path);
    QString extra;
    QMimeDatabase db;
    for (const QString &p : std::as_const(left)) {
        const QString mime = db.mimeTypeForFile(p, QMimeDatabase::MatchExtension).name();
        extra += QStringLiteral("  <bookmark href=\"%1\" added=\"%2\" modified=\"%2\" visited=\"%2\">\n"
                                "    <info>\n      <metadata owner=\"http://freedesktop.org\">\n"
                                "        <mime:mime-type type=\"%3\"/>\n"
                                "        <bookmark:applications>\n"
                                "          <bookmark:application name=\"kansio\" exec=\"&apos;kansio %u&apos;\" modified=\"%2\" count=\"1\"/>\n"
                                "        </bookmark:applications>\n"
                                "      </metadata>\n    </info>\n  </bookmark>\n")
                     .replace(QLatin1String("%u"), QLatin1String("\x01"))
                     .arg(uriFor(p).toHtmlEscaped(), now, mime.toHtmlEscaped())
                     .replace(QLatin1Char('\x01'), QLatin1String("%u"));
    }
    rewrite([&](const QString &path, const QString &el) {
        if (!all.contains(QDir::cleanPath(path)))
            return el;
        return setAttribute(setAttribute(el, QStringLiteral("modified"), now), QStringLiteral("visited"), now);
    }, extra);
}

void remove(const QStringList &paths)
{
    const QSet<QString> gone(paths.cbegin(), paths.cend());
    rewrite([&](const QString &path, const QString &el) { return gone.contains(QDir::cleanPath(path)) ? QString() : el; }, {});
}

void rename(const QString &from, const QString &to)
{
    rewrite([&](const QString &path, const QString &el) {
        const QString p = QDir::cleanPath(path);
        return p == from ? setAttribute(el, QStringLiteral("href"), uriFor(to)) : el;
    }, {});
}

void clear()
{
    // Network entries go too: "clear" means all of it.
    QSaveFile save(file());
    if (!save.open(QIODevice::WriteOnly))
        return;
    save.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    save.write("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<xbel version=\"1.0\"\n"
               "      xmlns:bookmark=\"http://www.freedesktop.org/standards/desktop-bookmarks\"\n"
               "      xmlns:mime=\"http://www.freedesktop.org/standards/shared-mime-info\"\n>\n</xbel>\n");
    save.commit();
}

}
