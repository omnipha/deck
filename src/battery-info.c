/*
 * Copyright (C) 2018 Purism SPC
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Author: Guido Günther <agx@sigxcpu.org>
 */

/* Battery Info widget */

#define G_LOG_DOMAIN "phosh-battery-info"

#include "phosh-config.h"

#include "battery-info.h"
#include "battery-manager.h"
#include "shell-priv.h"

#include <math.h>

/**
 * PhoshBatteryInfo:
 *
 * A widget to display the battery status
 */

enum {
  PROP_0,
  PROP_SHOW_DETAIL,
  PROP_SHOW_SUPPLY_INFO,
  PROP_PRESENT,
  PROP_LAST_PROP
};
static GParamSpec *props[PROP_LAST_PROP];


typedef struct _PhoshBatteryInfo {
  PhoshStatusIcon      parent;
  PhoshBatteryManager *battery_manager;
  gboolean             present;
  gboolean             show_detail;
  gboolean             show_supply_info;
} PhoshBatteryInfo;


G_DEFINE_TYPE (PhoshBatteryInfo, phosh_battery_info, PHOSH_TYPE_STATUS_ICON)


static char *
format_battery_info (uint     percent,
                     gboolean show_supply_info,
                     gboolean supply_connected,
                     double   supply_voltage,
                     gboolean charging,
                     double   charging_power)
{
  g_autofree char *voltage_str = NULL;
  g_autofree char *power_str = NULL;

  if (!show_supply_info || !supply_connected)
    return g_strdup_printf ("%u%%", percent);

  if (supply_voltage > 0.0) {
    if (fabs (supply_voltage - round (supply_voltage)) < 0.05)
      voltage_str = g_strdup_printf ("%.0f V", round (supply_voltage));
    else
      voltage_str = g_strdup_printf ("%.1f V", supply_voltage);
  }

  if (charging && charging_power >= 0.0)
    power_str = g_strdup_printf ("%.1f W", charging_power);

  if (voltage_str && power_str)
    return g_strdup_printf ("%u%%\n%s · %s", percent, voltage_str, power_str);

  if (voltage_str)
    return g_strdup_printf ("%u%% · %s", percent, voltage_str);

  if (power_str)
    return g_strdup_printf ("%u%% · %s", percent, power_str);

  return g_strdup_printf ("%u%%", percent);
}


static void
update_info (PhoshBatteryInfo *self)
{
  uint percent = 0;
  gboolean supply_connected = FALSE;
  double supply_voltage = 0.0;
  gboolean charging = FALSE;
  double charging_power = -1.0;
  g_autofree char *info = NULL;

  if (self->battery_manager) {
    g_object_get (self->battery_manager,
                  "percent", &percent,
                  "supply-connected", &supply_connected,
                  "supply-voltage", &supply_voltage,
                  "charging", &charging,
                  "charging-power", &charging_power,
                  NULL);
  }

  info = format_battery_info (percent,
                              self->show_supply_info,
                              supply_connected,
                              supply_voltage,
                              charging,
                              charging_power);
  phosh_status_icon_set_info (PHOSH_STATUS_ICON (self), info);
}


static void
on_battery_manager_changed (PhoshBatteryInfo *self)
{
  update_info (self);
}


static void
phosh_battery_info_set_present (PhoshBatteryInfo *self, gboolean present)
{
  g_return_if_fail (PHOSH_IS_BATTERY_INFO (self));

  if (self->present == present)
    return;

  self->present = !!present;
  g_object_notify_by_pspec (G_OBJECT (self), props[PROP_PRESENT]);
}


static void
phosh_battery_info_set_property (GObject      *object,
                                 guint         property_id,
                                 const GValue *value,
                                 GParamSpec   *pspec)
{
  PhoshBatteryInfo *self = PHOSH_BATTERY_INFO (object);

  switch (property_id) {
  case PROP_SHOW_DETAIL:
    phosh_battery_info_set_show_detail (self, g_value_get_boolean (value));
    break;
  case PROP_SHOW_SUPPLY_INFO:
    phosh_battery_info_set_show_supply_info (self, g_value_get_boolean (value));
    break;
  case PROP_PRESENT:
    phosh_battery_info_set_present (self, g_value_get_boolean (value));
    break;
  default:
    G_OBJECT_WARN_INVALID_PROPERTY_ID (object, property_id, pspec);
    break;
  }
}


static void
phosh_battery_info_get_property (GObject    *object,
                                 guint       property_id,
                                 GValue     *value,
                                 GParamSpec *pspec)
{
  PhoshBatteryInfo *self = PHOSH_BATTERY_INFO (object);

  switch (property_id) {
  case PROP_SHOW_DETAIL:
    g_value_set_boolean (value, self->show_detail);
    break;
  case PROP_SHOW_SUPPLY_INFO:
    g_value_set_boolean (value, self->show_supply_info);
    break;
  case PROP_PRESENT:
    g_value_set_boolean (value, self->present);
    break;
  default:
    G_OBJECT_WARN_INVALID_PROPERTY_ID (object, property_id, pspec);
    break;
  }
}


static void
phosh_battery_info_dispose (GObject *object)
{
  PhoshBatteryInfo *self = PHOSH_BATTERY_INFO (object);

  g_clear_object (&self->battery_manager);

  G_OBJECT_CLASS (phosh_battery_info_parent_class)->dispose (object);
}


static void
phosh_battery_info_class_init (PhoshBatteryInfoClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

  object_class->get_property = phosh_battery_info_get_property;
  object_class->set_property = phosh_battery_info_set_property;
  object_class->dispose = phosh_battery_info_dispose;

  gtk_widget_class_set_css_name (widget_class, "phosh-battery-info");

  /**
   * PhoshBatteryInfo:show-detail
   *
   * Whether to show battery percentage detail
   */
  props[PROP_SHOW_DETAIL] =
    g_param_spec_boolean ("show-detail", "", "",
                          FALSE,
                          G_PARAM_CONSTRUCT |
                          G_PARAM_READWRITE |
                          G_PARAM_STATIC_STRINGS);
  /**
   * PhoshBatteryInfo:show-supply-info
   *
   * Whether to show negotiated supply voltage and charging power in info
   */
  props[PROP_SHOW_SUPPLY_INFO] =
    g_param_spec_boolean ("show-supply-info", "", "",
                          FALSE,
                          G_PARAM_READWRITE |
                          G_PARAM_EXPLICIT_NOTIFY |
                          G_PARAM_STATIC_STRINGS);
  /**
   * PhoshBatteryInfo:present
   *
   * Whether battery information is present
   */
  props[PROP_PRESENT] =
    g_param_spec_boolean ("present", "", "",
                          FALSE,
                          G_PARAM_READWRITE |
                          G_PARAM_EXPLICIT_NOTIFY |
                          G_PARAM_STATIC_STRINGS);

  g_object_class_install_properties (object_class, PROP_LAST_PROP, props);
}


static void
phosh_battery_info_init (PhoshBatteryInfo *self)
{
  GtkWidget *percentage_label = gtk_label_new (NULL);
  PhoshShell *shell = phosh_shell_get_default ();
  PhoshBatteryManager *battery_manager = phosh_shell_get_battery_manager (shell);

  self->battery_manager = g_object_ref (battery_manager);

  phosh_status_icon_set_extra_widget (PHOSH_STATUS_ICON (self), percentage_label);
  g_object_bind_property (self,
                          "show-detail",
                          percentage_label,
                          "visible",
                          G_BINDING_SYNC_CREATE);

  g_object_bind_property (self,
                          "info",
                          phosh_status_icon_get_extra_widget (PHOSH_STATUS_ICON (self)),
                          "label",
                          G_BINDING_SYNC_CREATE);

  phosh_status_icon_set_info (PHOSH_STATUS_ICON (self), "0%");
  phosh_status_icon_set_icon_name (PHOSH_STATUS_ICON (self), "battery-missing-symbolic");

  g_object_bind_property (battery_manager,
                          "present",
                          self,
                          "present",
                          G_BINDING_SYNC_CREATE);

  g_object_bind_property (battery_manager,
                          "icon-name",
                          self,
                          "icon-name",
                          G_BINDING_SYNC_CREATE);

  g_signal_connect_object (battery_manager,
                           "notify::percent",
                           G_CALLBACK (on_battery_manager_changed),
                           self,
                           G_CONNECT_SWAPPED);
  g_signal_connect_object (battery_manager,
                           "notify::supply-connected",
                           G_CALLBACK (on_battery_manager_changed),
                           self,
                           G_CONNECT_SWAPPED);
  g_signal_connect_object (battery_manager,
                           "notify::supply-voltage",
                           G_CALLBACK (on_battery_manager_changed),
                           self,
                           G_CONNECT_SWAPPED);
  g_signal_connect_object (battery_manager,
                           "notify::charging",
                           G_CALLBACK (on_battery_manager_changed),
                           self,
                           G_CONNECT_SWAPPED);
  g_signal_connect_object (battery_manager,
                           "notify::charging-power",
                           G_CALLBACK (on_battery_manager_changed),
                           self,
                           G_CONNECT_SWAPPED);

  update_info (self);
}


GtkWidget *
phosh_battery_info_new (void)
{
  return g_object_new (PHOSH_TYPE_BATTERY_INFO, NULL);
}


void
phosh_battery_info_set_show_detail (PhoshBatteryInfo *self, gboolean show)
{
  g_return_if_fail (PHOSH_IS_BATTERY_INFO (self));

  if (self->show_detail == show)
    return;

  self->show_detail = !!show;
  g_object_notify_by_pspec (G_OBJECT (self), props[PROP_SHOW_DETAIL]);
}


gboolean
phosh_battery_info_get_show_detail (PhoshBatteryInfo *self)
{
  g_return_val_if_fail (PHOSH_IS_BATTERY_INFO (self), FALSE);

  return self->show_detail;
}


void
phosh_battery_info_set_show_supply_info (PhoshBatteryInfo *self, gboolean show)
{
  g_return_if_fail (PHOSH_IS_BATTERY_INFO (self));

  show = !!show;
  if (self->show_supply_info == show)
    return;

  self->show_supply_info = show;
  update_info (self);
  g_object_notify_by_pspec (G_OBJECT (self), props[PROP_SHOW_SUPPLY_INFO]);
}


gboolean
phosh_battery_info_get_show_supply_info (PhoshBatteryInfo *self)
{
  g_return_val_if_fail (PHOSH_IS_BATTERY_INFO (self), FALSE);

  return self->show_supply_info;
}
