/*
 * Copyright (C) 2026 Omnipha
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "monitor-manager.h"

G_BEGIN_DECLS

gboolean phosh_monitor_manager_has_powered_off_outputs (PhoshMonitorManager *self);
void     phosh_monitor_manager_wake_outputs            (PhoshMonitorManager *self);

G_END_DECLS
