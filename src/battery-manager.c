/*
 * Copyright (C) 2025 Phosh.mobi e.V.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Author: Guido Günther <agx@sigxcpu.org>
 */

#define G_LOG_DOMAIN "phosh-battery-manager"

#include "phosh-config.h"
#include "battery-manager.h"
#include "battery-manager-priv.h"
#include "util.h"

#include "upower.h"

#include <gudev/gudev.h>

#include <errno.h>
#include <math.h>

#define POWER_SUPPLY_SUBSYSTEM "power_supply"
#define DEFAULT_POWER_SUPPLY_DIR "/sys/class/power_supply"
#define CHARGING_REFRESH_INTERVAL_SECS 3

/**
 * PhoshBatteryManager:
 *
 * Track batteries and their charging state
 */

enum {
  PROP_0,
  PROP_PRESENT,
  PROP_ICON_NAME,
  PROP_PERCENT,
  PROP_SUPPLY_CONNECTED,
  PROP_SUPPLY_VOLTAGE,
  PROP_CHARGING,
  PROP_CHARGING_POWER,
  PROP_LAST_PROP
};
static GParamSpec *props[PROP_LAST_PROP];

struct _PhoshBatteryManager {
  PhoshManager  parent;

  UpClient     *upower;
  UpDevice     *device;
  GUdevClient  *udev_client;
  GCancellable *cancel;
  guint         refresh_id;

  char         *power_supply_dir;

  gboolean      present;
  char         *icon_name;
  uint          percent;

  gboolean      upower_unavailable;
  gboolean      upower_state_known;
  UpDeviceState upower_state;
  double        upower_percentage;
  gboolean      upower_charging;
  gboolean      upower_discharging_or_full;

  gboolean      sysfs_charging;
  gboolean      sysfs_full;
  gboolean      sysfs_batt_present;
  uint          sysfs_batt_capacity;
  gint64        batt_voltage_uv;
  gint64        batt_current_ua;

  gboolean      supply_connected;
  double        supply_voltage;
  gboolean      charging;
  double        charging_power;
};
G_DEFINE_TYPE (PhoshBatteryManager, phosh_battery_manager, PHOSH_TYPE_MANAGER)


static char *
read_sysfs_string (const char *device_dir, const char *attr)
{
  g_autofree char *path = g_build_filename (device_dir, attr, NULL);
  g_autofree char *contents = NULL;

  if (!g_file_get_contents (path, &contents, NULL, NULL))
    return NULL;

  g_strstrip (contents);
  if (*contents == '\0')
    return NULL;

  return g_steal_pointer (&contents);
}


static gboolean
read_sysfs_int64 (const char *device_dir, const char *attr, gint64 *out)
{
  g_autofree char *contents = read_sysfs_string (device_dir, attr);
  char *endptr = NULL;
  gint64 val;

  if (!contents)
    return FALSE;

  errno = 0;
  val = g_ascii_strtoll (contents, &endptr, 10);
  if (errno == ERANGE || endptr == contents || *endptr != '\0')
    return FALSE;

  *out = val;
  return TRUE;
}


static int
get_supply_priority (const char *type, const char *usb_type)
{
  if (g_strcmp0 (type, "USB") == 0) {
    if (usb_type && strstr (usb_type, "[PD]"))
      return 3;
    return 2;
  }

  return 1;
}


static const char *
get_effective_power_supply_dir (PhoshBatteryManager *self)
{
  const char *env_dir;

  if (self->power_supply_dir)
    return self->power_supply_dir;

  env_dir = g_getenv ("PHOSH_POWER_SUPPLY_DIR");
  if (env_dir && *env_dir)
    return env_dir;

  return DEFAULT_POWER_SUPPLY_DIR;
}


static int
get_smallest_ten (double percentage)
{
  percentage = CLAMP (percentage, 0.0, 100.0);
  return floor (percentage / 10.0) * 10;
}


static void
update_battery_presentation (PhoshBatteryManager *self,
                             double               percentage,
                             gboolean             is_charging,
                             gboolean             is_charged)
{
  int smallest_ten;
  uint percent;
  g_autofree char *icon_name = NULL;

  percentage = CLAMP (percentage, 0.0, 100.0);
  smallest_ten = get_smallest_ten (percentage);
  is_charged = is_charged || (is_charging && smallest_ten == 100);

  if (is_charged) {
    icon_name = g_strdup ("battery-level-100-charged-symbolic");
  } else {
    if (is_charging)
      icon_name = g_strdup_printf ("battery-level-%d-charging-symbolic", smallest_ten);
    else
      icon_name = g_strdup_printf ("battery-level-%d-symbolic", smallest_ten);
  }

  if (g_strcmp0 (self->icon_name, icon_name)) {
    g_free (self->icon_name);
    self->icon_name = g_steal_pointer (&icon_name);
    g_debug ("New icon: %s", self->icon_name);
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_ICON_NAME]);
  }

  percent = (uint) (percentage + 0.5);
  if (self->percent != percent) {
    self->percent = percent;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_PERCENT]);
  }
}


static gboolean
on_charging_refresh_timeout (gpointer data)
{
  PhoshBatteryManager *self = PHOSH_BATTERY_MANAGER (data);

  phosh_battery_manager_refresh_power_supply (self);
  return G_SOURCE_CONTINUE;
}


static void
apply_upower_state (PhoshBatteryManager *self,
                    UpDeviceState        state,
                    double               percentage)
{
  gboolean is_charging;
  gboolean is_charged;

  is_charging = state == UP_DEVICE_STATE_CHARGING;
  is_charged = state == UP_DEVICE_STATE_FULLY_CHARGED;

  if (self->supply_connected && state == UP_DEVICE_STATE_PENDING_CHARGE) {
    if (get_smallest_ten (percentage) == 100)
      is_charged = TRUE;
    else
      is_charging = TRUE;
  }

  self->upower_charging = is_charging;
  self->upower_discharging_or_full =
    (state == UP_DEVICE_STATE_DISCHARGING || state == UP_DEVICE_STATE_FULLY_CHARGED);

  update_battery_presentation (self, percentage, is_charging, is_charged);
}


static void
sync_charging_state (PhoshBatteryManager *self)
{
  gboolean charging;
  double charging_power = -1.0;

  if (!self->supply_connected) {
    charging = FALSE;
  } else if (self->device != NULL || self->upower_state_known) {
    charging = self->upower_charging ||
               (self->sysfs_charging && !self->upower_discharging_or_full);
  } else {
    charging = self->sysfs_charging;
  }

  if (charging && self->batt_voltage_uv > 0 && self->batt_current_ua >= 0)
    charging_power = ((double) self->batt_voltage_uv * (double) self->batt_current_ua) / 1e12;

  if (self->charging != charging) {
    self->charging = charging;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_CHARGING]);
  }

  if ((self->charging_power < 0.0) != (charging_power < 0.0) ||
      (charging_power >= 0.0 && fabs (self->charging_power - charging_power) > 1e-6)) {
    self->charging_power = charging_power;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_CHARGING_POWER]);
  }

  if (self->charging && self->refresh_id == 0) {
    self->refresh_id = g_timeout_add_seconds (CHARGING_REFRESH_INTERVAL_SECS,
                                              on_charging_refresh_timeout,
                                              self);
    g_source_set_name_by_id (self->refresh_id, "[PhoshBatteryManager] charging refresh");
  } else if (!self->charging) {
    g_clear_handle_id (&self->refresh_id, g_source_remove);
  }
}


void
phosh_battery_manager_refresh_power_supply (PhoshBatteryManager *self)
{
  const char *root;
  g_autoptr (GDir) dir = NULL;
  const char *name;
  gboolean supply_connected = FALSE;
  int best_supply_prio = 0;
  gint64 best_supply_uv = 0;
  double supply_voltage = 0.0;
  gboolean batt_found = FALSE;
  gboolean batt_charging = FALSE;
  gboolean batt_full = FALSE;
  uint batt_capacity = 0;
  gint64 batt_voltage_uv = 0;
  gint64 batt_current_ua = -1;

  g_return_if_fail (PHOSH_IS_BATTERY_MANAGER (self));

  root = get_effective_power_supply_dir (self);
  dir = g_dir_open (root, 0, NULL);
  if (dir) {
    while ((name = g_dir_read_name (dir)) != NULL) {
      g_autofree char *dev_dir = g_build_filename (root, name, NULL);
      g_autofree char *type = read_sysfs_string (dev_dir, "type");

      if (!type)
        continue;

      if (g_strcmp0 (type, "Battery") == 0) {
        g_autofree char *scope = NULL;
        g_autofree char *status = NULL;
        gint64 present = 1;
        gint64 cap = 0;
        gint64 v_uv = 0;
        gint64 i_ua = -1;

        if (read_sysfs_int64 (dev_dir, "present", &present) && present == 0)
          continue;

        scope = read_sysfs_string (dev_dir, "scope");
        if (scope && g_strcmp0 (scope, "System") != 0)
          continue;

        if (batt_found)
          continue;

        batt_found = TRUE;
        status = read_sysfs_string (dev_dir, "status");
        batt_charging = g_strcmp0 (status, "Charging") == 0;
        batt_full = g_strcmp0 (status, "Full") == 0;

        if (read_sysfs_int64 (dev_dir, "capacity", &cap))
          batt_capacity = (uint) CLAMP (cap, 0, 100);

        if (read_sysfs_int64 (dev_dir, "voltage_now", &v_uv) && v_uv > 0)
          batt_voltage_uv = v_uv;

        if (read_sysfs_int64 (dev_dir, "current_now", &i_ua))
          batt_current_ua = i_ua;
      } else {
        g_autofree char *usb_type = NULL;
        gint64 online = 0;
        gint64 v_uv = 0;
        int prio;

        if (!read_sysfs_int64 (dev_dir, "online", &online) || online != 1)
          continue;

        supply_connected = TRUE;

        if (!read_sysfs_int64 (dev_dir, "voltage_now", &v_uv) || v_uv <= 0)
          continue;

        usb_type = read_sysfs_string (dev_dir, "usb_type");
        prio = get_supply_priority (type, usb_type);
        if (prio > best_supply_prio) {
          best_supply_prio = prio;
          best_supply_uv = v_uv;
        }
      }
    }
  }

  if (best_supply_uv > 0)
    supply_voltage = (double) best_supply_uv / 1e6;

  self->sysfs_batt_present = batt_found;
  self->sysfs_batt_capacity = batt_capacity;
  self->sysfs_charging = batt_charging;
  self->sysfs_full = batt_full;
  self->batt_voltage_uv = batt_voltage_uv;
  self->batt_current_ua = batt_current_ua;

  if (self->supply_connected != supply_connected) {
    self->supply_connected = supply_connected;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_SUPPLY_CONNECTED]);
  }

  if (fabs (self->supply_voltage - supply_voltage) > 1e-6) {
    self->supply_voltage = supply_voltage;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_SUPPLY_VOLTAGE]);
  }

  if (self->upower_state_known) {
    apply_upower_state (self, self->upower_state, self->upower_percentage);
  } else if (self->device == NULL &&
             (self->upower_unavailable || self->power_supply_dir != NULL)) {
    if (self->present != batt_found) {
      self->present = batt_found;
      g_object_notify_by_pspec (G_OBJECT (self), props[PROP_PRESENT]);
    }
    if (batt_found) {
      update_battery_presentation (self,
                                   (double) batt_capacity,
                                   batt_charging,
                                   batt_full);
    }
  }

  sync_charging_state (self);
}


static void
on_udev_uevent (PhoshBatteryManager *self,
                const char          *action,
                GUdevDevice         *device,
                GUdevClient         *client)
{
  phosh_battery_manager_refresh_power_supply (self);
}


void
phosh_battery_manager_update_upower_state (PhoshBatteryManager *self,
                                           UpDeviceState        state,
                                           double               percentage)
{
  g_return_if_fail (PHOSH_IS_BATTERY_MANAGER (self));

  self->upower_state_known = TRUE;
  self->upower_state = state;
  self->upower_percentage = percentage;
  phosh_battery_manager_refresh_power_supply (self);
}


static void
on_property_changed (PhoshBatteryManager *self,
                     GParamSpec          *pspec,
                     UpDevice            *device)
{
  UpDeviceState state;
  double percentage;

  g_object_get (device, "state", &state, "percentage", &percentage, NULL);
  phosh_battery_manager_update_upower_state (self, state, percentage);
}


static void
on_up_client_new_ready (GObject *source, GAsyncResult *result, gpointer data)
{
  g_autoptr (PhoshBatteryManager) self = phosh_weak_ref_take (data);
  g_autoptr (GError) err = NULL;
  UpClient *upower = NULL;

  upower = up_client_new_finish (result, &err);
  if (!upower || up_client_get_daemon_version (upower) == NULL) {
    if (upower) {
      g_message ("UPower daemon not running, using sysfs power_supply");
      g_object_unref (upower);
    } else if (!g_error_matches (err, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
      g_message ("Failed to get UPower Client: %s", err->message);
    }
    if (self && (!err || !g_error_matches (err, G_IO_ERROR, G_IO_ERROR_CANCELLED))) {
      self->upower_unavailable = TRUE;
      phosh_battery_manager_refresh_power_supply (self);
    }
    return;
  }

  if (!self) {
    g_object_unref (upower);
    return;
  }

  self->upower = upower;

  /* TODO: this is a oversimplified sync call */
  self->device = up_client_get_display_device (self->upower);
  if (self->device == NULL) {
    g_warning ("Failed to get upowerd display device");
    self->upower_unavailable = TRUE;
    phosh_battery_manager_refresh_power_supply (self);
    return;
  }

  g_debug ("Got upower display device");
  g_object_connect (self->device,
                    "swapped-object-signal::notify::percentage",
                    G_CALLBACK (on_property_changed),
                    self,
                    "swapped-object-signal::notify::state",
                    G_CALLBACK (on_property_changed),
                    self,
                    "swapped-object-signal::notify::energy-rate",
                    G_CALLBACK (on_property_changed),
                    self,
                    NULL);

  self->present = TRUE;
  on_property_changed (self, NULL, self->device);
  g_object_notify_by_pspec (G_OBJECT (self), props[PROP_PRESENT]);
}


static void
phosh_battery_manager_idle_init (PhoshManager *manager)
{
  PhoshBatteryManager *self = PHOSH_BATTERY_MANAGER (manager);

  phosh_battery_manager_refresh_power_supply (self);
  up_client_new_async (self->cancel, on_up_client_new_ready, phosh_weak_ref_new (self));
}


static void
phosh_battery_manager_get_property (GObject    *object,
                                    guint       property_id,
                                    GValue     *value,
                                    GParamSpec *pspec)
{
  PhoshBatteryManager *self = PHOSH_BATTERY_MANAGER (object);

  switch (property_id) {
  case PROP_PRESENT:
    g_value_set_boolean (value, self->present);
    break;
  case PROP_ICON_NAME:
    g_value_set_string (value, self->icon_name);
    break;
  case PROP_PERCENT:
    g_value_set_uint (value, self->percent);
    break;
  case PROP_SUPPLY_CONNECTED:
    g_value_set_boolean (value, self->supply_connected);
    break;
  case PROP_SUPPLY_VOLTAGE:
    g_value_set_double (value, self->supply_voltage);
    break;
  case PROP_CHARGING:
    g_value_set_boolean (value, self->charging);
    break;
  case PROP_CHARGING_POWER:
    g_value_set_double (value, self->charging_power);
    break;
  default:
    G_OBJECT_WARN_INVALID_PROPERTY_ID (object, property_id, pspec);
    break;
  }
}


static void
phosh_battery_manager_dispose (GObject *object)
{
  PhoshBatteryManager *self = PHOSH_BATTERY_MANAGER (object);

  g_clear_handle_id (&self->refresh_id, g_source_remove);
  g_cancellable_cancel (self->cancel);
  g_clear_object (&self->cancel);
  g_clear_object (&self->udev_client);
  g_clear_object (&self->device);
  g_clear_object (&self->upower);

  g_clear_pointer (&self->icon_name, g_free);
  g_clear_pointer (&self->power_supply_dir, g_free);

  G_OBJECT_CLASS (phosh_battery_manager_parent_class)->dispose (object);
}


static void
phosh_battery_manager_class_init (PhoshBatteryManagerClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  PhoshManagerClass *manager_class = PHOSH_MANAGER_CLASS (klass);

  object_class->get_property = phosh_battery_manager_get_property;
  object_class->dispose = phosh_battery_manager_dispose;

  manager_class->idle_init = phosh_battery_manager_idle_init;

  /**
   * PhoshBatteryManager:present
   *
   * Whether battery information is present
   */
  props[PROP_PRESENT] =
    g_param_spec_boolean ("present", "", "",
                          FALSE,
                          G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
  /**
   * PhoshBatteryManager:icon-name:
   *
   * The battery indicator icon name
   */
  props[PROP_ICON_NAME] =
    g_param_spec_string ("icon-name", "", "",
                         NULL,
                         G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
  /**
   * PhoshBatteryManager:percent:
   *
   * The charge percentage of the main battery
   */
  props[PROP_PERCENT] =
    g_param_spec_uint ("percent", "", "",
                       0, G_MAXUINT, 0,
                       G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
  /**
   * PhoshBatteryManager:supply-connected:
   *
   * Whether an external charging supply is connected
   */
  props[PROP_SUPPLY_CONNECTED] =
    g_param_spec_boolean ("supply-connected", "", "",
                          FALSE,
                          G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
  /**
   * PhoshBatteryManager:supply-voltage:
   *
   * Negotiated charging supply voltage in volts, or 0 when unavailable
   */
  props[PROP_SUPPLY_VOLTAGE] =
    g_param_spec_double ("supply-voltage", "", "",
                         0.0, G_MAXDOUBLE, 0.0,
                         G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
  /**
   * PhoshBatteryManager:charging:
   *
   * Whether the battery is currently charging
   */
  props[PROP_CHARGING] =
    g_param_spec_boolean ("charging", "", "",
                          FALSE,
                          G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
  /**
   * PhoshBatteryManager:charging-power:
   *
   * Measured battery charging power in watts, or -1 when unavailable
   */
  props[PROP_CHARGING_POWER] =
    g_param_spec_double ("charging-power", "", "",
                         -1.0, G_MAXDOUBLE, -1.0,
                         G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);

  g_object_class_install_properties (object_class, PROP_LAST_PROP, props);
}


static void
phosh_battery_manager_init (PhoshBatteryManager *self)
{
  const char * const subsystems[] = { POWER_SUPPLY_SUBSYSTEM, NULL };

  self->cancel = g_cancellable_new ();
  self->charging_power = -1.0;

  self->udev_client = g_udev_client_new (subsystems);
  g_signal_connect_object (self->udev_client,
                           "uevent",
                           G_CALLBACK (on_udev_uevent),
                           self,
                           G_CONNECT_SWAPPED);
}


PhoshBatteryManager *
phosh_battery_manager_new (void)
{
  return g_object_new (PHOSH_TYPE_BATTERY_MANAGER, NULL);
}


gboolean
phosh_battery_manager_get_supply_connected (PhoshBatteryManager *self)
{
  g_return_val_if_fail (PHOSH_IS_BATTERY_MANAGER (self), FALSE);

  return self->supply_connected;
}


double
phosh_battery_manager_get_supply_voltage (PhoshBatteryManager *self)
{
  g_return_val_if_fail (PHOSH_IS_BATTERY_MANAGER (self), 0.0);

  return self->supply_voltage;
}


gboolean
phosh_battery_manager_get_charging (PhoshBatteryManager *self)
{
  g_return_val_if_fail (PHOSH_IS_BATTERY_MANAGER (self), FALSE);

  return self->charging;
}


double
phosh_battery_manager_get_charging_power (PhoshBatteryManager *self)
{
  g_return_val_if_fail (PHOSH_IS_BATTERY_MANAGER (self), -1.0);

  return self->charging_power;
}


void
phosh_battery_manager_set_power_supply_dir (PhoshBatteryManager *self, const char *path)
{
  g_return_if_fail (PHOSH_IS_BATTERY_MANAGER (self));

  if (g_strcmp0 (self->power_supply_dir, path) == 0)
    return;

  g_free (self->power_supply_dir);
  self->power_supply_dir = g_strdup (path);
  phosh_battery_manager_refresh_power_supply (self);
}
