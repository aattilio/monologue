// Theme watching follows Omacut (MIT, David Heinemeier Hansson).
#include "theme.h"
#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <cmath>

Theme::Theme(const QString &directory, QObject *parent, const QString &hyprctl) : QObject(parent),
    m_directory(directory.isEmpty() ? QDir::homePath() + "/.local/state/omarchy/current" : directory) {
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(80);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
    connect(&m_debounce, &QTimer::timeout, this, &Theme::reload);
    // Query the effective setting: themes and personal overrides can both set
    // rounding. Never execute or attempt to interpret Hyprland's Lua config.
    m_hyprctl = !hyprctl.isEmpty() ? hyprctl : directory.isEmpty() && !qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE") ? QStandardPaths::findExecutable("hyprctl") : QString();
    m_roundingTimeout.setSingleShot(true);
    m_roundingTimeout.setInterval(500);
    connect(&m_roundingTimeout, &QTimer::timeout, &m_roundingProcess, &QProcess::kill);
    connect(&m_roundingProcess, &QProcess::errorOccurred, this, [this] { m_roundingTimeout.stop(); });
    connect(&m_roundingProcess, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        m_roundingTimeout.stop();
        const auto value = QJsonDocument::fromJson(m_roundingProcess.readAllStandardOutput()).object().value("int");
        if(code != 0 || status != QProcess::NormalExit || !value.isDouble() || value.toInt(-1) < 0) return;
        const int radius = value.toInt();
        if(radius != m_radius) {
            m_radius = radius;
            // While the theme ships no [app] section, the chrome follows the
            // window corners as Hyprland reports them.
            if(!m_shellAppSection) m_appRadius = radius;
            emit changed();
        }
    });
    m_roundingPoll.setInterval(1000);
    connect(&m_roundingPoll, &QTimer::timeout, this, &Theme::refreshRounding);
    if(!m_hyprctl.isEmpty()) m_roundingPoll.start();
    reload();
}
Theme::~Theme() {
    if(m_roundingProcess.state() != QProcess::NotRunning) { m_roundingProcess.kill(); m_roundingProcess.waitForFinished(1000); }
}
void Theme::refreshRounding() {
    if(m_hyprctl.isEmpty() || m_roundingProcess.state() != QProcess::NotRunning) return;
    m_roundingProcess.start(m_hyprctl, {"-j", "getoption", "decoration:rounding"});
    m_roundingTimeout.start();
}

QString Theme::readAccent(const QString &path) {
    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) {
        static const QRegularExpression expression(R"re(^\s*accent\s*=\s*["'](#[0-9a-fA-F]{6})["']\s*(?:#.*)?$)re",
                                                   QRegularExpression::MultilineOption);
        const auto match = expression.match(QString::fromUtf8(file.readAll()));
        if (match.hasMatch()) return match.captured(1);
    }
    return "#FFD60A";
}

// Omarchy themes say whether they're light; anything else, or no Omarchy, is dark.
bool Theme::readLight(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    static const QRegularExpression expression(R"re(^\s*mode\s*=\s*["']light["']\s*(?:#.*)?$)re",
                                               QRegularExpression::MultilineOption);
    return expression.match(QString::fromUtf8(file.readAll())).hasMatch();
}

QString Theme::contrastingColor(const QString &color) {
    const QColor c(color);
    auto linear = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
    const double luminance = .2126 * linear(c.redF()) + .7152 * linear(c.greenF()) + .0722 * linear(c.blueF());
    return luminance > .179 ? "black" : "white";
}
QString Theme::foreground() const { return contrastingColor(m_accent); }

// The [app] section of an Omarchy shell.toml: the chrome tokens its Qt apps
// share. Values may be quoted and may carry a trailing comment.
void Theme::readAppChrome(const QString &shellConfig, bool *section, int *radius, int *borderWidth, bool *shadow) {
    *section = false; *radius = -1; *borderWidth = -1; *shadow = true;
    QFile file(shellConfig);
    if (!file.open(QIODevice::ReadOnly)) return;
    bool inApp = false;
    while (!file.atEnd()) {
        QString line = QString::fromUtf8(file.readLine());
        if (const qsizetype comment = line.indexOf('#'); comment >= 0) line.truncate(comment);
        line = line.trimmed();
        if (line.isEmpty()) continue;
        if (line.startsWith('[')) { inApp = line.compare(QLatin1String("[app]"), Qt::CaseInsensitive) == 0; *section |= inApp; continue; }
        if (!inApp) continue;
        const qsizetype equals = line.indexOf('=');
        if (equals < 0) continue;
        const QString key = line.left(equals).trimmed();
        QString value = line.mid(equals + 1).trimmed();
        if (value.size() >= 2 && ((value.front() == '"' && value.back() == '"') || (value.front() == '\'' && value.back() == '\'')))
            value = value.mid(1, value.size() - 2);
        bool ok = false;
        if (key == QLatin1String("radius")) { const int number = value.toInt(&ok); if (ok && number >= 0) *radius = number; }
        else if (key == QLatin1String("border-width")) { const int number = value.toInt(&ok); if (ok && number >= 0) *borderWidth = number; }
        else if (key == QLatin1String("shadow")) {
            if (value == QLatin1String("false")) *shadow = false;
            else if (value == QLatin1String("true")) *shadow = true;
        }
    }
}

void Theme::reload() {
    refreshRounding();
    const auto paths = m_watcher.files() + m_watcher.directories();
    if (!paths.isEmpty()) m_watcher.removePaths(paths);
    // Watch the parent too: the current or theme symlink can be replaced, and
    // installing Omarchy later should work without restarting this application.
    QString ancestor = m_directory;
    while (!QFileInfo::exists(ancestor) && ancestor != "/") ancestor = QFileInfo(ancestor).absolutePath();
    QStringList candidates{ancestor, QFileInfo(ancestor).absolutePath(), m_directory,
                           m_directory + "/theme", m_directory + "/theme/colors.toml",
                           m_directory + "/theme/shell.toml"};
    candidates.removeDuplicates();
    for (const auto &path : candidates)
        if (QFileInfo::exists(path)) m_watcher.addPath(path);
    const auto accent = readAccent(m_directory + "/theme/colors.toml");
    const bool light = readLight(m_directory + "/theme/colors.toml");
    // Chrome tokens from the staged shell.toml, the file a theme switch
    // replaces. Without its [app] section the chrome keeps today's behavior:
    // Hyprland's rounding, no border, and a shadow.
    bool section = false;
    int chromeRadius = -1, chromeBorder = -1;
    bool chromeShadow = true;
    readAppChrome(m_directory + "/theme/shell.toml", &section, &chromeRadius, &chromeBorder, &chromeShadow);
    m_shellAppSection = section;
    const int appRadius = section && chromeRadius >= 0 ? chromeRadius : m_radius;
    const int appBorderWidth = section && chromeBorder >= 0 ? chromeBorder : 0;
    const bool appShadow = section ? chromeShadow : true;
    if(accent != m_accent || light != m_light || appRadius != m_appRadius
       || appBorderWidth != m_appBorderWidth || appShadow != m_appShadow) {
        m_accent = accent; m_light = light;
        m_appRadius = appRadius; m_appBorderWidth = appBorderWidth; m_appShadow = appShadow;
        emit changed();
    }
}
