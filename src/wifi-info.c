/*
 * Copyright (C) 2019 Purism SPC
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Author: Guido Günther <agx@sigxcpu.org>
 */

/* Wi-Fi Info widget */

#define G_LOG_DOMAIN "phosh-wifiinfo"

#include "phosh-config.h"

#include "shell-priv.h"
#include "wifi-info.h"

/**
 * PhoshWifiInfo:
 *
 * A widget to display the Wi-Fi status
 *
 * #PhoshWifiInfo displays the current Wi-Fi status based on information
 * from #PhoshWifiManager. To figure out if the widget should be shown
 * the #PhoshWifiInfo:enabled property can be useful.
 */

enum {
  PROP_0,
  PROP_ENABLED,
  PROP_PRESENT,
  PROP_WIFI_DEVICE,
  PROP_LAST_PROP
};
static GParamSpec *props[PROP_LAST_PROP];

struct _PhoshWifiInfo {
  PhoshStatusIcon parent;

  gboolean          enabled;
  gboolean          present;
  PhoshWifiManager *wifi;
  PhoshWifiDevice  *device; /* optional: bound to a specific adapter */
};
G_DEFINE_TYPE (PhoshWifiInfo, phosh_wifi_info, PHOSH_TYPE_STATUS_ICON);

static void
phosh_wifi_info_set_property (GObject      *object,
                              guint         property_id,
                              const GValue *value,
                              GParamSpec   *pspec)
{
  PhoshWifiInfo *self = PHOSH_WIFI_INFO (object);

  switch (property_id) {
  case PROP_WIFI_DEVICE:
    self->device = g_value_dup_object (value);
    break;
  default:
    G_OBJECT_WARN_INVALID_PROPERTY_ID (object, property_id, pspec);
    break;
  }
}

static void
phosh_wifi_info_get_property (GObject    *object,
                              guint       property_id,
                              GValue     *value,
                              GParamSpec *pspec)
{
  PhoshWifiInfo *self = PHOSH_WIFI_INFO (object);

  switch (property_id) {
  case PROP_ENABLED:
    g_value_set_boolean (value, self->enabled);
    break;
  case PROP_PRESENT:
    g_value_set_boolean (value, self->present);
    break;
  case PROP_WIFI_DEVICE:
    g_value_set_object (value, self->device);
    break;
  default:
    G_OBJECT_WARN_INVALID_PROPERTY_ID (object, property_id, pspec);
    break;
  }
}

static void
update_icon (PhoshWifiInfo *self)
{
  const char *icon_name;

  g_return_if_fail (PHOSH_IS_WIFI_INFO (self));

  if (self->device)
    icon_name = phosh_wifi_device_get_icon_name (self->device);
  else
    icon_name = phosh_wifi_manager_get_icon_name (self->wifi);

  if (icon_name)
    phosh_status_icon_set_icon_name (PHOSH_STATUS_ICON (self), icon_name);
}

static void
update_info (PhoshWifiInfo *self)
{
  const char *info = NULL;
  const char *iface = NULL;
  gboolean multi = FALSE;

  g_return_if_fail (PHOSH_IS_WIFI_INFO (self));

  if (self->device) {
    info = phosh_wifi_device_get_ssid (self->device);
    iface = phosh_wifi_device_get_iface (self->device);
    multi = TRUE;
  } else if (self->wifi) {
    GListStore *devs = phosh_wifi_manager_get_devices (self->wifi);
    PhoshWifiDevice *primary = phosh_wifi_manager_get_primary_device (self->wifi);

    info = phosh_wifi_manager_get_ssid (self->wifi);
    if (devs && g_list_model_get_n_items (G_LIST_MODEL (devs)) > 1 && primary) {
      iface = phosh_wifi_device_get_iface (primary);
      multi = TRUE;
    }
  }

  if (info) {
    phosh_status_icon_set_info (PHOSH_STATUS_ICON (self), info);
    if (multi && iface) {
      g_autofree char *tip = g_strdup_printf ("%s: %s", iface, info);

      gtk_widget_set_tooltip_text (GTK_WIDGET (self), tip);
    } else {
      gtk_widget_set_tooltip_text (GTK_WIDGET (self), info);
    }
  } else if (multi && iface) {
    phosh_status_icon_set_info (PHOSH_STATUS_ICON (self), iface);
    gtk_widget_set_tooltip_text (GTK_WIDGET (self), iface);
  } else {
    phosh_status_icon_set_info (PHOSH_STATUS_ICON (self), _("Wi-Fi"));
    gtk_widget_set_tooltip_text (GTK_WIDGET (self), NULL);
  }
}

static void
on_wifi_enabled (PhoshWifiInfo *self)
{
  gboolean enabled;

  g_return_if_fail (PHOSH_IS_WIFI_INFO (self));

  if (self->device)
    enabled = phosh_wifi_device_get_enabled (self->device);
  else
    enabled = phosh_wifi_manager_get_enabled (self->wifi);

  if (self->enabled == enabled)
    return;

  self->enabled = enabled;
  g_object_notify_by_pspec (G_OBJECT (self), props[PROP_ENABLED]);
}

static void
on_wifi_present (PhoshWifiInfo *self)
{
  gboolean present;

  g_return_if_fail (PHOSH_IS_WIFI_INFO (self));

  if (self->device)
    present = phosh_wifi_device_get_present (self->device);
  else
    present = phosh_wifi_manager_get_present (self->wifi);

  if (self->present == present)
    return;

  self->present = present;
  g_object_notify_by_pspec (G_OBJECT (self), props[PROP_PRESENT]);
}


static void
phosh_wifi_info_idle_init (PhoshStatusIcon *icon)
{
  PhoshWifiInfo *self = PHOSH_WIFI_INFO (icon);

  update_icon (self);
  update_info (self);
  on_wifi_enabled (self);
}


static void
phosh_wifi_info_constructed (GObject *object)
{
  PhoshWifiInfo *self = PHOSH_WIFI_INFO (object);
  PhoshShell *shell;

  G_OBJECT_CLASS (phosh_wifi_info_parent_class)->constructed (object);

  shell = phosh_shell_get_default ();
  self->wifi = g_object_ref (phosh_shell_get_wifi_manager (shell));

  if (self->wifi == NULL) {
    g_warning ("Failed to get Wi-Fi manager");
    return;
  }

  if (self->device) {
    g_signal_connect_swapped (self->device, "notify::icon-name",
                              G_CALLBACK (update_icon), self);
    g_signal_connect_swapped (self->device, "notify::iface",
                              G_CALLBACK (update_info), self);
    g_signal_connect_swapped (self->device, "notify::ssid",
                              G_CALLBACK (update_info), self);
    g_signal_connect_swapped (self->device, "notify::enabled",
                              G_CALLBACK (on_wifi_enabled), self);
    g_signal_connect_swapped (self->device, "notify::present",
                              G_CALLBACK (on_wifi_present), self);
    on_wifi_enabled (self);
    on_wifi_present (self);
    return;
  }

  g_signal_connect_swapped (self->wifi,
                            "notify::icon-name",
                            G_CALLBACK (update_icon),
                            self);

  g_signal_connect_swapped (self->wifi,
                            "notify::ssid",
                            G_CALLBACK (update_info),
                            self);

  /* We don't use a binding for self->enabled so we can keep
     the property r/o */
  g_signal_connect_swapped (self->wifi,
                            "notify::enabled",
                            G_CALLBACK (on_wifi_enabled),
                            self);
  on_wifi_enabled (self);
  g_signal_connect_swapped (self->wifi,
                            "notify::present",
                            G_CALLBACK (on_wifi_present),
                            self);
  on_wifi_present (self);

  if (phosh_wifi_manager_get_devices (self->wifi)) {
    g_signal_connect_swapped (phosh_wifi_manager_get_devices (self->wifi),
                              "items-changed",
                              G_CALLBACK (update_info),
                              self);
  }
}


static void
phosh_wifi_info_dispose (GObject *object)
{
  PhoshWifiInfo *self = PHOSH_WIFI_INFO (object);

  if (self->device) {
    g_signal_handlers_disconnect_by_data (self->device, self);
    g_clear_object (&self->device);
  }

  if (self->wifi) {
    if (phosh_wifi_manager_get_devices (self->wifi))
      g_signal_handlers_disconnect_by_data (phosh_wifi_manager_get_devices (self->wifi), self);
    g_signal_handlers_disconnect_by_data (self->wifi, self);
    g_clear_object (&self->wifi);
  }

  G_OBJECT_CLASS (phosh_wifi_info_parent_class)->dispose (object);
}


static void
phosh_wifi_info_class_init (PhoshWifiInfoClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  PhoshStatusIconClass *status_icon_class = PHOSH_STATUS_ICON_CLASS (klass);
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

  object_class->constructed = phosh_wifi_info_constructed;
  object_class->dispose = phosh_wifi_info_dispose;
  object_class->get_property = phosh_wifi_info_get_property;
  object_class->set_property = phosh_wifi_info_set_property;

  status_icon_class->idle_init = phosh_wifi_info_idle_init;

  gtk_widget_class_set_css_name (widget_class, "phosh-wifi-info");

  /**
   * PhoshWifiInfo:enabled:
   *
   * Whether a Wi-Fi device is enabled
   */
  props[PROP_ENABLED] =
    g_param_spec_boolean ("enabled", "", "",
                          FALSE,
                          G_PARAM_READABLE |
                          G_PARAM_STATIC_STRINGS |
                          G_PARAM_EXPLICIT_NOTIFY);
  /**
   * PhoshWifiInfo:present:
   *
   * Whether a Wi-Fi hardware is present
   */
  props[PROP_PRESENT] =
    g_param_spec_boolean ("present", "", "",
                          FALSE,
                          G_PARAM_READABLE |
                          G_PARAM_STATIC_STRINGS |
                          G_PARAM_EXPLICIT_NOTIFY);
  /**
   * PhoshWifiInfo:wifi-device:
   *
   * Optional specific Wi-Fi device to track.
   */
  props[PROP_WIFI_DEVICE] =
    g_param_spec_object ("wifi-device", "", "",
                         PHOSH_TYPE_WIFI_DEVICE,
                         G_PARAM_READWRITE |
                         G_PARAM_CONSTRUCT_ONLY |
                         G_PARAM_STATIC_STRINGS);

  g_object_class_install_properties (object_class, PROP_LAST_PROP, props);
}


static void
phosh_wifi_info_init (PhoshWifiInfo *self)
{
}


GtkWidget *
phosh_wifi_info_new (void)
{
  return g_object_new (PHOSH_TYPE_WIFI_INFO, NULL);
}


GtkWidget *
phosh_wifi_info_new_for_device (PhoshWifiManager *manager,
                                PhoshWifiDevice  *device)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_DEVICE (device), NULL);

  return g_object_new (PHOSH_TYPE_WIFI_INFO,
                       "wifi-device", device,
                       "pixel-size", 16,
                       "visible", TRUE,
                       NULL);
}
