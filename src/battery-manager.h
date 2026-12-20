/*
 * Copyright (C) 2025 Phosh.mobi e.V.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "manager.h"

#include <glib-object.h>

G_BEGIN_DECLS

#define PHOSH_TYPE_BATTERY_MANAGER (phosh_battery_manager_get_type ())

G_DECLARE_FINAL_TYPE (PhoshBatteryManager, phosh_battery_manager, PHOSH, BATTERY_MANAGER, PhoshManager)

PhoshBatteryManager *phosh_battery_manager_new (void);
gboolean             phosh_battery_manager_get_supply_connected (PhoshBatteryManager *self);
double               phosh_battery_manager_get_supply_voltage (PhoshBatteryManager *self);
gboolean             phosh_battery_manager_get_charging (PhoshBatteryManager *self);
double               phosh_battery_manager_get_charging_power (PhoshBatteryManager *self);
void                 phosh_battery_manager_set_power_supply_dir (PhoshBatteryManager *self,
                                                                 const char          *path);
void                 phosh_battery_manager_refresh_power_supply (PhoshBatteryManager *self);

G_END_DECLS
