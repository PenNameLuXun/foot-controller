#pragma once

#include "profile_library.h"

#include <optional>

class QWidget;

std::optional<FootSensorPosition> editSensorPosition(FootSensorPosition position, QWidget *parent);
