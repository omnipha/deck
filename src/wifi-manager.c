/*
 * Copyright (C) 2019 Purism SPC
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Author: Guido Günther <agx@sigxcpu.org>
 */
#define G_LOG_DOMAIN "phosh-wifi-manager"

#include "phosh-config.h"

#include "wifi-manager.h"
#include "util.h"

#include <NetworkManager.h>

#include <errno.h>
#include <linux/genetlink.h>
#include <linux/netlink.h>
#include <linux/nl80211.h>
#include <net/if.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>

/**
 * PhoshWifiManager:
 *
 * Tracks the Wi-Fi status and handle Wi-Fi credentials entry
 *
 * Manages Wi-Fi information and state
 *
 * The code to create hotspot connection are based on GNOME Control Center's and NMCLI's code for
 * the same.
 */

enum {
  DEV_PROP_0,
  DEV_PROP_IFACE,
  DEV_PROP_ICON_NAME,
  DEV_PROP_SSID,
  DEV_PROP_ENABLED,
  DEV_PROP_PRESENT,
  DEV_PROP_IS_HOTSPOT_MASTER,
  DEV_PROP_NETWORKS,
  DEV_PROP_STATE,
  DEV_PROP_SCANNING,
  DEV_PROP_LAST_PROP
};
static GParamSpec *dev_props[DEV_PROP_LAST_PROP];

struct _PhoshWifiDevice {
  GObject                 parent;

  PhoshWifiManager       *manager; /* unowned back-pointer */
  NMClient               *nmclient;
  NMDeviceWifi           *dev;
  GCancellable           *cancel;

  char                   *iface;
  const char             *icon_name;
  char                   *ssid;
  gboolean                enabled;
  gboolean                is_hotspot_master;
  gboolean                scanning;
  guint                   scanning_id;
  gint64                  last_scan;

  NMAccessPoint          *ap;
  NMActiveConnection     *active;
  NMActiveConnectionState state;
  GListStore             *networks; /* (element-type: PhoshWifiNetwork) */
};
G_DEFINE_TYPE (PhoshWifiDevice, phosh_wifi_device, G_TYPE_OBJECT);

enum {
  PROP_0,
  PROP_ICON_NAME,
  PROP_SSID,
  PROP_ENABLED,
  PROP_PRESENT,
  PROP_IS_HOTSPOT_MASTER,
  PROP_NETWORKS,
  PROP_DEVICES,
  PROP_STATE,
  PROP_SCANNING,
  PROP_LAST_PROP
};
static GParamSpec *props[PROP_LAST_PROP];

struct _PhoshWifiManager {
  GObject             parent;

  /* Is Wi-Fi radio on (rfkill off) */
  gboolean            enabled;
  /* Whether we have a Wi-Fi device at all (independent from the
   * connection state */
  gboolean            present;
  gboolean            is_hotspot_master;

  const char         *icon_name;
  char               *ssid;

  gboolean            scanning;
  guint               scanning_id;
  gint64              last_scan;

  NMClient           *nmclient;
  GCancellable       *cancel;

  /* The access point we're connected to (primary mirror) */
  NMAccessPoint      *ap;
  /* The active connection (if it has a Wi-Fi device) */
  NMActiveConnection *active;
  /* The state of the active connection */
  NMActiveConnectionState state;
  /* The Wi-Fi device used in the active connection */
  NMDeviceWifi       *conn_dev;
  /* The primary Wi-Fi device of the system */
  NMDeviceWifi       *dev;
  /* All tracked Wi-Fi devices (PhoshWifiDevice) */
  GListStore         *devices;
  /* Primary PhoshWifiDevice mirrored onto PhoshWifiManager */
  PhoshWifiDevice    *primary_dev;
  /* The list of available Wi-Fi networks (mirrored from primary_dev) */
  GListStore         *networks; /* (element-type: PhoshWifiNetwork) */

  /* Fallback state when NetworkManager is not running */
  guint               nl_poll_id;
  guint8              nl_strength;
  gboolean            nl_associated;
};
G_DEFINE_TYPE (PhoshWifiManager, phosh_wifi_manager, G_TYPE_OBJECT);


static void
wifi_dev_set_active_connection (PhoshWifiDevice    *self,
                                NMActiveConnection *conn);

static void
sync_from_primary (PhoshWifiManager *self);

static gboolean
wifi_dev_is_hotspot_master (PhoshWifiDevice *self)
{
  NMSettingIPConfig *ip4_setting;
  NMConnection *c;

  if (!self->active ||
      nm_active_connection_get_state (self->active) != NM_ACTIVE_CONNECTION_STATE_ACTIVATED) {
    return FALSE;
  }

  c = NM_CONNECTION (nm_active_connection_get_connection (self->active));
  if (!c)
    return FALSE;

  ip4_setting = nm_connection_get_setting_ip4_config (c);

  if (ip4_setting &&
      g_strcmp0 (nm_setting_ip_config_get_method (ip4_setting),
                 NM_SETTING_IP4_CONFIG_METHOD_SHARED) == 0) {
    return TRUE;
  }

  return FALSE;
}


static const char *
wifi_dev_compute_icon_name (PhoshWifiDevice *self)
{
  NMActiveConnectionState state;

  if (!self->enabled)
    return "network-wireless-disabled-symbolic";

  if (!self->active)
    return "network-wireless-offline-symbolic";

  state = nm_active_connection_get_state (self->active);
  switch (state) {
  case NM_ACTIVE_CONNECTION_STATE_ACTIVATING:
    return "network-wireless-acquiring-symbolic";
  case NM_ACTIVE_CONNECTION_STATE_ACTIVATED:
    if (self->is_hotspot_master)
      return "network-wireless-hotspot-symbolic";
    if (!self->ap)
      return "network-wireless-connected-symbolic";
    return phosh_util_get_icon_by_wifi_strength (nm_access_point_get_strength (self->ap), FALSE);
  case NM_ACTIVE_CONNECTION_STATE_UNKNOWN:
  case NM_ACTIVE_CONNECTION_STATE_DEACTIVATING:
  case NM_ACTIVE_CONNECTION_STATE_DEACTIVATED:
  default:
    return "network-wireless-offline-symbolic";
  }
}


static void
wifi_dev_update_properties (PhoshWifiDevice *self)
{
  gboolean enabled;
  gboolean is_hotspot_master;
  const char *icon_name;

  g_return_if_fail (PHOSH_IS_WIFI_DEVICE (self));

  enabled = self->nmclient &&
            nm_client_get_nm_running (self->nmclient) &&
            nm_client_wireless_get_enabled (self->nmclient) &&
            self->dev &&
            nm_device_get_managed (NM_DEVICE (self->dev));

  if (enabled != self->enabled) {
    self->enabled = enabled;
    g_object_notify_by_pspec (G_OBJECT (self), dev_props[DEV_PROP_ENABLED]);
  }

  is_hotspot_master = wifi_dev_is_hotspot_master (self);
  if (is_hotspot_master != self->is_hotspot_master) {
    self->is_hotspot_master = is_hotspot_master;
    g_object_notify_by_pspec (G_OBJECT (self), dev_props[DEV_PROP_IS_HOTSPOT_MASTER]);
  }

  icon_name = wifi_dev_compute_icon_name (self);
  if (g_strcmp0 (self->icon_name, icon_name) != 0) {
    self->icon_name = icon_name;
    g_object_notify_by_pspec (G_OBJECT (self), dev_props[DEV_PROP_ICON_NAME]);
  }
}


static char *
dev_get_access_point_ssid (NMAccessPoint *ap)
{
  GBytes *ssid_bytes;

  ssid_bytes = nm_access_point_get_ssid (ap);
  if (!ssid_bytes || !g_bytes_get_size (ssid_bytes))
    return NULL;

  return nm_utils_ssid_to_utf8 (g_bytes_get_data (ssid_bytes, NULL),
                                g_bytes_get_size (ssid_bytes));
}


static void
on_wifi_dev_ap_added (PhoshWifiDevice *self, NMAccessPoint *ap)
{
  g_autoptr (PhoshWifiNetwork) n = NULL;
  guint length = g_list_model_get_n_items (G_LIST_MODEL (self->networks));
  g_autofree char *ssid = dev_get_access_point_ssid (ap);

  g_assert (NM_IS_ACCESS_POINT (ap));

  if (!ssid)
    return;

  for (guint i = 0; i < length; i++) {
    g_autoptr (PhoshWifiNetwork) network = NULL;

    network = g_list_model_get_item (G_LIST_MODEL (self->networks), i);
    if (phosh_wifi_network_matches_access_point (network, ap)) {
      phosh_wifi_network_add_access_point (network, ap, self->ap == ap);
      return;
    }
  }

  n = phosh_wifi_network_new_from_access_point (ap, self->ap == ap);
  g_list_store_append (self->networks, n);
}


static void
on_wifi_dev_ap_removed (PhoshWifiDevice *self, NMAccessPoint *ap)
{
  guint length = g_list_model_get_n_items (G_LIST_MODEL (self->networks));
  g_autofree char *ssid = dev_get_access_point_ssid (ap);

  if (!ssid)
    return;

  for (guint i = 0; i < length; i++) {
    g_autoptr (PhoshWifiNetwork) network = NULL;

    network = g_list_model_get_item (G_LIST_MODEL (self->networks), i);
    if (phosh_wifi_network_matches_access_point (network, ap)) {
      if (phosh_wifi_network_remove_access_point (network, ap))
        g_list_store_remove (self->networks, i);
      return;
    }
  }
}


static void
wifi_dev_refresh_access_points (PhoshWifiDevice *self)
{
  const GPtrArray *aps;

  if (!self->dev)
    return;

  g_list_store_remove_all (self->networks);
  aps = nm_device_wifi_get_access_points (self->dev);
  if (!aps)
    return;

  for (guint i = 0; i < aps->len; i++)
    on_wifi_dev_ap_added (self, g_ptr_array_index (aps, i));
}


static void
wifi_dev_reset_active_network (PhoshWifiDevice *self)
{
  guint length = g_list_model_get_n_items (G_LIST_MODEL (self->networks));

  for (guint i = 0; i < length; i++) {
    g_autoptr (PhoshWifiNetwork) network = NULL;

    network = g_list_model_get_item (G_LIST_MODEL (self->networks), i);
    phosh_wifi_network_update_active (network, self->ap);
  }
}


static void
on_wifi_dev_ap_strength_changed (PhoshWifiDevice *self, GParamSpec *pspec, NMAccessPoint *ap)
{
  g_return_if_fail (PHOSH_IS_WIFI_DEVICE (self));
  g_return_if_fail (NM_IS_ACCESS_POINT (ap));

  wifi_dev_update_properties (self);
}


static void
on_wifi_dev_active_ap_changed (PhoshWifiDevice *self, GParamSpec *pspec, NMDeviceWifi *dev)
{
  NMAccessPoint *old_ap;
  g_autofree char *old_ssid = NULL;

  g_return_if_fail (PHOSH_IS_WIFI_DEVICE (self));
  g_return_if_fail (NM_IS_DEVICE_WIFI (dev));

  old_ap = self->ap;
  self->ap = self->active ? nm_device_wifi_get_active_access_point (self->dev) : NULL;
  if (old_ap == self->ap)
    return;

  wifi_dev_reset_active_network (self);

  if (self->ap)
    g_object_ref (self->ap);
  if (old_ap) {
    g_signal_handlers_disconnect_by_data (old_ap, self);
    g_object_unref (old_ap);
  }

  old_ssid = self->ssid;
  self->ssid = NULL;

  if (self->ap) {
    g_signal_connect_swapped (self->ap, "notify::strength",
                              G_CALLBACK (on_wifi_dev_ap_strength_changed), self);
    self->ssid = dev_get_access_point_ssid (self->ap);
  }

  wifi_dev_update_properties (self);

  if (g_strcmp0 (self->ssid, old_ssid) != 0)
    g_object_notify_by_pspec (G_OBJECT (self), dev_props[DEV_PROP_SSID]);
}


static void
on_wifi_dev_iface_changed (PhoshWifiDevice *self, GParamSpec *pspec, NMDevice *dev)
{
  const char *new_iface;

  g_return_if_fail (PHOSH_IS_WIFI_DEVICE (self));

  new_iface = nm_device_get_iface (dev);
  if (g_strcmp0 (self->iface, new_iface) == 0)
    return;

  g_message ("Wi-Fi device renamed: %s -> %s",
             self->iface ? self->iface : "unknown",
             new_iface ? new_iface : "unknown");
  g_free (self->iface);
  self->iface = g_strdup (new_iface);
  g_object_notify_by_pspec (G_OBJECT (self), dev_props[DEV_PROP_IFACE]);
}


static void
on_wifi_dev_managed_changed (PhoshWifiDevice *self, GParamSpec *pspec, NMDevice *dev)
{
  g_return_if_fail (PHOSH_IS_WIFI_DEVICE (self));

  wifi_dev_update_properties (self);
}


static void
on_wifi_dev_active_state_changed (PhoshWifiDevice             *self,
                                  NMActiveConnectionState       state,
                                  NMActiveConnectionStateReason reason,
                                  NMActiveConnection           *active)
{
  g_return_if_fail (PHOSH_IS_WIFI_DEVICE (self));

  if (self->state != state) {
    self->state = state;
    g_object_notify_by_pspec (G_OBJECT (self), dev_props[DEV_PROP_STATE]);
  }

  on_wifi_dev_active_ap_changed (self, NULL, self->dev);
  wifi_dev_update_properties (self);
}


static void
wifi_dev_set_active_connection (PhoshWifiDevice    *self,
                                NMActiveConnection *conn)
{
  NMActiveConnectionState new_state = NM_ACTIVE_CONNECTION_STATE_UNKNOWN;

  if (self->active == conn) {
    if (self->active)
      on_wifi_dev_active_ap_changed (self, NULL, self->dev);
    return;
  }

  if (self->active) {
    g_signal_handlers_disconnect_by_data (self->active, self);
    g_clear_object (&self->active);
  }

  if (conn) {
    g_set_object (&self->active, conn);
    g_signal_connect_swapped (self->active, "state-changed",
                              G_CALLBACK (on_wifi_dev_active_state_changed), self);
    new_state = nm_active_connection_get_state (self->active);
  }

  if (self->state != new_state) {
    self->state = new_state;
    g_object_notify_by_pspec (G_OBJECT (self), dev_props[DEV_PROP_STATE]);
  }

  on_wifi_dev_active_ap_changed (self, NULL, self->dev);
  wifi_dev_update_properties (self);
}


static void
wifi_dev_set_scanning (PhoshWifiDevice *self, gboolean scanning)
{
  if (self->scanning == scanning)
    return;

  self->scanning = scanning;
  g_object_notify_by_pspec (G_OBJECT (self), dev_props[DEV_PROP_SCANNING]);
}


static gboolean
wifi_dev_check_scanning (gpointer user_data)
{
  PhoshWifiDevice *self = PHOSH_WIFI_DEVICE (user_data);
  gint64 last_scan;

  if (!self->dev) {
    self->scanning_id = 0;
    wifi_dev_set_scanning (self, FALSE);
    return G_SOURCE_REMOVE;
  }

  last_scan = nm_device_wifi_get_last_scan (self->dev);
  if (self->last_scan != last_scan) {
    self->scanning_id = 0;
    self->last_scan = last_scan;
    wifi_dev_set_scanning (self, FALSE);
    return G_SOURCE_REMOVE;
  }

  return G_SOURCE_CONTINUE;
}


static void
on_wifi_dev_request_scan (GObject *object, GAsyncResult *result, gpointer data)
{
  NMDeviceWifi *dev = NM_DEVICE_WIFI (object);
  g_autoptr (GError) err = NULL;
  gboolean success = nm_device_wifi_request_scan_finish (dev, result, &err);
  PhoshWifiDevice *self;

  if (g_error_matches (err, G_IO_ERROR, G_IO_ERROR_CANCELLED))
    return;

  if (!success) {
    g_warning ("Failed to scan for access points on %s: %s",
               nm_device_get_iface (NM_DEVICE (dev)), err->message);
    return;
  }

  self = PHOSH_WIFI_DEVICE (data);
  if (self->scanning_id)
    return;

  self->scanning_id = g_timeout_add (2000, wifi_dev_check_scanning, self);
  wifi_dev_set_scanning (self, TRUE);
}


static void
phosh_wifi_device_get_property (GObject    *object,
                                guint       property_id,
                                GValue     *value,
                                GParamSpec *pspec)
{
  PhoshWifiDevice *self = PHOSH_WIFI_DEVICE (object);

  switch (property_id) {
  case DEV_PROP_IFACE:
    g_value_set_string (value, self->iface);
    break;
  case DEV_PROP_ICON_NAME:
    g_value_set_string (value, self->icon_name);
    break;
  case DEV_PROP_SSID:
    g_value_set_string (value, self->ssid);
    break;
  case DEV_PROP_ENABLED:
    g_value_set_boolean (value, self->enabled);
    break;
  case DEV_PROP_PRESENT:
    g_value_set_boolean (value, self->dev != NULL);
    break;
  case DEV_PROP_IS_HOTSPOT_MASTER:
    g_value_set_boolean (value, self->is_hotspot_master);
    break;
  case DEV_PROP_NETWORKS:
    g_value_set_object (value, self->networks);
    break;
  case DEV_PROP_STATE:
    g_value_set_enum (value, self->state);
    break;
  case DEV_PROP_SCANNING:
    g_value_set_boolean (value, self->scanning);
    break;
  default:
    G_OBJECT_WARN_INVALID_PROPERTY_ID (object, property_id, pspec);
    break;
  }
}


static void
phosh_wifi_device_dispose (GObject *object)
{
  PhoshWifiDevice *self = PHOSH_WIFI_DEVICE (object);

  g_cancellable_cancel (self->cancel);
  g_clear_object (&self->cancel);
  g_clear_handle_id (&self->scanning_id, g_source_remove);

  if (self->ap) {
    g_signal_handlers_disconnect_by_data (self->ap, self);
    g_clear_object (&self->ap);
  }
  if (self->active) {
    g_signal_handlers_disconnect_by_data (self->active, self);
    g_clear_object (&self->active);
  }
  if (self->dev) {
    g_signal_handlers_disconnect_by_data (self->dev, self);
    g_clear_object (&self->dev);
  }

  g_clear_object (&self->nmclient);
  g_clear_object (&self->networks);
  g_clear_pointer (&self->iface, g_free);
  g_clear_pointer (&self->ssid, g_free);
  self->manager = NULL;

  G_OBJECT_CLASS (phosh_wifi_device_parent_class)->dispose (object);
}


static void
phosh_wifi_device_class_init (PhoshWifiDeviceClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);

  object_class->get_property = phosh_wifi_device_get_property;
  object_class->dispose = phosh_wifi_device_dispose;

  dev_props[DEV_PROP_IFACE] =
    g_param_spec_string ("iface", "", "", NULL,
                         G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);
  dev_props[DEV_PROP_ICON_NAME] =
    g_param_spec_string ("icon-name", "", "", NULL,
                         G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
  dev_props[DEV_PROP_SSID] =
    g_param_spec_string ("ssid", "", "", NULL,
                         G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
  dev_props[DEV_PROP_ENABLED] =
    g_param_spec_boolean ("enabled", "", "", FALSE,
                          G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
  dev_props[DEV_PROP_PRESENT] =
    g_param_spec_boolean ("present", "", "", TRUE,
                          G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);
  dev_props[DEV_PROP_IS_HOTSPOT_MASTER] =
    g_param_spec_boolean ("is-hotspot-master", "", "", FALSE,
                          G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
  dev_props[DEV_PROP_NETWORKS] =
    g_param_spec_object ("networks", "", "", G_TYPE_LIST_STORE,
                         G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);
  dev_props[DEV_PROP_STATE] =
    g_param_spec_enum ("state", "", "",
                       NM_TYPE_ACTIVE_CONNECTION_STATE, NM_ACTIVE_CONNECTION_STATE_UNKNOWN,
                       G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
  dev_props[DEV_PROP_SCANNING] =
    g_param_spec_boolean ("scanning", "", "", FALSE,
                          G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);

  g_object_class_install_properties (object_class, DEV_PROP_LAST_PROP, dev_props);
}


static void
phosh_wifi_device_init (PhoshWifiDevice *self)
{
  self->icon_name = "network-wireless-disabled-symbolic";
  self->networks = g_list_store_new (PHOSH_TYPE_WIFI_NETWORK);
  self->cancel = g_cancellable_new ();
}


static PhoshWifiDevice *
phosh_wifi_device_new (PhoshWifiManager *manager,
                       NMClient         *nmclient,
                       NMDeviceWifi     *dev)
{
  PhoshWifiDevice *self;

  self = g_object_new (PHOSH_TYPE_WIFI_DEVICE, NULL);
  self->manager = manager;
  self->nmclient = g_object_ref (nmclient);
  self->dev = g_object_ref (dev);
  self->iface = g_strdup (nm_device_get_iface (NM_DEVICE (dev)));

  g_signal_connect_swapped (self->dev, "access-point-added",
                            G_CALLBACK (on_wifi_dev_ap_added), self);
  g_signal_connect_swapped (self->dev, "access-point-removed",
                            G_CALLBACK (on_wifi_dev_ap_removed), self);
  g_signal_connect_swapped (self->dev, "notify::active-access-point",
                            G_CALLBACK (on_wifi_dev_active_ap_changed), self);
  g_signal_connect_swapped (self->dev, "notify::managed",
                            G_CALLBACK (on_wifi_dev_managed_changed), self);
  g_signal_connect_swapped (self->dev, "notify::interface",
                            G_CALLBACK (on_wifi_dev_iface_changed), self);

  wifi_dev_refresh_access_points (self);
  wifi_dev_update_properties (self);

  return self;
}


static void
set_dev_managed (NMClient *nmclient, NMDeviceWifi *dev, gboolean managed)
{
  nm_client_dbus_set_property (nmclient,
                               nm_object_get_path (NM_OBJECT (dev)),
                               NM_DBUS_INTERFACE_DEVICE,
                               "Managed",
                               g_variant_new_boolean (managed),
                               -1,
                               NULL, NULL, NULL);
}


static gboolean
is_active_connection_hotspot_master (PhoshWifiManager *self)
{
  NMSettingIPConfig *ip4_setting;
  NMConnection *c;

  if (!self->conn_dev || !self->active ||
      nm_active_connection_get_state (self->active) != NM_ACTIVE_CONNECTION_STATE_ACTIVATED) {
    return FALSE;
  }

  c = NM_CONNECTION (nm_active_connection_get_connection (self->active));
  ip4_setting = nm_connection_get_setting_ip4_config (c);

  if (ip4_setting &&
      g_strcmp0 (nm_setting_ip_config_get_method (ip4_setting),
                 NM_SETTING_IP4_CONFIG_METHOD_SHARED) == 0) {
    return TRUE;
  }

  return FALSE;
}


static gboolean
check_is_hotspot_master (PhoshWifiManager *self)
{
  gboolean is_hotspot_master = is_active_connection_hotspot_master (self);

  if (is_hotspot_master != self->is_hotspot_master) {
    self->is_hotspot_master = is_hotspot_master;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_IS_HOTSPOT_MASTER]);
  }

  return self->is_hotspot_master;
}

static gboolean
use_nl80211_fallback (PhoshWifiManager *self)
{
  return !self->nmclient || !nm_client_get_nm_running (self->nmclient);
}


static const char *
get_icon_name (PhoshWifiManager *self)
{
  NMActiveConnectionState state;
  guint8 strength;

  if (use_nl80211_fallback (self))
    return self->icon_name;

  if (!self->conn_dev) {
    if (self->enabled && self->present)
      return "network-wireless-offline-symbolic";
    return "network-wireless-disabled-symbolic";
  }

  state = nm_active_connection_get_state (self->active);

  switch (state) {
  case NM_ACTIVE_CONNECTION_STATE_ACTIVATING:
    return "network-wireless-acquiring-symbolic";
  case NM_ACTIVE_CONNECTION_STATE_ACTIVATED:
    if (self->is_hotspot_master) {
      return "network-wireless-hotspot-symbolic";
    } else if (!self->ap) {
      return "network-wireless-connected-symbolic";
    } else {
      strength = phosh_wifi_manager_get_strength (self);
      return phosh_util_get_icon_by_wifi_strength (strength, FALSE);
    }
  case NM_ACTIVE_CONNECTION_STATE_UNKNOWN:
  case NM_ACTIVE_CONNECTION_STATE_DEACTIVATING:
  case NM_ACTIVE_CONNECTION_STATE_DEACTIVATED:
    return "network-wireless-offline-symbolic";
  default:
    return "network-wireless-disabled-symbolic";
  }
}


static void
update_icon_name (PhoshWifiManager *self)
{
  const char *old_icon_name;

  g_return_if_fail (PHOSH_IS_WIFI_MANAGER (self));

  old_icon_name = self->icon_name;
  self->icon_name = get_icon_name (self);

  if (g_strcmp0 (self->icon_name, old_icon_name) != 0)
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_ICON_NAME]);
}


/* Update enabled property based on nm's state and Wi-Fi device availability */
static void
update_enabled (PhoshWifiManager *self)
{
  gboolean enabled;

  if (use_nl80211_fallback (self))
    return;

  g_return_if_fail (NM_IS_CLIENT (self->nmclient));
  enabled = nm_client_wireless_get_enabled (self->nmclient) && self->present;
  g_debug ("NM Wi-Fi enabled: %d, present: %d", enabled, self->present);

  if (enabled != self->enabled) {
    self->enabled = enabled;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_ENABLED]);
  }
}


static void
update_properties (PhoshWifiManager *self)
{
  update_enabled (self);
  check_is_hotspot_master (self);
  update_icon_name (self);
}


static void
on_connection_state_changed (NMActiveConnection           *connection,
                             NMActiveConnectionState       state,
                             NMActiveConnectionStateReason reason,
                             gpointer                      data)
{
  PhoshWifiNetwork *network = PHOSH_WIFI_NETWORK (data);

  if (state != NM_ACTIVE_CONNECTION_STATE_ACTIVATING)
    phosh_wifi_network_set_is_connecting (network, FALSE);

  switch (state) {
  case NM_ACTIVE_CONNECTION_STATE_ACTIVATED:
  case NM_ACTIVE_CONNECTION_STATE_DEACTIVATED:
    g_signal_handlers_disconnect_by_func (connection, on_connection_state_changed, network);
    g_object_unref (connection);
    break;
  case NM_ACTIVE_CONNECTION_STATE_ACTIVATING:
  case NM_ACTIVE_CONNECTION_STATE_DEACTIVATING:
  case NM_ACTIVE_CONNECTION_STATE_UNKNOWN:
  default:
    break;
  }
}


static void
on_hotspot_connection_add_and_activated (GObject      *object,
                                         GAsyncResult *result,
                                         gpointer      data)
{
  NMClient *client = NM_CLIENT (object);
  g_autoptr (GError) err = NULL;
  g_autoptr (NMActiveConnection) conn = NULL;

  conn = nm_client_add_and_activate_connection_finish (client, result, &err);
  if (conn != NULL)
    g_debug ("Adding and activating hotspot connection");
  else
    g_warning ("Failed to add and activate hotspot connection: %s", err->message);
}


static void
on_hotspot_connection_activated (GObject      *object,
                                 GAsyncResult *result,
                                 gpointer      data)
{
  NMClient *client = NM_CLIENT (object);
  g_autoptr (GError) err = NULL;
  g_autoptr (NMActiveConnection) conn = NULL;

  conn = nm_client_activate_connection_finish (client, result, &err);
  if (conn != NULL)
    g_debug ("Activating hotspot connection");
  else
    g_warning ("Failed to activate hotspot connection: %s", err->message);
}


static char *
generate_wpa_key (void)
{
  int length = 8;
  GString *key = g_string_new (NULL);

  for (int i = 0; i < length; i++) {
    int c = 0;
    /* too many non alphanumeric characters are hard to remember for humans */
    while (!g_ascii_isalnum (c))
      c = g_random_int_range (33, 126);
    g_string_append_c (key, c);
  }

  return g_string_free_and_steal (key);
}


static char *
generate_wep_key (void)
{
  int length = 10;
  const char *hexdigits = "0123456789abcdef";
  GString *key = g_string_new (NULL);

  for (int i = 0; i < length; i++) {
    int digit = g_random_int_range (0, 16);
    g_string_append_c (key, hexdigits[digit]);
  }

  return g_string_free_and_steal (key);
}


static NMConnection *
create_hotspot_connection (const char              *con_name,
                           const char              *wifi_mode,
                           NMDeviceWifiCapabilities caps)
{
  NMConnection *connection;
  NMSetting *s_con;
  NMSetting *s_wifi;
  NMSettingWirelessSecurity *s_wsec;
  NMSetting *s_ip4, *s_ip6;
  NMSetting *s_proxy;
  g_autofree char *hostname = NULL;
  g_autoptr (GBytes) ssid = NULL;
  g_autofree char *key = NULL;
  const char *key_mgmt;

  g_return_val_if_fail (wifi_mode != NULL, NULL);

  hostname = g_hostname_to_ascii (g_get_host_name ());
  ssid = g_bytes_new (hostname, strlen (hostname));

  connection = nm_simple_connection_new ();
  s_con = nm_setting_connection_new ();
  nm_connection_add_setting (connection, s_con);
  g_object_set (s_con,
                NM_SETTING_CONNECTION_ID,
                con_name,
                NM_SETTING_CONNECTION_AUTOCONNECT,
                FALSE,
                NULL);

  s_wifi = nm_setting_wireless_new ();
  nm_connection_add_setting (connection, s_wifi);
  g_object_set (s_wifi,
                NM_SETTING_WIRELESS_MODE,
                wifi_mode,
                NM_SETTING_WIRELESS_SSID,
                ssid,
                NULL);

  s_wsec = NM_SETTING_WIRELESS_SECURITY (nm_setting_wireless_security_new ());
  nm_connection_add_setting (connection, NM_SETTING (s_wsec));

  s_ip4 = nm_setting_ip4_config_new ();
  nm_connection_add_setting (connection, s_ip4);
  g_object_set (s_ip4, NM_SETTING_IP_CONFIG_METHOD, NM_SETTING_IP4_CONFIG_METHOD_SHARED, NULL);

  s_ip6 = nm_setting_ip6_config_new ();
  nm_connection_add_setting (connection, s_ip6);
  g_object_set (s_ip6, NM_SETTING_IP_CONFIG_METHOD, NM_SETTING_IP6_CONFIG_METHOD_IGNORE, NULL);

  s_proxy = nm_setting_proxy_new ();
  nm_connection_add_setting (connection, s_proxy);
  g_object_set (s_proxy, NM_SETTING_PROXY_METHOD, NM_SETTING_PROXY_METHOD_NONE, NULL);

  if (g_str_equal (wifi_mode, NM_SETTING_WIRELESS_MODE_AP)) {
    if (caps & NM_WIFI_DEVICE_CAP_RSN) {
      nm_setting_wireless_security_add_proto (s_wsec, "rsn");
      nm_setting_wireless_security_add_pairwise (s_wsec, "ccmp");
      nm_setting_wireless_security_add_group (s_wsec, "ccmp");
      key_mgmt = "wpa-psk";
    } else if (caps & NM_WIFI_DEVICE_CAP_WPA) {
      nm_setting_wireless_security_add_proto (s_wsec, "wpa");
      nm_setting_wireless_security_add_pairwise (s_wsec, "tkip");
      nm_setting_wireless_security_add_group (s_wsec, "tkip");
      key_mgmt = "wpa-psk";
    } else {
      key_mgmt = "none";
    }
  } else {
    key_mgmt = "none";
  }

  if (g_str_equal (key_mgmt, "wpa-psk")) {
    /* use WPA */
    key = generate_wpa_key ();
    g_object_set (s_wsec,
                  NM_SETTING_WIRELESS_SECURITY_KEY_MGMT,
                  key_mgmt,
                  NM_SETTING_WIRELESS_SECURITY_PSK,
                  key,
                  NULL);
  } else {
    /* use WEP */
    key = generate_wep_key ();
    g_object_set (s_wsec,
                  NM_SETTING_WIRELESS_SECURITY_KEY_MGMT,
                  key_mgmt,
                  NM_SETTING_WIRELESS_SECURITY_WEP_KEY0,
                  key,
                  NM_SETTING_WIRELESS_SECURITY_WEP_KEY_TYPE,
                  NM_WEP_KEY_TYPE_KEY,
                  NULL);
  }

  return connection;
}


static void
start_hotspot (PhoshWifiManager *self)
{
  NMDeviceWifiCapabilities caps;
  const char *wifi_mode;
  const GPtrArray *connections;
  NMConnection *hotspot_conn = NULL;
  NMSettingWireless *s_wifi;

  caps = nm_device_wifi_get_capabilities (self->dev);
  if (caps & NM_WIFI_DEVICE_CAP_AP) {
    wifi_mode = NM_SETTING_WIRELESS_MODE_AP;
  } else if (caps & NM_WIFI_DEVICE_CAP_ADHOC) {
    wifi_mode = NM_SETTING_WIRELESS_MODE_ADHOC;
  } else {
    g_message ("Device does not support AP or Ad-Hoc mode");
    return;
  }

  connections = nm_client_get_connections (self->nmclient);
  for (int i = 0; i < connections->len; i++) {
    NMConnection *conn = g_ptr_array_index (connections, i);
    s_wifi = nm_connection_get_setting_wireless (conn);

    if (!s_wifi)
      continue;

    if (g_strcmp0 (nm_setting_wireless_get_mode (s_wifi), wifi_mode) != 0)
      continue;

    if (!nm_device_connection_compatible (NM_DEVICE (self->dev), conn, NULL))
      continue;

    hotspot_conn = conn;
    break;
  }

  if (!hotspot_conn) {
    g_autoptr (NMConnection) new_hotspot_conn;
    g_message ("Creating a new hotspot connection as no existing connection was found");
    new_hotspot_conn = create_hotspot_connection ("Phosh Hotspot", wifi_mode, caps);
    nm_client_add_and_activate_connection_async (self->nmclient,
                                                 new_hotspot_conn,
                                                 NM_DEVICE (self->dev),
                                                 NULL,
                                                 self->cancel,
                                                 on_hotspot_connection_add_and_activated,
                                                 NULL);
  } else {
    nm_client_activate_connection_async (self->nmclient,
                                         hotspot_conn,
                                         NM_DEVICE (self->dev),
                                         NULL,
                                         self->cancel,
                                         on_hotspot_connection_activated,
                                         NULL);
  }
}


static void
on_hotspot_connection_deactivated (GObject *object, GAsyncResult *result, gpointer data)
{
  NMClient *client = NM_CLIENT (object);
  g_autoptr (GError) err = NULL;
  gboolean success = nm_client_deactivate_connection_finish (client, result, &err);

  if (success)
    g_debug ("Deactivating hotspot connection");
  else
    g_warning ("Failed to deactivate hotspot connection: %s", err->message);
}


static void
stop_hotspot (PhoshWifiManager *self)
{
  g_return_if_fail (is_active_connection_hotspot_master (self));

  nm_client_deactivate_connection_async (self->nmclient,
                                         self->active,
                                         self->cancel,
                                         on_hotspot_connection_deactivated,
                                         NULL);
}


static void
on_wifi_connection_added_and_activated (GObject *object, GAsyncResult *result, gpointer data)
{
  NMClient *client = NM_CLIENT (object);
  PhoshWifiNetwork *network = PHOSH_WIFI_NETWORK (data);
  const char *ssid = phosh_wifi_network_get_ssid (network);
  g_autoptr (GError) err = NULL;
  NMActiveConnection *conn = nm_client_add_and_activate_connection_finish (client, result, &err);

  if (conn != NULL) {
    g_debug ("Connecting to Wi-Fi network using a new connection: %s", ssid);
    g_signal_connect_object (conn,
                             "state-changed",
                             G_CALLBACK (on_connection_state_changed),
                             network,
                             G_CONNECT_DEFAULT);
  } else {
    g_warning ("Failed to connect to Wi-Fi network: %s - %s", ssid, err->message);
    phosh_wifi_network_set_is_connecting (network, FALSE);
  }
}


static void
on_wifi_connection_activated (GObject *object, GAsyncResult *result, gpointer data)
{
  NMClient *client = NM_CLIENT (object);
  PhoshWifiNetwork *network = PHOSH_WIFI_NETWORK (data);
  const char *ssid = phosh_wifi_network_get_ssid (network);
  g_autoptr (GError) err = NULL;
  NMActiveConnection *conn = nm_client_activate_connection_finish (client, result, &err);

  if (conn != NULL) {
    g_debug ("Connecting to Wi-Fi network using available connections: %s", ssid);
    g_signal_connect_object (conn,
                             "state-changed",
                             G_CALLBACK (on_connection_state_changed),
                             network,
                             G_CONNECT_DEFAULT);
  } else {
    g_warning ("Failed to connect to Wi-Fi network: %s - %s", ssid, err->message);
    phosh_wifi_network_set_is_connecting (network, FALSE);
  }
}


static void
phosh_wifi_manager_get_property (GObject    *object,
                                 guint       property_id,
                                 GValue     *value,
                                 GParamSpec *pspec)
{
  PhoshWifiManager *self = PHOSH_WIFI_MANAGER (object);

  switch (property_id) {
  case PROP_ICON_NAME:
    g_value_set_string (value, self->icon_name);
    break;
  case PROP_SSID:
    g_value_set_string (value, self->ssid);
    break;
  case PROP_ENABLED:
    g_value_set_boolean (value, self->enabled);
    break;
  case PROP_PRESENT:
    g_value_set_boolean (value, self->present);
    break;
  case PROP_IS_HOTSPOT_MASTER:
    g_value_set_boolean (value, self->is_hotspot_master);
    break;
  case PROP_NETWORKS:
    g_value_set_object (value, self->networks);
    break;
  case PROP_DEVICES:
    g_value_set_object (value, self->devices);
    break;
  case PROP_STATE:
    g_value_set_enum (value, self->state);
    break;
  case PROP_SCANNING:
    g_value_set_boolean (value, self->scanning);
    break;
  default:
    G_OBJECT_WARN_INVALID_PROPERTY_ID (object, property_id, pspec);
    break;
  }
}

static void
on_nmclient_wireless_enabled_changed (PhoshWifiManager *self, GParamSpec *pspec, NMClient *nmclient)
{
  guint n_devs;

  g_return_if_fail (PHOSH_IS_WIFI_MANAGER (self));
  g_return_if_fail (NM_IS_CLIENT (nmclient));

  if (use_nl80211_fallback (self))
    return;

  n_devs = g_list_model_get_n_items (G_LIST_MODEL (self->devices));
  for (guint i = 0; i < n_devs; i++) {
    g_autoptr (PhoshWifiDevice) wdev = g_list_model_get_item (G_LIST_MODEL (self->devices), i);

    wifi_dev_update_properties (wdev);
  }

  update_properties (self);

  if (self->ssid != NULL && !nm_client_wireless_get_enabled (nmclient)) {
    g_clear_pointer (&self->ssid, g_free);
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_SSID]);
  }
}


static PhoshWifiDevice *
find_wifi_device_for_nm (PhoshWifiManager *self, NMDevice *nm_dev)
{
  guint n_devs = g_list_model_get_n_items (G_LIST_MODEL (self->devices));

  for (guint i = 0; i < n_devs; i++) {
    g_autoptr (PhoshWifiDevice) wdev = g_list_model_get_item (G_LIST_MODEL (self->devices), i);

    if (NM_DEVICE (wdev->dev) == nm_dev)
      return wdev;
  }

  return NULL;
}


/*
 * Active connections changed
 *
 * Match every active Wi-Fi connection to its corresponding PhoshWifiDevice
 * so multiple adapters track independent connections simultaneously.
 */
static void
on_nmclient_active_connections_changed (PhoshWifiManager *self,
                                        GParamSpec       *pspec,
                                        NMClient         *nmclient)
{
  const GPtrArray *conns;
  g_autoptr (GPtrArray) matched_devs = g_ptr_array_new ();
  guint n_devs;

  g_return_if_fail (PHOSH_IS_WIFI_MANAGER (self));
  g_return_if_fail (NM_IS_CLIENT (nmclient));

  if (use_nl80211_fallback (self))
    return;

  conns = nm_client_get_active_connections (nmclient);

  for (guint i = 0; conns && i < conns->len; i++) {
    NMActiveConnection *conn = g_ptr_array_index (conns, i);
    const char *type = nm_active_connection_get_connection_type (conn);
    const GPtrArray *devs;

    if (g_strcmp0 (type, NM_SETTING_WIRELESS_SETTING_NAME) != 0)
      continue;

    devs = nm_active_connection_get_devices (conn);
    if (!devs || !devs->len)
      continue;

    for (guint j = 0; j < devs->len; j++) {
      NMDevice *nm_dev = g_ptr_array_index (devs, j);
      PhoshWifiDevice *wdev;

      if (!NM_IS_DEVICE_WIFI (nm_dev))
        continue;

      wdev = find_wifi_device_for_nm (self, nm_dev);
      if (wdev) {
        g_ptr_array_add (matched_devs, wdev);
        wifi_dev_set_active_connection (wdev, conn);
      }
    }
  }

  n_devs = g_list_model_get_n_items (G_LIST_MODEL (self->devices));
  for (guint i = 0; i < n_devs; i++) {
    g_autoptr (PhoshWifiDevice) wdev = g_list_model_get_item (G_LIST_MODEL (self->devices), i);

    if (!g_ptr_array_find (matched_devs, wdev, NULL))
      wifi_dev_set_active_connection (wdev, NULL);
  }

  /* Keep primary manager mirrors in sync */
  sync_from_primary (self);
}


static void
on_primary_networks_items_changed (PhoshWifiManager *self,
                                   guint             position,
                                   guint             removed,
                                   guint             added,
                                   GListModel       *model)
{
  g_autofree gpointer *items = NULL;

  if (added > 0) {
    items = g_new (gpointer, added);
    for (guint i = 0; i < added; i++)
      items[i] = g_list_model_get_item (model, position + i);
  }

  g_list_store_splice (self->networks, position, removed, items, added);

  for (guint i = 0; i < added; i++)
    g_object_unref (items[i]);
}


static void
sync_from_primary (PhoshWifiManager *self)
{
  PhoshWifiDevice *p = self->primary_dev;
  gboolean present = g_list_model_get_n_items (G_LIST_MODEL (self->devices)) > 0;
  gboolean enabled;
  gboolean is_hotspot;
  const char *icon_name;
  const char *ssid;
  NMActiveConnectionState state;
  gboolean scanning;

  if (use_nl80211_fallback (self))
    return;

  if (p) {
    g_set_object (&self->dev, p->dev);
    g_set_object (&self->active, p->active);
    g_set_object (&self->ap, p->ap);
    if (p->active)
      g_set_object (&self->conn_dev, p->dev);
    else
      g_clear_object (&self->conn_dev);
    enabled = p->enabled;
    is_hotspot = p->is_hotspot_master;
    icon_name = p->icon_name;
    ssid = p->ssid;
    state = p->state;
    scanning = p->scanning;
  } else {
    g_clear_object (&self->dev);
    g_clear_object (&self->active);
    g_clear_object (&self->ap);
    g_clear_object (&self->conn_dev);
    enabled = FALSE;
    is_hotspot = FALSE;
    icon_name = "network-wireless-disabled-symbolic";
    ssid = NULL;
    state = NM_ACTIVE_CONNECTION_STATE_UNKNOWN;
    scanning = FALSE;
  }

  if (self->present != present) {
    self->present = present;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_PRESENT]);
  }
  if (self->enabled != enabled) {
    self->enabled = enabled;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_ENABLED]);
  }
  if (self->is_hotspot_master != is_hotspot) {
    self->is_hotspot_master = is_hotspot;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_IS_HOTSPOT_MASTER]);
  }
  if (g_strcmp0 (self->icon_name, icon_name) != 0) {
    self->icon_name = icon_name;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_ICON_NAME]);
  }
  if (g_strcmp0 (self->ssid, ssid) != 0) {
    g_free (self->ssid);
    self->ssid = g_strdup (ssid);
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_SSID]);
  }
  if (self->state != state) {
    self->state = state;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_STATE]);
  }
  if (self->scanning != scanning) {
    self->scanning = scanning;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_SCANNING]);
  }
}


static void
on_primary_dev_notify (PhoshWifiManager *self, GParamSpec *pspec, PhoshWifiDevice *dev)
{
  if (dev == self->primary_dev)
    sync_from_primary (self);
}


static void
set_primary_device (PhoshWifiManager *self, PhoshWifiDevice *wdev)
{
  if (self->primary_dev == wdev) {
    sync_from_primary (self);
    return;
  }

  if (self->primary_dev) {
    g_signal_handlers_disconnect_by_data (self->primary_dev->networks, self);
    g_signal_handlers_disconnect_by_data (self->primary_dev, self);
    g_clear_object (&self->primary_dev);
  }

  g_list_store_remove_all (self->networks);

  if (wdev) {
    GListModel *pnet = G_LIST_MODEL (wdev->networks);
    guint n_items = g_list_model_get_n_items (pnet);

    self->primary_dev = g_object_ref (wdev);
    for (guint i = 0; i < n_items; i++) {
      g_autoptr (GObject) item = g_list_model_get_item (pnet, i);

      g_list_store_append (self->networks, item);
    }
    g_signal_connect_swapped (pnet, "items-changed",
                              G_CALLBACK (on_primary_networks_items_changed), self);
    g_signal_connect_swapped (self->primary_dev, "notify",
                              G_CALLBACK (on_primary_dev_notify), self);
  }

  sync_from_primary (self);
}


static void
cleanup_all_wifi_devices (PhoshWifiManager *self)
{
  set_primary_device (self, NULL);
  if (self->devices)
    g_list_store_remove_all (self->devices);
}


static void
on_nmclient_devices_changed (PhoshWifiManager *self, GParamSpec *pspec, NMClient *nmclient)
{
  const GPtrArray *devs;
  guint i;
  g_autoptr (PhoshWifiDevice) new_primary = NULL;

  g_return_if_fail (PHOSH_IS_WIFI_MANAGER (self));
  g_return_if_fail (NM_IS_CLIENT (nmclient));

  if (use_nl80211_fallback (self))
    return;

  devs = nm_client_get_devices (nmclient);

  /* Remove any tracked devices no longer reported by NetworkManager */
  i = 0;
  while (i < g_list_model_get_n_items (G_LIST_MODEL (self->devices))) {
    g_autoptr (PhoshWifiDevice) wdev = g_list_model_get_item (G_LIST_MODEL (self->devices), i);
    gboolean still_present = FALSE;

    if (devs) {
      for (guint j = 0; j < devs->len; j++) {
        if (g_ptr_array_index (devs, j) == wdev->dev) {
          still_present = TRUE;
          break;
        }
      }
    }

    if (!still_present) {
      g_message ("Wi-Fi device removed: %s", wdev->iface ? wdev->iface : "unknown");
      g_list_store_remove (self->devices, i);
    } else {
      i++;
    }
  }

  /* Append newly appearing Wi-Fi devices without breaking at the first one */
  if (devs) {
    for (guint j = 0; j < devs->len; j++) {
      NMDevice *dev = g_ptr_array_index (devs, j);

      if (!NM_IS_DEVICE_WIFI (dev))
        continue;

      if (!find_wifi_device_for_nm (self, dev)) {
        g_autoptr (PhoshWifiDevice) wdev = phosh_wifi_device_new (self, nmclient,
                                                                  NM_DEVICE_WIFI (dev));

        g_message ("Wi-Fi device added: %s", wdev->iface ? wdev->iface : "unknown");
        g_list_store_append (self->devices, wdev);
      }
    }
  }

  /* Preserve current primary device if still present; otherwise promote index 0 */
  if (self->primary_dev && find_wifi_device_for_nm (self, NM_DEVICE (self->primary_dev->dev)))
    new_primary = g_object_ref (self->primary_dev);
  else if (g_list_model_get_n_items (G_LIST_MODEL (self->devices)) > 0)
    new_primary = g_list_model_get_item (G_LIST_MODEL (self->devices), 0);

  set_primary_device (self, new_primary);
  on_nmclient_active_connections_changed (self, NULL, nmclient);
}


#define NL_FALLBACK_POLL_SECONDS 5
#define NL_RECV_BUF_U32 4096

typedef struct {
  const guint8 *data;
  guint16       len;
} NlAttrVal;


static void
nl_parse_attrs (const guint8 *data,
                gsize         len,
                NlAttrVal    *tb,
                int           max_type)
{
  gsize offset = 0;

  memset (tb, 0, sizeof (*tb) * (max_type + 1));

  while (offset + NLA_HDRLEN <= len) {
    struct nlattr attr;
    int type;
    gsize aligned_len;

    memcpy (&attr, data + offset, sizeof (attr));
    if (attr.nla_len < NLA_HDRLEN || offset + attr.nla_len > len)
      break;

    type = attr.nla_type & NLA_TYPE_MASK;
    if (type <= max_type) {
      tb[type].data = data + offset + NLA_HDRLEN;
      tb[type].len = attr.nla_len - NLA_HDRLEN;
    }

    aligned_len = NLA_ALIGN (attr.nla_len);
    if (aligned_len == 0)
      break;
    offset += aligned_len;
  }
}


static gboolean
nl_send_genl_msg (int           fd,
                  guint16       nlmsg_type,
                  guint16       nlmsg_flags,
                  guint32       seq,
                  guint8        cmd,
                  guint8        version,
                  guint16       attr_type,
                  const void   *attr_data,
                  gsize         attr_len)
{
  guint32 buf32[128];
  guint8 *buf = (guint8 *) buf32;
  struct nlmsghdr nlh;
  struct genlmsghdr genl;
  gsize total_len;
  ssize_t sent;

  total_len = NLMSG_HDRLEN + GENL_HDRLEN;
  if (attr_data && attr_len > 0)
    total_len += NLA_ALIGN (NLA_HDRLEN + attr_len);

  if (total_len > sizeof (buf32))
    return FALSE;

  memset (buf, 0, total_len);
  nlh.nlmsg_len = (guint32) total_len;
  nlh.nlmsg_type = nlmsg_type;
  nlh.nlmsg_flags = nlmsg_flags;
  nlh.nlmsg_seq = seq;
  nlh.nlmsg_pid = 0;
  memcpy (buf, &nlh, sizeof (nlh));

  genl.cmd = cmd;
  genl.version = version;
  genl.reserved = 0;
  memcpy (buf + NLMSG_HDRLEN, &genl, sizeof (genl));

  if (attr_data && attr_len > 0) {
    struct nlattr nla;

    nla.nla_len = (guint16) (NLA_HDRLEN + attr_len);
    nla.nla_type = attr_type;
    memcpy (buf + NLMSG_HDRLEN + GENL_HDRLEN, &nla, sizeof (nla));
    memcpy (buf + NLMSG_HDRLEN + GENL_HDRLEN + NLA_HDRLEN, attr_data, attr_len);
  }

  sent = send (fd, buf, total_len, 0);
  return sent == (ssize_t) total_len;
}


static guint16
nl_get_family_id (int fd, const char *family_name)
{
  guint32 buf32[NL_RECV_BUF_U32];
  guint8 *buf = (guint8 *) buf32;
  ssize_t n;
  gsize off = 0;

  if (!nl_send_genl_msg (fd, GENL_ID_CTRL, NLM_F_REQUEST, 1,
                         CTRL_CMD_GETFAMILY, 1,
                         CTRL_ATTR_FAMILY_NAME,
                         family_name, strlen (family_name) + 1)) {
    return 0;
  }

  n = recv (fd, buf, sizeof (buf32), 0);
  if (n < (ssize_t) (NLMSG_HDRLEN + GENL_HDRLEN))
    return 0;

  while (off + NLMSG_HDRLEN <= (gsize) n) {
    struct nlmsghdr nlh;
    gsize aligned_len;

    memcpy (&nlh, buf + off, sizeof (nlh));
    if (nlh.nlmsg_len < NLMSG_HDRLEN || off + nlh.nlmsg_len > (gsize) n)
      break;

    if (nlh.nlmsg_type == GENL_ID_CTRL && nlh.nlmsg_len >= NLMSG_HDRLEN + GENL_HDRLEN) {
      NlAttrVal tb[CTRL_ATTR_MAX + 1];

      nl_parse_attrs (buf + off + NLMSG_HDRLEN + GENL_HDRLEN,
                      nlh.nlmsg_len - NLMSG_HDRLEN - GENL_HDRLEN,
                      tb, CTRL_ATTR_MAX);
      if (tb[CTRL_ATTR_FAMILY_ID].data && tb[CTRL_ATTR_FAMILY_ID].len >= sizeof (guint16)) {
        guint16 id = 0;

        memcpy (&id, tb[CTRL_ATTR_FAMILY_ID].data, sizeof (id));
        return id;
      }
    }

    aligned_len = NLMSG_ALIGN (nlh.nlmsg_len);
    if (aligned_len == 0)
      break;
    off += aligned_len;
  }

  return 0;
}


static gboolean
nl_iface_has_carrier (const char *ifname)
{
  g_autofree char *path = NULL;
  g_autofree char *contents = NULL;

  path = g_strdup_printf ("/sys/class/net/%s/carrier", ifname);
  if (!g_file_get_contents (path, &contents, NULL, NULL))
    return FALSE;

  g_strstrip (contents);
  return g_strcmp0 (contents, "1") == 0;
}


static gboolean
nl_iface_is_enabled (const char *ifname)
{
  g_autofree char *flags_path = NULL;
  g_autofree char *flags_str = NULL;
  g_autofree char *phy_path = NULL;
  g_autoptr (GDir) dir = NULL;
  guint64 flags;
  const char *entry;

  flags_path = g_strdup_printf ("/sys/class/net/%s/flags", ifname);
  if (!g_file_get_contents (flags_path, &flags_str, NULL, NULL))
    return FALSE;

  flags = g_ascii_strtoull (g_strstrip (flags_str), NULL, 16);
  if ((flags & IFF_UP) == 0)
    return FALSE;

  phy_path = g_strdup_printf ("/sys/class/net/%s/phy80211", ifname);
  dir = g_dir_open (phy_path, 0, NULL);
  if (dir) {
    while ((entry = g_dir_read_name (dir)) != NULL) {
      g_autofree char *soft_path = NULL;
      g_autofree char *hard_path = NULL;
      g_autofree char *val = NULL;

      if (!g_str_has_prefix (entry, "rfkill"))
        continue;

      soft_path = g_build_filename (phy_path, entry, "soft", NULL);
      if (g_file_get_contents (soft_path, &val, NULL, NULL) && val[0] == '1')
        return FALSE;
      g_clear_pointer (&val, g_free);

      hard_path = g_build_filename (phy_path, entry, "hard", NULL);
      if (g_file_get_contents (hard_path, &val, NULL, NULL) && val[0] == '1')
        return FALSE;
    }
  }

  return TRUE;
}


static guint8
nl_dbm_to_strength (gint8 dbm)
{
  if (dbm >= -50)
    return 100;
  if (dbm <= -100)
    return 0;
  return (guint8) (2 * (dbm + 100));
}


static void
nl_query_wifi_state (gboolean  *out_present,
                     gboolean  *out_enabled,
                     gboolean  *out_associated,
                     char     **out_ssid,
                     guint8    *out_strength,
                     gboolean  *out_has_signal)
{
  int fd;
  struct timeval tv = { .tv_sec = 0, .tv_usec = 500000 };
  guint16 nl80211_id;
  guint32 buf32[NL_RECV_BUF_U32];
  guint8 *buf = (guint8 *) buf32;
  guint32 best_ifindex = 0;
  char best_ifname[IFNAMSIZ] = { 0 };
  guint8 best_ssid[32] = { 0 };
  gsize best_ssid_len = 0;
  gboolean best_associated = FALSE;
  gboolean done = FALSE;

  *out_present = FALSE;
  *out_enabled = FALSE;
  *out_associated = FALSE;
  *out_ssid = NULL;
  *out_strength = 0;
  *out_has_signal = FALSE;

  fd = socket (AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_GENERIC);
  if (fd < 0)
    return;

  setsockopt (fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof (tv));

  nl80211_id = nl_get_family_id (fd, "nl80211");
  if (nl80211_id == 0) {
    close (fd);
    return;
  }

  if (!nl_send_genl_msg (fd, nl80211_id, NLM_F_REQUEST | NLM_F_DUMP, 2,
                         NL80211_CMD_GET_INTERFACE, 0, 0, NULL, 0)) {
    close (fd);
    return;
  }

  while (!done) {
    ssize_t n = recv (fd, buf, sizeof (buf32), 0);
    gsize off = 0;

    if (n <= 0)
      break;

    while (off + NLMSG_HDRLEN <= (gsize) n) {
      struct nlmsghdr nlh;
      gsize aligned_len;

      memcpy (&nlh, buf + off, sizeof (nlh));
      if (nlh.nlmsg_len < NLMSG_HDRLEN || off + nlh.nlmsg_len > (gsize) n) {
        done = TRUE;
        break;
      }

      if (nlh.nlmsg_type == NLMSG_DONE || nlh.nlmsg_type == NLMSG_ERROR) {
        done = TRUE;
        break;
      }

      if (nlh.nlmsg_type == nl80211_id && nlh.nlmsg_len >= NLMSG_HDRLEN + GENL_HDRLEN) {
        NlAttrVal tb[NL80211_ATTR_MAX + 1];
        guint32 iftype = 0;
        guint32 ifindex = 0;
        char ifname[IFNAMSIZ] = { 0 };

        nl_parse_attrs (buf + off + NLMSG_HDRLEN + GENL_HDRLEN,
                        nlh.nlmsg_len - NLMSG_HDRLEN - GENL_HDRLEN,
                        tb, NL80211_ATTR_MAX);

        if (tb[NL80211_ATTR_IFTYPE].data && tb[NL80211_ATTR_IFTYPE].len >= sizeof (iftype))
          memcpy (&iftype, tb[NL80211_ATTR_IFTYPE].data, sizeof (iftype));

        if (tb[NL80211_ATTR_IFINDEX].data && tb[NL80211_ATTR_IFINDEX].len >= sizeof (ifindex))
          memcpy (&ifindex, tb[NL80211_ATTR_IFINDEX].data, sizeof (ifindex));

        if (tb[NL80211_ATTR_IFNAME].data && tb[NL80211_ATTR_IFNAME].len > 0) {
          gsize copy_len = MIN ((gsize) tb[NL80211_ATTR_IFNAME].len, sizeof (ifname) - 1);

          memcpy (ifname, tb[NL80211_ATTR_IFNAME].data, copy_len);
          ifname[copy_len] = '\0';
        }

        if (iftype == NL80211_IFTYPE_STATION && ifindex != 0 && ifname[0] != '\0') {
          gboolean has_ssid = tb[NL80211_ATTR_SSID].data && tb[NL80211_ATTR_SSID].len > 0;
          gboolean assoc = has_ssid || nl_iface_has_carrier (ifname);

          if (best_ifindex == 0 || (assoc && !best_associated)) {
            best_ifindex = ifindex;
            g_strlcpy (best_ifname, ifname, sizeof (best_ifname));
            best_associated = assoc;
            best_ssid_len = 0;
            if (has_ssid) {
              best_ssid_len = MIN ((gsize) tb[NL80211_ATTR_SSID].len, sizeof (best_ssid));
              memcpy (best_ssid, tb[NL80211_ATTR_SSID].data, best_ssid_len);
            }
          }
        }
      }

      aligned_len = NLMSG_ALIGN (nlh.nlmsg_len);
      if (aligned_len == 0) {
        done = TRUE;
        break;
      }
      off += aligned_len;
    }
  }

  if (best_ifindex == 0) {
    close (fd);
    return;
  }

  *out_present = TRUE;
  *out_enabled = nl_iface_is_enabled (best_ifname);

  if (!*out_enabled || !best_associated) {
    close (fd);
    return;
  }

  *out_associated = TRUE;
  if (best_ssid_len > 0)
    *out_ssid = nm_utils_ssid_to_utf8 (best_ssid, best_ssid_len);

  if (nl_send_genl_msg (fd, nl80211_id, NLM_F_REQUEST | NLM_F_DUMP, 3,
                        NL80211_CMD_GET_STATION, 0,
                        NL80211_ATTR_IFINDEX, &best_ifindex, sizeof (best_ifindex))) {
    done = FALSE;
    while (!done) {
      ssize_t n = recv (fd, buf, sizeof (buf32), 0);
      gsize off = 0;

      if (n <= 0)
        break;

      while (off + NLMSG_HDRLEN <= (gsize) n) {
        struct nlmsghdr nlh;
        gsize aligned_len;

        memcpy (&nlh, buf + off, sizeof (nlh));
        if (nlh.nlmsg_len < NLMSG_HDRLEN || off + nlh.nlmsg_len > (gsize) n) {
          done = TRUE;
          break;
        }

        if (nlh.nlmsg_type == NLMSG_DONE || nlh.nlmsg_type == NLMSG_ERROR) {
          done = TRUE;
          break;
        }

        if (nlh.nlmsg_type == nl80211_id && nlh.nlmsg_len >= NLMSG_HDRLEN + GENL_HDRLEN) {
          NlAttrVal tb[NL80211_ATTR_MAX + 1];

          nl_parse_attrs (buf + off + NLMSG_HDRLEN + GENL_HDRLEN,
                          nlh.nlmsg_len - NLMSG_HDRLEN - GENL_HDRLEN,
                          tb, NL80211_ATTR_MAX);
          if (tb[NL80211_ATTR_STA_INFO].data && tb[NL80211_ATTR_STA_INFO].len > 0) {
            NlAttrVal sta[NL80211_STA_INFO_MAX + 1];
            gint8 sig = 0;
            gboolean found_sig = FALSE;

            nl_parse_attrs (tb[NL80211_ATTR_STA_INFO].data,
                            tb[NL80211_ATTR_STA_INFO].len,
                            sta, NL80211_STA_INFO_MAX);
            if (sta[NL80211_STA_INFO_SIGNAL].data &&
                sta[NL80211_STA_INFO_SIGNAL].len >= sizeof (sig)) {
              memcpy (&sig, sta[NL80211_STA_INFO_SIGNAL].data, sizeof (sig));
              found_sig = TRUE;
            } else if (sta[NL80211_STA_INFO_SIGNAL_AVG].data &&
                       sta[NL80211_STA_INFO_SIGNAL_AVG].len >= sizeof (sig)) {
              memcpy (&sig, sta[NL80211_STA_INFO_SIGNAL_AVG].data, sizeof (sig));
              found_sig = TRUE;
            }

            if (found_sig) {
              *out_strength = nl_dbm_to_strength (sig);
              *out_has_signal = TRUE;
            }
          }
        }

        aligned_len = NLMSG_ALIGN (nlh.nlmsg_len);
        if (aligned_len == 0) {
          done = TRUE;
          break;
        }
        off += aligned_len;
      }
    }
  }

  close (fd);
}


static void
update_nl80211_state (PhoshWifiManager *self)
{
  gboolean present = FALSE;
  gboolean enabled = FALSE;
  gboolean associated = FALSE;
  gboolean has_signal = FALSE;
  guint8 strength = 0;
  g_autofree char *ssid = NULL;
  const char *icon_name;
  NMActiveConnectionState state;
  gboolean changed = FALSE;

  if (!use_nl80211_fallback (self))
    return;

  nl_query_wifi_state (&present, &enabled, &associated, &ssid, &strength, &has_signal);

  if (!present || !enabled) {
    icon_name = "network-wireless-disabled-symbolic";
    state = NM_ACTIVE_CONNECTION_STATE_UNKNOWN;
  } else if (!associated) {
    icon_name = "network-wireless-offline-symbolic";
    state = NM_ACTIVE_CONNECTION_STATE_DEACTIVATED;
  } else {
    icon_name = has_signal ? phosh_util_get_icon_by_wifi_strength (strength, FALSE)
                           : "network-wireless-connected-symbolic";
    state = NM_ACTIVE_CONNECTION_STATE_ACTIVATED;
  }

  self->nl_strength = strength;
  if (self->nl_associated != associated) {
    self->nl_associated = associated;
    changed = TRUE;
  }

  if (self->is_hotspot_master) {
    self->is_hotspot_master = FALSE;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_IS_HOTSPOT_MASTER]);
  }

  if (self->present != present) {
    self->present = present;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_PRESENT]);
    changed = TRUE;
  }

  if (self->enabled != enabled) {
    self->enabled = enabled;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_ENABLED]);
    changed = TRUE;
  }

  if (g_strcmp0 (self->ssid, ssid) != 0) {
    g_free (self->ssid);
    self->ssid = g_steal_pointer (&ssid);
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_SSID]);
  }

  if (self->state != state) {
    self->state = state;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_STATE]);
    changed = TRUE;
  }

  if (g_strcmp0 (self->icon_name, icon_name) != 0) {
    self->icon_name = icon_name;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_ICON_NAME]);
    changed = TRUE;
  }

  if (changed) {
    g_message ("Wi-Fi status (nl80211): present=%d enabled=%d associated=%d icon-name=%s state=%d strength=%u",
               self->present, self->enabled, self->nl_associated,
               self->icon_name, self->state, self->nl_strength);
  }
}


static gboolean
on_nl80211_poll (gpointer user_data)
{
  PhoshWifiManager *self = PHOSH_WIFI_MANAGER (user_data);

  if (!use_nl80211_fallback (self)) {
    self->nl_poll_id = 0;
    return G_SOURCE_REMOVE;
  }

  update_nl80211_state (self);
  return G_SOURCE_CONTINUE;
}


static void
start_nl80211_fallback (PhoshWifiManager *self)
{
  update_nl80211_state (self);

  if (!self->nl_poll_id)
    self->nl_poll_id = g_timeout_add_seconds (NL_FALLBACK_POLL_SECONDS, on_nl80211_poll, self);
}


static void
on_nmclient_running_changed (PhoshWifiManager *self, GParamSpec *pspec, NMClient *nmclient)
{
  g_return_if_fail (PHOSH_IS_WIFI_MANAGER (self));
  g_return_if_fail (NM_IS_CLIENT (nmclient));

  if (nm_client_get_nm_running (nmclient)) {
    g_clear_handle_id (&self->nl_poll_id, g_source_remove);
    self->nl_associated = FALSE;
    self->nl_strength = 0;
    on_nmclient_devices_changed (self, NULL, self->nmclient);
  } else {
    cleanup_all_wifi_devices (self);
    if (self->active) {
      g_signal_handlers_disconnect_by_data (self->active, self);
      g_clear_object (&self->active);
    }
    start_nl80211_fallback (self);
  }
}


static void
on_nm_client_ready (GObject *obj, GAsyncResult *res, gpointer data)
{
  g_autoptr (GError) err = NULL;
  PhoshWifiManager *self;
  NMClient *client;

  client = nm_client_new_finish (res, &err);
  if (client == NULL) {
    if (g_error_matches (err, G_IO_ERROR, G_IO_ERROR_CANCELLED))
      return;
    g_message ("Failed to init NM: %s", err->message);
    self = PHOSH_WIFI_MANAGER (data);
    start_nl80211_fallback (self);
    return;
  }

  self = PHOSH_WIFI_MANAGER (data);
  self->nmclient = client;

  g_signal_connect_swapped (self->nmclient, "notify::nm-running",
                            G_CALLBACK (on_nmclient_running_changed), self);
  g_signal_connect_swapped (self->nmclient, "notify::wireless-enabled",
                            G_CALLBACK (on_nmclient_wireless_enabled_changed), self);
  g_signal_connect_swapped (self->nmclient, "notify::active-connections",
                            G_CALLBACK (on_nmclient_active_connections_changed), self);
  g_signal_connect_swapped (self->nmclient, "notify::devices",
                            G_CALLBACK (on_nmclient_devices_changed), self);

  if (nm_client_get_nm_running (self->nmclient)) {
    on_nmclient_devices_changed (self, NULL, self->nmclient);
  } else {
    g_message ("NetworkManager not running on system bus, using nl80211 fallback");
    start_nl80211_fallback (self);
  }

  g_debug ("Wifi manager initialized");
}


static void
phosh_wifi_manager_constructed (GObject *object)
{
  PhoshWifiManager *self = PHOSH_WIFI_MANAGER (object);

  self->networks = g_list_store_new (PHOSH_TYPE_WIFI_NETWORK);
  self->devices = g_list_store_new (PHOSH_TYPE_WIFI_DEVICE);

  self->cancel = g_cancellable_new ();
  nm_client_new_async (self->cancel, on_nm_client_ready, self);

  G_OBJECT_CLASS (phosh_wifi_manager_parent_class)->constructed (object);
}


static void
phosh_wifi_manager_dispose (GObject *object)
{
  PhoshWifiManager *self = PHOSH_WIFI_MANAGER (object);

  g_cancellable_cancel (self->cancel);
  g_clear_object (&self->cancel);

  if (self->nmclient) {
    g_signal_handlers_disconnect_by_data (self->nmclient, self);
    g_clear_object (&self->nmclient);
  }

  g_clear_handle_id (&self->scanning_id, g_source_remove);
  g_clear_handle_id (&self->nl_poll_id, g_source_remove);

  cleanup_all_wifi_devices (self);
  g_clear_object (&self->ap);
  g_clear_object (&self->active);
  g_clear_object (&self->conn_dev);
  g_clear_object (&self->dev);

  g_clear_pointer (&self->ssid, g_free);

  g_clear_object (&self->devices);
  g_clear_object (&self->networks);

  G_OBJECT_CLASS (phosh_wifi_manager_parent_class)->dispose (object);
}


static void
phosh_wifi_manager_class_init (PhoshWifiManagerClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);

  object_class->constructed = phosh_wifi_manager_constructed;
  object_class->dispose = phosh_wifi_manager_dispose;

  object_class->get_property = phosh_wifi_manager_get_property;

  /**
   * PhoshWifiManager:icon-name:
   *
   * The Wi-Fi icon name
   */
  props[PROP_ICON_NAME] =
    g_param_spec_string ("icon-name", "", "",
                         NULL,
                         G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
  /**
   * PhoshWifiManager:ssid:
   *
   * The Wi-Fi ssid, if connected
   */
  props[PROP_SSID] =
    g_param_spec_string ("ssid", "", "",
                         NULL,
                         G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
  /**
   * PhoshWifiManager:enabled
   *
   * Whether Wi-Fi is enabled and a Wi-Fi device is available
   */
  props[PROP_ENABLED] =
    g_param_spec_boolean ("enabled", "", "",
                          FALSE,
                          G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
  /**
   * PhoshWifiManager:present:
   *
   * Whether Wi-Fi hardware is present
   */
  props[PROP_PRESENT] =
    g_param_spec_boolean ("present", "", "",
                          FALSE,
                          G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
  /**
   * PhoshWifiManager:hotspot-master:
   *
   * Whether we're a hotspot master at the moment
   */
  props[PROP_IS_HOTSPOT_MASTER] =
    g_param_spec_boolean ("is-hotspot-master", "", "",
                          FALSE,
                          G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
  /**
   * PhoshWifiManager:networks:
   *
   * List of Wi-Fi networks
   */
  props[PROP_NETWORKS] =
    g_param_spec_object ("networks", "", "",
                         G_TYPE_LIST_STORE,
                         G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);
  /**
   * PhoshWifiManager:devices:
   *
   * List of tracked Wi-Fi devices (PhoshWifiDevice)
   */
  props[PROP_DEVICES] =
    g_param_spec_object ("devices", "", "",
                         G_TYPE_LIST_STORE,
                         G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);
  /**
   * PhoshWifiManager:state:
   *
   * State of the active connection
   */
  props[PROP_STATE] =
    g_param_spec_enum ("state", "", "",
                       NM_TYPE_ACTIVE_CONNECTION_STATE, NM_ACTIVE_CONNECTION_STATE_UNKNOWN,
                       G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
  /**
   * PhoshWifiManager:scanning:
   *
   * Whether a Wi-Fi scan is ongoing
   */
  props[PROP_SCANNING] =
    g_param_spec_boolean ("scanning", "", "",
                          FALSE,
                          G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);

  g_object_class_install_properties (object_class, PROP_LAST_PROP, props);
}


static void
phosh_wifi_manager_init (PhoshWifiManager *self)
{
  self->icon_name = "network-wireless-disabled-symbolic";
}


PhoshWifiManager *
phosh_wifi_manager_new (void)
{
  return PHOSH_WIFI_MANAGER (g_object_new (PHOSH_TYPE_WIFI_MANAGER, NULL));
}


guint8
phosh_wifi_manager_get_strength (PhoshWifiManager *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_MANAGER (self), 0);

  if (!self->conn_dev || !self->ap) {
    if (use_nl80211_fallback (self) && self->nl_associated)
      return self->nl_strength;
    return 0;
  }

  return nm_access_point_get_strength (self->ap);
}

const char *
phosh_wifi_manager_get_icon_name (PhoshWifiManager *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_MANAGER (self), NULL);

  return self->icon_name;
}


const char *
phosh_wifi_manager_get_ssid (PhoshWifiManager *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_MANAGER (self), NULL);

  return self->ssid;
}

gboolean
phosh_wifi_manager_get_enabled (PhoshWifiManager *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_MANAGER (self), FALSE);

  return self->enabled;
}


void
phosh_wifi_manager_set_enabled (PhoshWifiManager *self, gboolean enabled)
{
  int DEFAULT_TIMEOUT_MSEC = -1;

  g_return_if_fail (PHOSH_IS_WIFI_MANAGER (self));

  if (enabled == self->enabled)
    return;

  if (use_nl80211_fallback (self)) {
    g_message ("Ignoring Wi-Fi enable toggle: NetworkManager is not running");
    return;
  }

  g_return_if_fail (NM_IS_CLIENT (self->nmclient));

  g_message ("Setting NM WirelessEnabled=%s", enabled ? "true" : "false");
  nm_client_dbus_set_property (self->nmclient,
                               NM_DBUS_PATH,
                               NM_DBUS_INTERFACE,
                               "WirelessEnabled",
                               g_variant_new_boolean (enabled),
                               DEFAULT_TIMEOUT_MSEC,
                               NULL, NULL, NULL);
}


gboolean
phosh_wifi_manager_get_present (PhoshWifiManager *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_MANAGER (self), FALSE);

  return self->present;
}

/**
 * phosh_wifi_manager_is_hotspot_master:
 *
 * Whether we're currently a hotspot master
 *
 * Returns: %TRUE if hotspot master, %FALSE otherwise
 */
gboolean
phosh_wifi_manager_is_hotspot_master (PhoshWifiManager *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_MANAGER (self), FALSE);

  return self->is_hotspot_master;
}

void
phosh_wifi_manager_set_hotspot_master (PhoshWifiManager *self, gboolean is_hotspot_master)
{
  g_return_if_fail (PHOSH_IS_WIFI_MANAGER (self));

  if (use_nl80211_fallback (self))
    return;

  if (self->primary_dev) {
    phosh_wifi_device_set_hotspot_master (self->primary_dev, is_hotspot_master);
    return;
  }

  g_return_if_fail (self->dev != NULL);

  if (self->is_hotspot_master == is_hotspot_master)
    return;

  if (self->is_hotspot_master)
    stop_hotspot (self);
  else
    start_hotspot (self);
}

/**
 * phosh_wifi_manager_get_networks:
 * @self: The wifi manager
 *
 * Get the list store of known Wi-Fi networks.
 *
 * Returns:(transfer none): The Wi-Fi networks
 */
GListStore *
phosh_wifi_manager_get_networks (PhoshWifiManager *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_MANAGER (self), FALSE);

  return self->networks;
}


void
phosh_wifi_manager_connect_network (PhoshWifiManager *self, PhoshWifiNetwork *network)
{
  g_return_if_fail (PHOSH_IS_WIFI_MANAGER (self));

  if (use_nl80211_fallback (self) || !self->primary_dev)
    return;

  phosh_wifi_device_connect_network (self->primary_dev, network);
}


void
phosh_wifi_manager_request_scan (PhoshWifiManager *self)
{
  g_return_if_fail (PHOSH_IS_WIFI_MANAGER (self));

  if (use_nl80211_fallback (self) || !self->primary_dev)
    return;

  phosh_wifi_device_request_scan (self->primary_dev);
}

/**
 * phosh_wifi_manager_get_scanning:
 * @self: The WiFi manager
 *
 * Get whether a WiFi scan is in progress
 *
 * Returns: `TRUE` if scanning, otherwise `FALSE`
 */
gboolean
phosh_wifi_manager_get_scanning (PhoshWifiManager *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_MANAGER (self), FALSE);

  return self->scanning;
}


NMActiveConnectionState
phosh_wifi_manager_get_state (PhoshWifiManager *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_MANAGER (self), NM_ACTIVE_CONNECTION_STATE_UNKNOWN);

  return self->state;
}


NMActiveConnection *
phosh_wifi_manager_get_active_connection (PhoshWifiManager *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_MANAGER (self), NULL);

  return self->active;
}


GListStore *
phosh_wifi_manager_get_devices (PhoshWifiManager *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_MANAGER (self), NULL);

  return self->devices;
}


PhoshWifiDevice *
phosh_wifi_manager_get_primary_device (PhoshWifiManager *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_MANAGER (self), NULL);

  return self->primary_dev;
}


const char *
phosh_wifi_device_get_iface (PhoshWifiDevice *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_DEVICE (self), NULL);

  return self->iface;
}


NMDeviceWifi *
phosh_wifi_device_get_nm_device (PhoshWifiDevice *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_DEVICE (self), NULL);

  return self->dev;
}


guint8
phosh_wifi_device_get_strength (PhoshWifiDevice *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_DEVICE (self), 0);

  return self->ap ? nm_access_point_get_strength (self->ap) : 0;
}


const char *
phosh_wifi_device_get_icon_name (PhoshWifiDevice *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_DEVICE (self), NULL);

  return self->icon_name;
}


const char *
phosh_wifi_device_get_ssid (PhoshWifiDevice *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_DEVICE (self), NULL);

  return self->ssid;
}


gboolean
phosh_wifi_device_get_enabled (PhoshWifiDevice *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_DEVICE (self), FALSE);

  return self->enabled;
}


void
phosh_wifi_device_set_enabled (PhoshWifiDevice *self, gboolean enabled)
{
  guint n_devs;

  g_return_if_fail (PHOSH_IS_WIFI_DEVICE (self));

  if (!self->nmclient || !nm_client_get_nm_running (self->nmclient) || !self->dev)
    return;

  n_devs = self->manager ? g_list_model_get_n_items (G_LIST_MODEL (self->manager->devices)) : 1;

  if (enabled) {
    if (!nm_client_wireless_get_enabled (self->nmclient)) {
      g_message ("Wi-Fi device %s: enabling NM WirelessEnabled",
                 self->iface ? self->iface : "unknown");
      nm_client_dbus_set_property (self->nmclient,
                                   NM_DBUS_PATH,
                                   NM_DBUS_INTERFACE,
                                   "WirelessEnabled",
                                   g_variant_new_boolean (TRUE),
                                   -1,
                                   NULL, NULL, NULL);
    }
    if (!nm_device_get_managed (NM_DEVICE (self->dev))) {
      g_message ("Wi-Fi device %s: setting NM Managed=true",
                 self->iface ? self->iface : "unknown");
      set_dev_managed (self->nmclient, self->dev, TRUE);
    }
  } else if (n_devs <= 1) {
    g_message ("Wi-Fi device %s (single adapter): setting NM WirelessEnabled=false",
               self->iface ? self->iface : "unknown");
    nm_client_dbus_set_property (self->nmclient,
                                 NM_DBUS_PATH,
                                 NM_DBUS_INTERFACE,
                                 "WirelessEnabled",
                                 g_variant_new_boolean (FALSE),
                                 -1,
                                 NULL, NULL, NULL);
  } else {
    g_message ("Wi-Fi device %s: setting NM Managed=false",
               self->iface ? self->iface : "unknown");
    set_dev_managed (self->nmclient, self->dev, FALSE);
  }
}


gboolean
phosh_wifi_device_get_present (PhoshWifiDevice *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_DEVICE (self), FALSE);

  return self->dev != NULL;
}


GListStore *
phosh_wifi_device_get_networks (PhoshWifiDevice *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_DEVICE (self), NULL);

  return self->networks;
}


gboolean
phosh_wifi_device_is_hotspot_master (PhoshWifiDevice *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_DEVICE (self), FALSE);

  return self->is_hotspot_master;
}


void
phosh_wifi_device_set_hotspot_master (PhoshWifiDevice *self, gboolean is_hotspot_master)
{
  NMDeviceWifiCapabilities caps;
  const char *wifi_mode;
  const GPtrArray *connections;
  NMConnection *hotspot_conn = NULL;

  g_return_if_fail (PHOSH_IS_WIFI_DEVICE (self));

  if (!self->nmclient || !nm_client_get_nm_running (self->nmclient) || !self->dev)
    return;

  if (self->is_hotspot_master == is_hotspot_master)
    return;

  if (self->is_hotspot_master) {
    if (self->active)
      nm_client_deactivate_connection_async (self->nmclient,
                                             self->active,
                                             self->cancel,
                                             on_hotspot_connection_deactivated,
                                             NULL);
    return;
  }

  caps = nm_device_wifi_get_capabilities (self->dev);
  if (caps & NM_WIFI_DEVICE_CAP_AP)
    wifi_mode = NM_SETTING_WIRELESS_MODE_AP;
  else if (caps & NM_WIFI_DEVICE_CAP_ADHOC)
    wifi_mode = NM_SETTING_WIRELESS_MODE_ADHOC;
  else
    return;

  connections = nm_client_get_connections (self->nmclient);
  for (guint i = 0; connections && i < connections->len; i++) {
    NMConnection *conn = g_ptr_array_index (connections, i);
    NMSettingWireless *s_wifi = nm_connection_get_setting_wireless (conn);

    if (!s_wifi)
      continue;
    if (g_strcmp0 (nm_setting_wireless_get_mode (s_wifi), wifi_mode) != 0)
      continue;
    if (!nm_device_connection_compatible (NM_DEVICE (self->dev), conn, NULL))
      continue;

    hotspot_conn = conn;
    break;
  }

  if (!hotspot_conn) {
    g_autoptr (NMConnection) new_conn = create_hotspot_connection ("Phosh Hotspot", wifi_mode, caps);

    nm_client_add_and_activate_connection_async (self->nmclient,
                                                 new_conn,
                                                 NM_DEVICE (self->dev),
                                                 NULL,
                                                 self->cancel,
                                                 on_hotspot_connection_add_and_activated,
                                                 NULL);
  } else {
    nm_client_activate_connection_async (self->nmclient,
                                         hotspot_conn,
                                         NM_DEVICE (self->dev),
                                         NULL,
                                         self->cancel,
                                         on_hotspot_connection_activated,
                                         NULL);
  }
}


void
phosh_wifi_device_connect_network (PhoshWifiDevice  *self,
                                   PhoshWifiNetwork *network)
{
  NMAccessPoint *ap;
  const GPtrArray *all_cnx;
  g_autoptr (GPtrArray) wifi_cnx = NULL;
  g_autoptr (GPtrArray) ap_cnx = NULL;

  g_return_if_fail (PHOSH_IS_WIFI_DEVICE (self));
  g_return_if_fail (PHOSH_IS_WIFI_NETWORK (network));

  if (!self->nmclient || !nm_client_get_nm_running (self->nmclient) || !self->dev)
    return;

  phosh_wifi_network_set_is_connecting (network, TRUE);
  ap = phosh_wifi_network_get_best_access_point (network);

  all_cnx = nm_client_get_connections (self->nmclient);
  wifi_cnx = nm_device_filter_connections (NM_DEVICE (self->dev), all_cnx);
  ap_cnx = nm_access_point_filter_connections (ap, wifi_cnx);

  if (ap_cnx->len == 0) {
    nm_client_add_and_activate_connection_async (self->nmclient,
                                                 NULL,
                                                 NM_DEVICE (self->dev),
                                                 nm_object_get_path (NM_OBJECT (ap)),
                                                 self->cancel,
                                                 on_wifi_connection_added_and_activated,
                                                 network);
  } else {
    nm_client_activate_connection_async (self->nmclient,
                                         NULL,
                                         NM_DEVICE (self->dev),
                                         nm_object_get_path (NM_OBJECT (ap)),
                                         self->cancel,
                                         on_wifi_connection_activated,
                                         network);
  }
}


void
phosh_wifi_device_request_scan (PhoshWifiDevice *self)
{
  g_return_if_fail (PHOSH_IS_WIFI_DEVICE (self));

  if (!self->nmclient || !nm_client_get_nm_running (self->nmclient) || !self->dev)
    return;

  self->last_scan = nm_device_wifi_get_last_scan (self->dev);
  nm_device_wifi_request_scan_async (self->dev, self->cancel, on_wifi_dev_request_scan, self);
}


gboolean
phosh_wifi_device_get_scanning (PhoshWifiDevice *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_DEVICE (self), FALSE);

  return self->scanning;
}


NMActiveConnectionState
phosh_wifi_device_get_state (PhoshWifiDevice *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_DEVICE (self), NM_ACTIVE_CONNECTION_STATE_UNKNOWN);

  return self->state;
}


NMActiveConnection *
phosh_wifi_device_get_active_connection (PhoshWifiDevice *self)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_DEVICE (self), NULL);

  return self->active;
}
