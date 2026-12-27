/*
 * Copyright (C) 2018 Purism SPC
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <glib-object.h>

G_BEGIN_DECLS

/**
 * PhoshWWanRegState:
 * @PHOSH_WWAN_REG_STATE_UNKNOWN: Registration state is unknown
 * @PHOSH_WWAN_REG_STATE_IDLE: Not registered and not searching
 * @PHOSH_WWAN_REG_STATE_SEARCHING: Searching for a network
 * @PHOSH_WWAN_REG_STATE_DENIED: Registration denied by network
 * @PHOSH_WWAN_REG_STATE_REGISTERED: Registered on home or roaming network
 * @PHOSH_WWAN_REG_STATE_EMERGENCY_ONLY: Emergency calls only
 *
 * Cellular 3GPP registration state reported by a `PhoshWWan` backend.
 */
typedef enum {
  PHOSH_WWAN_REG_STATE_UNKNOWN = 0,
  PHOSH_WWAN_REG_STATE_IDLE,
  PHOSH_WWAN_REG_STATE_SEARCHING,
  PHOSH_WWAN_REG_STATE_DENIED,
  PHOSH_WWAN_REG_STATE_REGISTERED,
  PHOSH_WWAN_REG_STATE_EMERGENCY_ONLY,
} PhoshWWanRegState;

#define PHOSH_TYPE_WWAN (phosh_wwan_get_type())
G_DECLARE_INTERFACE (PhoshWWan, phosh_wwan, PHOSH, WWAN, GObject)

/**
 * PhoshWWanInterface:
 * @parent_iface: The parent interface
 * @get_signal_quality: Get the current signal quality
 * @get_access_tec: Get the current access technology (2G, 3G, ...)
 * @is_unlocked: whether the SIM in the modem is locked
 * @has_sim: Whether there's a sim in the modem
 * @is_present: whether a modem is present at all
 * @is_enabled: whether a modem is enabled
 * @get_operator: Get the current network operator name
 * @get_reg_state: Get the current 3GPP registration state
 *
 * The list of virtual functions for the `PhoshWWan` interface. Interface
 * are required to implement all virtual functions.
 */

struct _PhoshWWanInterface
{
  GTypeInterface parent_iface;

  guint             (*get_signal_quality) (PhoshWWan *self);
  const char*       (*get_access_tec)     (PhoshWWan *self);
  gboolean          (*is_unlocked)        (PhoshWWan *self);
  gboolean          (*has_sim)            (PhoshWWan *self);
  gboolean          (*is_present)         (PhoshWWan *self);
  gboolean          (*is_enabled)         (PhoshWWan *self);
  const char*       (*get_operator)       (PhoshWWan *self);
  PhoshWWanRegState (*get_reg_state)      (PhoshWWan *self);
};

guint             phosh_wwan_get_signal_quality (PhoshWWan* self);
const char*       phosh_wwan_get_access_tec     (PhoshWWan* self);
gboolean          phosh_wwan_is_unlocked        (PhoshWWan* self);
gboolean          phosh_wwan_has_sim            (PhoshWWan* self);
gboolean          phosh_wwan_is_present         (PhoshWWan* self);
gboolean          phosh_wwan_is_enabled         (PhoshWWan *self);
const char       *phosh_wwan_get_operator       (PhoshWWan *self);
PhoshWWanRegState phosh_wwan_get_reg_state      (PhoshWWan *self);

/* Implemented in PhoshWWanManager */
void          phosh_wwan_set_enabled        (PhoshWWan *self, gboolean enabled);
void          phosh_wwan_set_data_enabled   (PhoshWWan *self, gboolean enabled);
gboolean      phosh_wwan_has_data           (PhoshWWan *self);
