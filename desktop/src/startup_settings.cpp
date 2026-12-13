#include "startup_settings.h"
#include "device_startup_windows.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>

namespace {
const auto entry = QString::fromWCharArray(FOOT_DEVICE_RUN_VALUE);
const auto legacyEntry = QStringLiteral("STM32 Foot Controller");

QString command(const QString &executable)
{
    return QStringLiteral("\"%1\"").arg(QDir::toNativeSeparators(startup::listenerPath(executable)));
}
}

QString startup::listenerPath(const QString &executable)
{
    return QFileInfo(executable).dir().filePath(QString::fromWCharArray(FOOT_DEVICE_LISTENER_NAME));
}

bool startup::removeLegacyLogin(QSettings &settings)
{
    if (settings.value(legacyEntry).toString().endsWith(QStringLiteral("\" --start-in-tray"), Qt::CaseInsensitive)) {
        settings.remove(legacyEntry);
        settings.sync();
    }
    return settings.status() == QSettings::NoError;
}

startup::State startup::state(QSettings &settings, const QString &executable)
{
    const QString value = settings.value(entry).toString();
    if (value.isEmpty()) return State::Disabled;
    return value.compare(command(executable), Qt::CaseInsensitive) == 0 ? State::CurrentApp
                                                                      : State::OtherPath;
}

bool startup::setEnabled(QSettings &settings, const QString &executable, bool enabled)
{
    if (enabled) {
        const auto value = command(executable);
        if (executable.isEmpty() || executable.contains(QChar('"')) || value.size() > 260) return false;
        settings.setValue(entry, value);
    } else {
        settings.remove(entry);
    }
    settings.sync();
    return settings.status() == QSettings::NoError &&
           state(settings, executable) == (enabled ? State::CurrentApp : State::Disabled);
}
