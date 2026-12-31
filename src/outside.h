#pragma once

#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

// Starting other programs the way they'd start by themselves.
//
// On NixOS (and wherever Nix installed Kansio) a small wrapper starts it with the paths of
// its own Qt plugins in the environment. Other apps mustn't get those: they may use another
// version of Qt, and would load plugins that don't fit it.
namespace Outside {

QProcessEnvironment environment();
void prepare(QProcess &p);
bool start(const QString &program, const QStringList &args, const QString &dir = QString());

// This program, by the name others should start it with.
QString self();
QString wrapperOf(const QString &program);

} // namespace Outside
