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
    using startup::State;
    if (startup::state(settings, executable) != State::Disabled ||
        !startup::setEnabled(settings, executable, true) ||
        settings.value(QStringLiteral("STM32 Foot Controller")).toString() !=
            QStringLiteral("\"%1\" --start-in-tray").arg(QDir::toNativeSeparators(executable)) ||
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
