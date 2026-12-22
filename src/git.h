#pragma once

#include <QAbstractItemModel>
#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QTimer>
#include <QtQml/qqmlregistration.h>
#include <functional>

// What git says about one folder: the branch, and the state of each item in it.
// Runs the git command, so every repository git can read works (SHA-256 ones too).
//
// Browsing into a folder must never run code from it. A repository's own settings can name
// programs that "git status" starts (core.fsmonitor, filter.*), so those are switched off,
// submodules aren't looked into, and nothing is fetched.
class GitStatus : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged)
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    // The folder's file model: git is asked again when files in it change.
    Q_PROPERTY(QAbstractItemModel *model READ model WRITE setModel NOTIFY modelChanged)
    Q_PROPERTY(bool inRepo READ inRepo NOTIFY changed)
    Q_PROPERTY(QString branch READ branch NOTIFY changed)   // or a short commit id
    Q_PROPERTY(bool detached READ detached NOTIFY changed)
    Q_PROPERTY(int ahead READ ahead NOTIFY changed)
    Q_PROPERTY(int behind READ behind NOTIFY changed)
    Q_PROPERTY(int changes READ changes NOTIFY changed)     // in this folder and below
    // Counts up with every new answer; bind to it to re-read stateOf().
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    explicit GitStatus(QObject *parent = nullptr);
    ~GitStatus() override;

    QString path() const { return m_path; }
    void setPath(const QString &p);
    bool active() const { return m_active; }
    void setActive(bool on);
    QAbstractItemModel *model() const { return m_model; }
    void setModel(QAbstractItemModel *m);
    bool inRepo() const { return !m_info.branch.isEmpty(); }
    QString branch() const { return m_info.branch; }
    bool detached() const { return m_info.detached; }
    int ahead() const { return m_info.ahead; }
    int behind() const { return m_info.behind; }
    int changes() const { return m_info.changes; }
    int revision() const { return m_revision; }

    // "", "modified", "staged", "added", "renamed", "untracked", "conflict". A tracked folder has
    // the most pressing state of what's inside: "conflict", "modified" or "new" (untracked files).
    Q_INVOKABLE QString stateOf(const QString &filePath) const;
    // Asks git again shortly (several calls in a row count as one).
    Q_INVOKABLE void refresh();
    static bool available();

    struct Info {
        QString branch;
        bool detached = false;
        int ahead = 0, behind = 0, changes = 0;
        bool allUntracked = false;       // the folder itself isn't tracked
        QHash<QString, QString> states;  // item name -> state
        bool operator==(const Info &) const = default;
    };
    // Reads "git status --porcelain=v2 --branch -z". `prefix` is the folder's path inside
    // the repository ("" or "a/b/").
    static Info parse(const QByteArray &out, const QString &prefix);

signals:
    void pathChanged();
    void activeChanged();
    void modelChanged();
    void changed();

private:
    void start();
    void run(const QStringList &args, const std::function<void(int, const QByteArray &)> &done);
    void readStatus(bool untracked);
    void stop();
    void set(const Info &info);

    QString m_path;
    bool m_active = false;
    QPointer<QAbstractItemModel> m_model;
    Info m_info;
    int m_revision = 0;
    QString m_infoPath;      // the folder m_info is about

    QTimer m_delay;
    QPointer<QProcess> m_proc;
    bool m_again = false;    // something changed while git was running
    bool m_timedOut = false;
    QString m_prefix;
    QStringList m_overrides; // filter names whose programs are switched off
    QFileSystemWatcher m_watch;
};
