#ifndef FOOT_CONFIG_STORE_H
#define FOOT_CONFIG_STORE_H

#include "profile.h"

bool foot_config_load(FootConfiguration *config);
bool foot_config_save(const FootConfiguration *config);
bool foot_config_equal(const FootConfiguration *first, const FootConfiguration *second);

#endif
