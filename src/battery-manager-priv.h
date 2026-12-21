/*
 * Copyright (C) 2026 Omnipha Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "battery-manager.h"

#include <upower.h>

G_BEGIN_DECLS

void phosh_battery_manager_update_upower_state (PhoshBatteryManager *self,
                                                UpDeviceState        state,
                                                double               percentage);

G_END_DECLS
