#include "outside.h"

#include <QCoreApplication>
#include <QFileInfo>

namespace Outside {

QProcessEnvironment environment()
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const char *name : {"QT_PLUGIN_PATH", "NIXPKGS_QT6_QML_IMPORT_PATH"}) {
        const QString key = QString::fromLatin1(name);
        if (!env.contains(key))
            continue;
        // The system's own entries are /run/current-system/sw/... and the like.
        QStringList paths = env.value(key).split(QLatin1Char(':'), Qt::SkipEmptyParts);
        paths.removeIf([](const QString &p) { return p.startsWith(QLatin1String("/nix/store/")); });
        if (paths.isEmpty())
            env.remove(key);
        else
            env.insert(key, paths.join(QLatin1Char(':')));
    }
    return env;
}

void prepare(QProcess &p)
{
    p.setProcessEnvironment(environment());
}

bool start(const QString &program, const QStringList &args, const QString &dir)
{
    QProcess p;
    prepare(p);
    p.setProgram(program);
    p.setArguments(args);
    p.setWorkingDirectory(dir);
    return p.startDetached();
}

QString wrapperOf(const QString &program)
{
    const QFileInfo fi(program);
    const QString name = fi.fileName();
    if (!name.startsWith(QLatin1Char('.')) || !name.endsWith(QLatin1String("-wrapped")))
        return program;
    const QString wrapper = fi.path() + QLatin1Char('/') + name.mid(1).chopped(8);
    return QFileInfo::exists(wrapper) ? wrapper : program;
}

QString self()
{
    return wrapperOf(QCoreApplication::applicationFilePath());
}

} // namespace Outside
