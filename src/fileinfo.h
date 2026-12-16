#pragma once

#include <QFutureWatcher>
#include <QObject>
#include <QVariant>
#include <QtQml/qqmlregistration.h>
#include <atomic>
#include <memory>

// Details for the preview pane, gathered off the GUI thread:
// type, sizes (folders counted recursively, with live progress), dates,
// permissions, owner, image dimensions, link target, a text preview,
// and free space on the drive.
class FileInfoLoader : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(FileInfo)

    Q_PROPERTY(QStringList paths READ paths WRITE setPaths NOTIFY pathsChanged)
    Q_PROPERTY(QVariantMap info READ info NOTIFY infoChanged)
    // True while folder sizes are still being counted.
    Q_PROPERTY(bool counting READ counting NOTIFY infoChanged)

public:
    explicit FileInfoLoader(QObject *parent = nullptr);
    ~FileInfoLoader() override;

    QStringList paths() const { return m_paths; }
    void setPaths(const QStringList &paths);
    // Read the same paths again (after their permissions or owner changed, say).
    Q_INVOKABLE void reload();
    QVariantMap info() const { return m_info; }
    bool counting() const { return m_counting; }

signals:
    void pathsChanged();
    void infoChanged();

private:
    void load();
    void apply(int generation, const QVariantMap &info, bool counting);

    QStringList m_paths;
    QVariantMap m_info;
    bool m_counting = false;
    int m_generation = 0;
    std::shared_ptr<std::atomic<int>> m_current = std::make_shared<std::atomic<int>>(0);
    QFuture<void> m_future;
};
