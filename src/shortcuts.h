#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// Which key does what. Keys are written the way QKeySequence does ("Ctrl+Shift+T").
// Only changes are kept, in ~/.config/kansio/shortcuts.json: { "command": ["key", ...] }.
// Keys of custom actions are kept with the action instead ("shortcut", see actions.h).
class Shortcuts : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Everything a key can be given to: [{ id, label, section }], in order
    Q_PROPERTY(QVariantList commands READ commands CONSTANT)
    // [{ key, id, filesOnly, types }]. filesOnly: not while a text field or anything else has
    // the keyboard. types: the key is a character, which otherwise jumps to a file by name.
    Q_PROPERTY(QVariantList bindings READ bindings NOTIFY changed)
    // { id: "Ctrl+T" }: the first key of each command, for menus and tips
    Q_PROPERTY(QVariantMap labels READ labels NOTIFY changed)
    // { id: ["Ctrl+T", ...] }
    Q_PROPERTY(QVariantMap keyMap READ keyMap NOTIFY changed)
    // The ones that differ from the defaults
    Q_PROPERTY(QStringList changedCommands READ changedCommands NOTIFY changed)

public:
    explicit Shortcuts(QObject *parent = nullptr);

    QVariantList commands() const;
    QVariantList bindings() const { return m_bindings; }
    QVariantMap labels() const { return m_labels; }
    QVariantMap keyMap() const;
    QStringList changedCommands() const;

    Q_INVOKABLE QStringList keys(const QString &id) const { return m_keys.value(id); }
    bool isChanged(const QString &id) const;
    // Any other command that has one of these keys loses it.
    Q_INVOKABLE void set(const QString &id, const QStringList &keys);
    Q_INVOKABLE void reset(const QString &id);
    Q_INVOKABLE void resetAll();
    // Picks up changes made to the file by hand or by another window.
    Q_INVOKABLE void reload();

    // The key for a key press, or "" while only Ctrl, Shift and the like are down.
    Q_INVOKABLE QString fromPress(int key, int modifiers) const;
    Q_INVOKABLE bool matches(const QString &id, int key, int modifiers) const;
    // Why this key can't be used, or "".
    Q_INVOKABLE QString problem(const QString &key) const;
    // What has this key: { id, label } or {}. Custom actions are "action:<id>".
    Q_INVOKABLE QVariantMap owner(const QString &key, const QVariantList &actions) const;
    Q_INVOKABLE bool filesOnly(const QString &key) const;
    Q_INVOKABLE bool types(const QString &key) const;
    Q_INVOKABLE QString pretty(const QString &key) const;

signals:
    void changed();
    void message(const QString &text, bool isError);

private:
    void apply();
    void write();

    QString m_file;
    QJsonObject m_own;     // as in the file, unknown commands included
    bool m_broken = false; // the file is there but can't be understood: never overwritten
    QHash<QString, QStringList> m_keys;
    QVariantList m_bindings;
    QVariantMap m_labels;
};
