#pragma once

#include <QString>

class QSettings;

namespace startup {
enum class State { Disabled, CurrentApp, OtherPath };

State state(QSettings &settings, const QString &executable);
bool setEnabled(QSettings &settings, const QString &executable, bool enabled);
QString listenerPath(const QString &executable);
bool removeLegacyLogin(QSettings &settings);
}
