#include "shortcuts.h"

#include <QChar>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeySequence>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>

namespace {

struct Command {
    const char *id;
    const char *section;
    const char *label;
    const char *keys;       // by default, separated by spaces
    bool filesOnly = false; // text fields have their own use for these
};

// The order is the one in the shortcuts window.
const Command kCommands[] = {
    {"open", "Files", "Open", "Return Enter", true},
    {"openWith", "Files", "Open with…", ""},
    {"openTab", "Files", "Open in new tab", ""},
    {"quickLook", "Files", "Quick Look", "Space", true},
    {"cut", "Files", "Cut", "Ctrl+X", true},
    {"copy", "Files", "Copy", "Ctrl+C", true},
    {"paste", "Files", "Paste", "Ctrl+V", true},
    {"copyPath", "Files", "Copy path", ""},
    {"rename", "Files", "Rename", "F2", true},
    {"trash", "Files", "Move to Trash", "Del", true},
    {"deleteForever", "Files", "Delete permanently", "Shift+Del", true},
    {"undo", "Files", "Undo", "Ctrl+Z", true},
    {"redo", "Files", "Redo", "Ctrl+Shift+Z Ctrl+Y", true},
    {"selectAll", "Files", "Select all", "Ctrl+A", true},
    {"newFolder", "Files", "New folder", "Ctrl+Shift+N", true},
    {"newFile", "Files", "New file", "Ctrl+Alt+N"},
    {"extractHere", "Files", "Extract here", ""},
    {"extractTrash", "Files", "Extract here and trash archive", ""},
    {"extractFolder", "Files", "Extract to a folder", ""},
    {"compress", "Files", "Compress…", ""},
    {"permissions", "Files", "Permissions…", ""},
    {"contextMenu", "Files", "Right-click menu", "Menu", true},

    {"back", "Going places", "Back", "Alt+Left"},
    {"forward", "Going places", "Forward", "Alt+Right"},
    {"up", "Going places", "Parent folder", "Alt+Up Backspace"},
    {"home", "Going places", "Home", "Alt+Home"},
    {"location", "Going places", "Type a location", "Ctrl+L"},
    {"search", "Going places", "Search", "Ctrl+F"},
    {"refresh", "Going places", "Reload", "F5 Ctrl+R"},
    {"bookmark", "Going places", "Bookmark this folder", "Ctrl+D"},
    {"copyFolderPath", "Going places", "Copy folder path", ""},
    {"terminal", "Going places", "Open in terminal", ""},
    {"diskUsage", "Going places", "Disk usage", ""},
    {"duplicates", "Going places", "Find duplicates", ""},
    {"connect", "Going places", "Connect to server…", ""},

    {"newTab", "Tabs", "New tab", "Ctrl+T"},
    {"closeTab", "Tabs", "Close tab", "Ctrl+W"},
    {"reopenTab", "Tabs", "Reopen closed tab", "Ctrl+Shift+T"},
    {"nextTab", "Tabs", "Next tab", "Ctrl+Tab Ctrl+PgDown"},
    {"prevTab", "Tabs", "Previous tab", "Ctrl+Shift+Tab Ctrl+PgUp"},
    {"tab1", "Tabs", "Go to tab 1", "Alt+1"},
    {"tab2", "Tabs", "Go to tab 2", "Alt+2"},
    {"tab3", "Tabs", "Go to tab 3", "Alt+3"},
    {"tab4", "Tabs", "Go to tab 4", "Alt+4"},
    {"tab5", "Tabs", "Go to tab 5", "Alt+5"},
    {"tab6", "Tabs", "Go to tab 6", "Alt+6"},
    {"tab7", "Tabs", "Go to tab 7", "Alt+7"},
    {"tab8", "Tabs", "Go to tab 8", "Alt+8"},
    {"tab9", "Tabs", "Go to the last tab", "Alt+9"},

    {"split", "Split view", "Split view", "F3"},
    {"switchSide", "Split view", "Switch to the other side", "F6"},
    {"swapSides", "Split view", "Swap sides", ""},
    {"compare", "Split view", "Compare the sides", "Shift+F3"},
    {"copyOther", "Split view", "Copy to other side", "Shift+F5"},
    {"moveOther", "Split view", "Move to other side", "Shift+F6"},

    {"grid", "View", "Grid view", "Ctrl+1"},
    {"listView", "View", "List view", "Ctrl+2"},
    {"zoomIn", "View", "Zoom in", "Ctrl++ Ctrl+="},
    {"zoomOut", "View", "Zoom out", "Ctrl+-"},
    {"zoomReset", "View", "Reset zoom", "Ctrl+0"},
    {"hidden", "View", "Hidden files", "Ctrl+H"},
    {"thumbs", "View", "Thumbnails", ""},
    {"sort0", "View", "Sort by name", ""},
    {"sort1", "View", "Sort by size", ""},
    {"sort2", "View", "Sort by modified date", ""},
    {"sort3", "View", "Sort by type", ""},
    {"sortDir", "View", "Turn the order around", ""},
    {"group0", "View", "Stop grouping", ""},
    {"group1", "View", "Group by date", ""},
    {"group2", "View", "Group by type", ""},
    {"details", "View", "Details pane", "Ctrl+I"},
    {"sidebar", "View", "Sidebar", "F9"},

    {"palette", "Kansio", "Command palette", "Ctrl+K Ctrl+Shift+P"},
    {"settings", "Kansio", "Settings", "Ctrl+,"},
    {"quit", "Kansio", "Quit", "Ctrl+Q"},
};

QStringList defaultsOf(const Command &c)
{
    return QString::fromLatin1(c.keys).split(QLatin1Char(' '), Qt::SkipEmptyParts);
}

const Command *find(const QString &id)
{
    for (const Command &c : kCommands)
        if (id == QLatin1String(c.id))
            return &c;
    return nullptr;
}

QKeyCombination combination(const QString &key)
{
    const QKeySequence s(key, QKeySequence::PortableText);
    return s.count() == 1 ? s[0] : QKeyCombination(Qt::Key_unknown);
}

// "ctrl+j" -> "Ctrl+J"; "" when it isn't a key
QString normal(const QString &key)
{
    return combination(key).key() == Qt::Key_unknown
        ? QString() : QKeySequence(key, QKeySequence::PortableText).toString(QKeySequence::PortableText);
}

bool isCharacter(int key)
{
    return key > Qt::Key_Space && key < Qt::Key_Escape && QChar::isPrint(uint(key));
}

} // namespace

Shortcuts::Shortcuts(QObject *parent)
    : QObject(parent)
    , m_file(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
             + QStringLiteral("/kansio/shortcuts.json"))
{
    reload();
}

QVariantList Shortcuts::commands() const
{
    QVariantList out;
    for (const Command &c : kCommands)
        out << QVariantMap{{QStringLiteral("id"), QString::fromLatin1(c.id)},
                           {QStringLiteral("label"), QString::fromUtf8(c.label)},
                           {QStringLiteral("section"), QString::fromLatin1(c.section)}};
    return out;
}

void Shortcuts::reload()
{
    QFile f(m_file);
    m_own = {};
    m_broken = false;
    if (f.open(QIODevice::ReadOnly)) {
        QJsonParseError e;
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &e);
        m_broken = e.error != QJsonParseError::NoError || !doc.isObject();
        m_own = doc.object();
    }
    apply();
}

// Works out what every key does. Choices come before defaults, and the first one to have a
// key keeps it.
void Shortcuts::apply()
{
    QHash<QString, QStringList> keys;
    QSet<QString> used;
    auto give = [&](const QString &id, const QStringList &wanted) {
        QStringList &mine = keys[id];
        for (const QString &w : wanted) {
            const QString k = normal(w);
            if (!problem(k).isEmpty() || used.contains(k))
                continue;
            used << k;
            mine << k;
        }
    };
    auto isOwn = [&](const Command &c) {
        const QJsonValue v = m_own.value(QLatin1String(c.id));
        return v.isArray() || v.isString();
    };
    for (const Command &c : kCommands) {
        if (!isOwn(c))
            continue;
        const QJsonValue v = m_own.value(QLatin1String(c.id));
        give(QString::fromLatin1(c.id), v.isString() ? QStringList(v.toString()) : v.toVariant().toStringList());
    }
    for (const Command &c : kCommands)
        if (!isOwn(c))
            give(QString::fromLatin1(c.id), defaultsOf(c));

    QVariantList bindings;
    QVariantMap labels;
    for (const Command &c : kCommands) {
        const QString id = QString::fromLatin1(c.id);
        const QStringList mine = keys.value(id);
        labels[id] = mine.isEmpty() ? QString() : pretty(mine.first());
        for (const QString &k : mine)
            bindings << QVariantMap{{QStringLiteral("key"), k}, {QStringLiteral("id"), id},
                                    {QStringLiteral("filesOnly"), c.filesOnly || filesOnly(k)},
                                    {QStringLiteral("types"), types(k)}};
    }
    m_keys = keys;
    if (bindings != m_bindings) {
        m_bindings = bindings;
        m_labels = labels;
        emit changed();
    }
}

QVariantMap Shortcuts::keyMap() const
{
    QVariantMap out;
    for (const Command &c : kCommands)
        out[QLatin1String(c.id)] = m_keys.value(QLatin1String(c.id));
    return out;
}

QStringList Shortcuts::changedCommands() const
{
    QStringList out;
    for (const Command &c : kCommands)
        if (isChanged(QLatin1String(c.id)))
            out << QString::fromLatin1(c.id);
    return out;
}

bool Shortcuts::isChanged(const QString &id) const
{
    const Command *c = find(id);
    return c && m_keys.value(id) != defaultsOf(*c);
}

void Shortcuts::set(const QString &id, const QStringList &keys)
{
    const Command *c = find(id);
    if (!c)
        return;
    QStringList wanted;
    for (const QString &k : keys)
        if (const QString n = normal(k); !n.isEmpty() && !wanted.contains(n))
            wanted << n;
    for (const Command &other : kCommands) {
        const QString oid = QString::fromLatin1(other.id);
        if (oid == id)
            continue;
        QStringList left = m_keys.value(oid);
        if (left.removeIf([&](const QString &k) { return wanted.contains(k); }) > 0)
            m_own[oid] = QJsonArray::fromStringList(left);
    }
    if (wanted == defaultsOf(*c))
        m_own.remove(id);
    else
        m_own[id] = QJsonArray::fromStringList(wanted);
    apply();
    write();
}

void Shortcuts::reset(const QString &id)
{
    if (const Command *c = find(id))
        set(id, defaultsOf(*c));
}

void Shortcuts::resetAll()
{
    for (const Command &c : kCommands)
        m_own.remove(QLatin1String(c.id));
    apply();
    write();
}

void Shortcuts::write()
{
    if (m_broken) {
        emit message(QStringLiteral("Couldn't save: shortcuts.json has a mistake in it. Fix or remove the file first"), true);
        return;
    }
    QDir().mkpath(QFileInfo(m_file).path());
    QSaveFile f(m_file);
    const QByteArray data = QJsonDocument(m_own).toJson();
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit())
        emit message(QStringLiteral("Couldn't save the shortcuts: %1").arg(f.errorString()), true);
}

QString Shortcuts::fromPress(int key, int modifiers) const
{
    switch (key) {
    case 0: case Qt::Key_unknown:
    case Qt::Key_Control: case Qt::Key_Shift: case Qt::Key_Alt: case Qt::Key_AltGr: case Qt::Key_Meta:
    case Qt::Key_Super_L: case Qt::Key_Super_R: case Qt::Key_Hyper_L: case Qt::Key_Hyper_R:
    case Qt::Key_CapsLock: case Qt::Key_NumLock: case Qt::Key_ScrollLock:
    case Qt::Key_Multi_key: case Qt::Key_Mode_switch:
        return {};
    case Qt::Key_Backtab:
        key = Qt::Key_Tab;
        modifiers |= Qt::ShiftModifier;
        break;
    }
    if (key >= Qt::Key_Dead_Grave && key <= Qt::Key_Dead_Longsolidusoverlay)
        return {};
    Qt::KeyboardModifiers m(modifiers);
    m &= Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier;
    // "?" is Shift and another key, and which one depends on the keyboard.
    if (isCharacter(key) && !QChar::isLetterOrNumber(uint(key)))
        m &= ~Qt::KeyboardModifiers(Qt::ShiftModifier);
    return normal(QKeySequence(QKeyCombination(m, Qt::Key(key))).toString(QKeySequence::PortableText));
}

bool Shortcuts::matches(const QString &id, int key, int modifiers) const
{
    const QString k = fromPress(key, modifiers);
    return !k.isEmpty() && m_keys.value(id).contains(k);
}

QString Shortcuts::problem(const QString &key) const
{
    const QKeyCombination c = combination(key);
    const bool plain = !(c.keyboardModifiers() & ~Qt::KeyboardModifiers(Qt::ShiftModifier));
    switch (c.key()) {
    case Qt::Key_unknown:
        return QStringLiteral("That key can't be used");
    case Qt::Key_Escape:
        return QStringLiteral("Esc always closes and clears things");
    case Qt::Key_Tab:
        return plain ? QStringLiteral("Tab moves between parts of the window") : QString();
    case Qt::Key_Left: case Qt::Key_Right: case Qt::Key_Up: case Qt::Key_Down:
    case Qt::Key_Home: case Qt::Key_End: case Qt::Key_PageUp: case Qt::Key_PageDown:
        return plain ? QStringLiteral("That key moves through the files. It works together with Ctrl or Alt") : QString();
    default:
        return {};
    }
}

QVariantMap Shortcuts::owner(const QString &key, const QVariantList &actions) const
{
    if (key.isEmpty())
        return {};
    for (const Command &c : kCommands)
        if (m_keys.value(QLatin1String(c.id)).contains(key))
            return {{QStringLiteral("id"), QString::fromLatin1(c.id)}, {QStringLiteral("label"), QString::fromUtf8(c.label)}};
    for (const QVariant &v : actions) {
        const QVariantMap a = v.toMap();
        if (normal(a.value(QStringLiteral("shortcut")).toString()) == key)
            return {{QStringLiteral("id"), QStringLiteral("action:") + a.value(QStringLiteral("id")).toString()},
                    {QStringLiteral("label"), a.value(QStringLiteral("name"))}};
    }
    return {};
}

bool Shortcuts::filesOnly(const QString &key) const
{
    const QKeyCombination c = combination(key);
    const bool plain = !(c.keyboardModifiers() & ~Qt::KeyboardModifiers(Qt::ShiftModifier));
    return plain && !(c.key() >= Qt::Key_F1 && c.key() <= Qt::Key_F35);
}

bool Shortcuts::types(const QString &key) const
{
    return filesOnly(key) && isCharacter(combination(key).key());
}

QString Shortcuts::pretty(const QString &key) const
{
    const QKeyCombination c = combination(key);
    if (c.key() == Qt::Key_unknown)
        return {};
    static const QHash<int, QString> names{
        {Qt::Key_Left, QStringLiteral("←")}, {Qt::Key_Right, QStringLiteral("→")},
        {Qt::Key_Up, QStringLiteral("↑")}, {Qt::Key_Down, QStringLiteral("↓")},
        {Qt::Key_Return, QStringLiteral("Enter")}, {Qt::Key_Enter, QStringLiteral("Enter (keypad)")},
        {Qt::Key_Delete, QStringLiteral("Delete")}, {Qt::Key_Insert, QStringLiteral("Insert")}};
    QString out;
    const Qt::KeyboardModifiers m = c.keyboardModifiers();
    if (m & Qt::MetaModifier)
        out += QStringLiteral("Super+");
    if (m & Qt::ControlModifier)
        out += QStringLiteral("Ctrl+");
    if (m & Qt::AltModifier)
        out += QStringLiteral("Alt+");
    if (m & Qt::ShiftModifier)
        out += QStringLiteral("Shift+");
    return out + names.value(c.key(), QKeySequence(c.key()).toString(QKeySequence::PortableText));
}
