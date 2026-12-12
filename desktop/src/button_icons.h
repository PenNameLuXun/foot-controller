#pragma once

#include <QIcon>

enum class UiIcon {
    Apply, Save, Level, Center, Defaults, Import, Export, Record, Cancel,
    KeyboardOn, KeyboardOff, Open, Quit,
};

QIcon uiIcon(UiIcon icon);
