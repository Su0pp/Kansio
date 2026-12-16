#pragma once

#include <QFuture>
#include <QObject>
#include <QtQml/qqmlregistration.h>
#include <atomic>
#include <memory>

// Works out a file's checksum (SHA-256, SHA-512, SHA-1 or MD5) on a worker thread,
// with progress and cancelling, for the details pane.
class Checksum : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged)
    Q_PROPERTY(QString algorithm READ algorithm WRITE setAlgorithm NOTIFY algorithmChanged)
    Q_PROPERTY(bool running READ running NOTIFY stateChanged)
    Q_PROPERTY(qreal progress READ progress NOTIFY stateChanged)
    Q_PROPERTY(QString result READ result NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)

public:
    explicit Checksum(QObject *parent = nullptr);
    ~Checksum() override;

    QString path() const { return m_path; }
    void setPath(const QString &p);
    QString algorithm() const { return m_algorithm; }
    void setAlgorithm(const QString &a);
    bool running() const { return m_running; }
    qreal progress() const { return m_progress; }
    QString result() const { return m_result; }
    QString error() const { return m_error; }

    Q_INVOKABLE void start();
    Q_INVOKABLE void cancel();
    // A checksum published next to the file (name.sha256, SHA256SUMS, …), as
    // { algorithm, hash, source }, or an empty map.
    Q_INVOKABLE static QVariantMap published(const QString &path);
    // Which algorithm a pasted checksum is, by its length ("" if none fits).
    Q_INVOKABLE static QString algorithmForLength(int hexLength);

signals:
    void pathChanged();
    void algorithmChanged();
    void stateChanged();

private:
    void reset();

    QString m_path;
    QString m_algorithm = QStringLiteral("SHA-256");
    bool m_running = false;
    qreal m_progress = 0;
    QString m_result, m_error;
    std::shared_ptr<std::atomic_bool> m_cancel;
    int m_generation = 0;
};
