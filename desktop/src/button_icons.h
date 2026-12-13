#pragma once

#include <QIcon>

enum class UiIcon {
    Apply, Save, Level, Center, Defaults, Import, Export, Record, Cancel,
    KeyboardOn, KeyboardOff, Open, Quit, Add, Delete,
};

QIcon uiIcon(UiIcon icon);
