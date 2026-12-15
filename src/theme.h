#pragma once
#include <QObject>
#include <QFileSystemWatcher>
#include <QTimer>
#include <QProcess>

class Theme : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString accent READ accent NOTIFY changed)
    Q_PROPERTY(QString foreground READ foreground NOTIFY changed)
    Q_PROPERTY(int radius READ radius NOTIFY changed)
    Q_PROPERTY(bool light READ light NOTIFY changed)
    // Chrome tokens from the [app] section of Omarchy's staged shell.toml: the
    // corners, border and shadow the panels, dialogs and buttons draw with.
    // Without the section they fall back to Hyprland's rounding, no border, and
    // a shadow, which is how Monologue drew before.
    Q_PROPERTY(int appRadius READ appRadius NOTIFY changed)
    Q_PROPERTY(int appBorderWidth READ appBorderWidth NOTIFY changed)
    Q_PROPERTY(bool appShadow READ appShadow NOTIFY changed)
public:
    explicit Theme(const QString &currentDirectory = {}, QObject *parent = nullptr, const QString &hyprctl = {});
    ~Theme() override;
    int radius() const { return m_radius; }
    QString accent() const { return m_accent; }
    bool light() const { return m_light; }
    int appRadius() const { return m_appRadius; }
    int appBorderWidth() const { return m_appBorderWidth; }
    bool appShadow() const { return m_appShadow; }
    QString foreground() const;
    static QString readAccent(const QString &path);
    static bool readLight(const QString &path);
    static QString contrastingColor(const QString &color);
signals:
    void changed();
private:
    void reload();
    void refreshRounding();
    static void readAppChrome(const QString &shellConfig, bool *section, int *radius, int *borderWidth, bool *shadow);
    QString m_hyprctl;
    int m_radius = 0;
    QProcess m_roundingProcess;
    QTimer m_roundingPoll, m_roundingTimeout;
    QString m_directory;
    QString m_accent = "#FFD60A";
    bool m_light = false;
    int m_appRadius = 0;
    int m_appBorderWidth = 0;
    bool m_appShadow = true;
    // Whether the staged shell.toml carries an [app] section: while it doesn't,
    // the chrome follows Hyprland's rounding as it changes.
    bool m_shellAppSection = false;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
};
