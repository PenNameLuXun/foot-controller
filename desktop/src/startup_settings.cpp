#include "startup_settings.h"

#include <QDir>
#include <QSettings>

namespace {
const auto entry = QStringLiteral("STM32 Foot Controller");

QString command(const QString &executable)
{
    return QStringLiteral("\"%1\" --start-in-tray").arg(QDir::toNativeSeparators(executable));
}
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
