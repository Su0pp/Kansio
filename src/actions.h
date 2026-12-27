#pragma once

#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

// Custom actions: the user's own commands for the right-click menu and the command palette.
// Kept in ~/.config/kansio/actions.json, which may be edited by hand as well.
//
// An action: { id, name, icon, command, types, extensions, mode, confirm, shortcut }
//   icon        a name from Icons.qml
//   command     shell, with {file} {files} {name} {stem} {ext} {folder}
//   types       any of "any" "file" "folder" "image" "video" "audio" "text" "archive"
//   extensions  "png, jpg": also these, whatever `types` says
//   mode        "background" (progress card), "app" (start and forget), "terminal"
//   shortcut    "Ctrl+J"; see shortcuts.h
class Actions : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantList list READ list NOTIFY listChanged)

public:
    explicit Actions(QObject *parent = nullptr);
    ~Actions() override;

    QVariantList list() const { return m_list; }

    // Adds it, or replaces the one with the same id.
    Q_INVOKABLE void save(const QVariantMap &action);
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void moveUp(const QString &id);
    // Picks up changes made to the file by hand or by another window.
    Q_INVOKABLE void reload();
    // The actions that work on all of these.
    Q_INVOKABLE QVariantList forPaths(const QStringList &paths);
    // `folder` is where the user is.
    Q_INVOKABLE void run(const QVariantMap &action, const QStringList &paths, const QString &folder);
    // What's wrong with a command: { error } (can't work), { warning } or {}.
    Q_INVOKABLE QVariantMap check(const QString &command) const;
    // Ready-made actions to start from.
    Q_INVOKABLE QVariantList examples() const;

    // Turns the placeholders into shell variables, quoted for where they stand. File names
    // never become part of the shell's text, so no name can be taken for a command.
    static QString expand(const QString &command);
    // Has {file}, {name}, {stem} or {ext}: runs once for each file.
    static bool perFile(const QString &command);

signals:
    void listChanged();
    void message(const QString &text, bool isError);

private:
    struct Run;
    void next(Run *r);
    void finish(Run *r);
    void write();

    QVariantList m_list;
    QString m_file;
    qint64 m_readAt = -1;  // the file's modification time when it was read
    bool m_broken = false; // the file is there but can't be understood: never overwritten
    QList<Run *> m_runs;
};
