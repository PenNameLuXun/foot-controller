#include "startup_settings.h"

#include <QDir>
#include <QSettings>
#include <QTemporaryDir>

#include <cstdlib>

int main()
{
    QTemporaryDir directory(QDir::current().filePath(QStringLiteral("startup-settings-XXXXXX")));
    if (!directory.isValid()) return EXIT_FAILURE;
    QSettings settings(directory.filePath(QStringLiteral("startup.ini")), QSettings::IniFormat);
    const auto executable = QStringLiteral("C:/Apps/Foot Controller/foot-controller.exe");
    const auto alternative = QStringLiteral("D:/Portable/foot-controller.exe");
    const auto legacyEntry = QStringLiteral("STM32 Foot Controller");
    settings.setValue(legacyEntry, QStringLiteral("\"%1\" --start-in-tray").arg(executable));
    settings.setValue(QStringLiteral("Other App"), QStringLiteral("keep"));
    using startup::State;
    if (!startup::removeLegacyLogin(settings) || settings.contains(legacyEntry) ||
        settings.value(QStringLiteral("Other App")).toString() != QStringLiteral("keep") ||
        startup::state(settings, executable) != State::Disabled ||
        !startup::setEnabled(settings, executable, true) ||
        settings.value(QStringLiteral("STM32 Foot Controller Device Listener")).toString() !=
            QStringLiteral("\"%1\"").arg(QDir::toNativeSeparators(QStringLiteral("C:/Apps/Foot Controller/foot-device-listener.exe"))) ||
        startup::state(settings, executable) != State::CurrentApp ||
        startup::state(settings, alternative) != State::OtherPath ||
        !startup::setEnabled(settings, alternative, true) ||
        startup::state(settings, alternative) != State::CurrentApp ||
        !startup::setEnabled(settings, alternative, false) ||
        startup::state(settings, alternative) != State::Disabled) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
