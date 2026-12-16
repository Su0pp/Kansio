#include "checksum.h"

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QRegularExpression>
#include <QThreadPool>
#include <algorithm>

namespace {

QCryptographicHash::Algorithm algoFor(const QString &name)
{
    if (name == QLatin1String("SHA-512")) return QCryptographicHash::Sha512;
    if (name == QLatin1String("SHA-1")) return QCryptographicHash::Sha1;
    if (name == QLatin1String("MD5")) return QCryptographicHash::Md5;
    return QCryptographicHash::Sha256;
}

} // namespace

Checksum::Checksum(QObject *parent) : QObject(parent) {}

Checksum::~Checksum()
{
    if (m_cancel) m_cancel->store(true);
}

void Checksum::setPath(const QString &p)
{
    if (p == m_path) return;
    m_path = p;
    reset();
    emit pathChanged();
}

void Checksum::setAlgorithm(const QString &a)
{
    if (a == m_algorithm) return;
    m_algorithm = a;
    reset();
    emit algorithmChanged();
}

void Checksum::reset()
{
    cancel();
    m_result.clear();
    m_error.clear();
    m_progress = 0;
    emit stateChanged();
}

void Checksum::cancel()
{
    ++m_generation;
    if (m_cancel) m_cancel->store(true);
    m_cancel.reset();
    if (m_running) {
        m_running = false;
        emit stateChanged();
    }
}

void Checksum::start()
{
    cancel();
    m_result.clear();
    m_error.clear();
    m_progress = 0;
    m_running = true;
    emit stateChanged();

    auto flag = std::make_shared<std::atomic_bool>(false);
    m_cancel = flag;
    const int gen = m_generation;
    const QString path = m_path;
    const auto algo = algoFor(m_algorithm);
    QPointer<Checksum> self(this);
    auto report = [self, gen](qreal progress, const QString &result, const QString &error, bool done) {
        QMetaObject::invokeMethod(self, [=]() {
            if (!self || gen != self->m_generation) return;
            self->m_progress = progress;
            if (done) {
                self->m_running = false;
                self->m_result = result;
                self->m_error = error;
            }
            emit self->stateChanged();
        }, Qt::QueuedConnection);
    };
    QThreadPool::globalInstance()->start([path, algo, flag, report]() {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            report(0, {}, f.errorString(), true);
            return;
        }
        QCryptographicHash hash(algo);
        const qint64 total = std::max<qint64>(1, f.size());
        qint64 done = 0;
        QElapsedTimer tick;
        tick.start();
        QByteArray buf(1 << 20, Qt::Uninitialized);
        while (!f.atEnd()) {
            if (flag->load()) return;
            const qint64 n = f.read(buf.data(), buf.size());
            if (n < 0) {
                report(0, {}, f.errorString(), true);
                return;
            }
            hash.addData(QByteArrayView(buf.constData(), n));
            done += n;
            if (tick.elapsed() > 100) {
                tick.restart();
                report(qreal(done) / total, {}, {}, false);
            }
        }
        report(1, QString::fromLatin1(hash.result().toHex()), {}, true);
    });
}

QString Checksum::algorithmForLength(int n)
{
    switch (n) {
    case 32: return QStringLiteral("MD5");
    case 40: return QStringLiteral("SHA-1");
    case 64: return QStringLiteral("SHA-256");
    case 128: return QStringLiteral("SHA-512");
    default: return {};
    }
}

QVariantMap Checksum::published(const QString &path)
{
    const QFileInfo fi(path);
    const QDir dir = fi.dir();
    const QString name = fi.fileName();
    struct Cand { QString file; QString algo; };
    const QList<Cand> cands{
        { name + QStringLiteral(".sha256"), QStringLiteral("SHA-256") },
        { name + QStringLiteral(".sha256sum"), QStringLiteral("SHA-256") },
        { name + QStringLiteral(".sha512"), QStringLiteral("SHA-512") },
        { name + QStringLiteral(".sha1"), QStringLiteral("SHA-1") },
        { name + QStringLiteral(".md5"), QStringLiteral("MD5") },
        { QStringLiteral("SHA256SUMS"), QStringLiteral("SHA-256") },
        { QStringLiteral("sha256sums.txt"), QStringLiteral("SHA-256") },
        { QStringLiteral("SHA512SUMS"), QStringLiteral("SHA-512") },
        { QStringLiteral("SHA1SUMS"), QStringLiteral("SHA-1") },
        { QStringLiteral("MD5SUMS"), QStringLiteral("MD5") },
        { QStringLiteral("md5sums.txt"), QStringLiteral("MD5") },
    };
    static const QRegularExpression line(QStringLiteral("^\\s*([0-9a-fA-F]{32,128})\\s+\\*?(.*?)\\s*$"));
    static const QRegularExpression bsd(QStringLiteral("^\\s*(SHA256|SHA512|SHA1|MD5)\\s*\\((.*)\\)\\s*=\\s*([0-9a-fA-F]+)\\s*$"));
    for (const Cand &c : cands) {
        QFile f(dir.filePath(c.file));
        if (!f.exists() || f.size() > 1024 * 1024 || !f.open(QIODevice::ReadOnly | QIODevice::Text))
            continue;
        const QStringList lines = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'));
        const bool single = c.file.startsWith(name);
        for (const QString &l : lines) {
            QString hash, file;
            if (auto m = line.match(l); m.hasMatch()) {
                hash = m.captured(1);
                file = m.captured(2);
            } else if (auto b = bsd.match(l); b.hasMatch()) {
                hash = b.captured(3);
                file = b.captured(2);
            } else {
                continue;
            }
            if (algorithmForLength(int(hash.size())).isEmpty())
                continue;
            if (single ? (file.isEmpty() || QFileInfo(file).fileName() == name) : QFileInfo(file).fileName() == name)
                return { { QStringLiteral("algorithm"), algorithmForLength(int(hash.size())) },
                         { QStringLiteral("hash"), hash.toLower() },
                         { QStringLiteral("source"), c.file } };
        }
    }
    return {};
}
