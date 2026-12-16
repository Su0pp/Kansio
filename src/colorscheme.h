#pragma once

#include <QColor>
#include <QFileSystemWatcher>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantAnimation>
#include <QVariantMap>

// The app's colours. "tokyonight" is the built-in Tokyo Night palette; "wallpaper"
// takes one source colour from the wallpaper shell-new set on this monitor and turns
// the palette towards it: accents and surfaces are rotated to its hue, the semantic
// colours (red, green, yellow…) only lean towards it, so they keep their meaning.
//
// Where the wallpaper comes from, first match wins:
//   1. $XDG_STATE_HOME/shell-new/palette.json   {"source": "#rrggbb"}  (a palette shell-new chose)
//   2. $XDG_STATE_HOME/shell-new/wallpapers     lines "MONITOR|/path" ("" = every monitor)
//   3. `hyprctl hyprpaper listactive`           lines "MONITOR = /path"
// The state folder is watched, so a new wallpaper re-themes the app straight away.
class ColorScheme : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(QString screenName READ screenName WRITE setScreenName NOTIFY screenNameChanged)
    // Colour role name -> colour, blended while a change animates.
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY colorsChanged)
    Q_PROPERTY(bool fromWallpaper READ fromWallpaper NOTIFY stateChanged)
    Q_PROPERTY(QString wallpaper READ wallpaper NOTIFY stateChanged)
    Q_PROPERTY(QColor source READ source NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)

public:
    explicit ColorScheme(QObject *parent = nullptr);

    QString mode() const { return m_mode; }
    void setMode(const QString &mode);
    QString screenName() const { return m_screen; }
    void setScreenName(const QString &name);
    QVariantMap colors() const { return m_shown; }
    bool fromWallpaper() const { return m_mode == QLatin1String("wallpaper") && m_source.isValid(); }
    QString wallpaper() const { return m_wallpaper; }
    QColor source() const { return m_source; }
    bool busy() const { return m_busy; }

    Q_INVOKABLE void refresh();

    // Exposed for tests.
    static QColor sourceFromImage(const QImage &image);
    static QVariantMap tokyoNight();
    static QVariantMap derive(const QColor &source);

signals:
    void modeChanged();
    void screenNameChanged();
    void colorsChanged();
    void stateChanged();

private:
    void findWallpaper();
    void useWallpaper(const QString &path);
    void sourceReady(const QString &path, const QColor &source, int generation);
    void setTarget(const QVariantMap &target, bool animate);
    QString stateDir() const;

    QString m_mode = QStringLiteral("wallpaper");
    QString m_screen;
    QString m_wallpaper;
    QColor m_source;
    bool m_busy = false;
    int m_generation = 0;
    QVariantMap m_from, m_to, m_shown;
    QVariantAnimation m_anim;
    QFileSystemWatcher m_watch;
    QTimer m_debounce;
};
