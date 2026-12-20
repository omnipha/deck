/*
 * Copyright (C) 2023 Tether Operations Limited
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Author: Arun Mani J <arunmani@peartree.to>
 */

#define G_LOG_DOMAIN "phosh-wifi-status-page"

#include "shell-priv.h"
#include "status-page-placeholder.h"
#include "wifi-network-row.h"
#include "wifi-status-page.h"

/**
 * PhoshWifiStatusPage:
 *
 * A widget to display list of Wi-Fi access points when the corresponding PhoshQuickSetting is
 * activated.
 */

enum {
  PROP_0,
  PROP_WIFI_DEVICE,
  PROP_LAST_PROP
};
static GParamSpec *props[PROP_LAST_PROP];

struct _PhoshWifiStatusPage {
  PhoshStatusPage             parent_instance;

  GtkStack                   *wifi_scan;
  GtkSpinner                 *wifi_scan_spinner;
  GtkStack                   *stack;
  GtkListBox                 *networks;
  PhoshStatusPagePlaceholder *empty_state;
  GtkButton                  *empty_state_btn;

  PhoshWifiManager           *wifi;
  PhoshWifiDevice            *device; /* optional: specific adapter */
  char                       *connecting_network;
};

G_DEFINE_TYPE (PhoshWifiStatusPage, phosh_wifi_status_page, PHOSH_TYPE_STATUS_PAGE);

static void
update_title (PhoshWifiStatusPage *self)
{
  const char *iface = NULL;
  gboolean multi = FALSE;

  if (self->device) {
    iface = phosh_wifi_device_get_iface (self->device);
    multi = TRUE;
  } else if (self->wifi) {
    GListStore *devs = phosh_wifi_manager_get_devices (self->wifi);
    PhoshWifiDevice *primary = phosh_wifi_manager_get_primary_device (self->wifi);

    if (devs && g_list_model_get_n_items (G_LIST_MODEL (devs)) > 1 && primary) {
      iface = phosh_wifi_device_get_iface (primary);
      multi = TRUE;
    }
  }

  if (multi && iface) {
    g_autofree char *title = g_strdup_printf (_("Wi-Fi · %s"), iface);

    phosh_status_page_set_title (PHOSH_STATUS_PAGE (self), title);
  } else {
    phosh_status_page_set_title (PHOSH_STATUS_PAGE (self), _("Wi-Fi"));
  }
}

static GListModel *
get_networks_model (PhoshWifiStatusPage *self)
{
  if (self->device)
    return G_LIST_MODEL (phosh_wifi_device_get_networks (self->device));
  return G_LIST_MODEL (phosh_wifi_manager_get_networks (self->wifi));
}

static void
set_visible_page (PhoshWifiStatusPage *self)
{
  gboolean wifi_absent;
  gboolean wifi_disabled;
  gboolean hotspot_enabled;
  GListModel *devices;
  gboolean empty_state = TRUE;
  const char *icon_name;
  const char *title;
  const char *button_label;

  update_title (self);

  if (self->device) {
    wifi_absent = !phosh_wifi_device_get_present (self->device);
    wifi_disabled = !phosh_wifi_device_get_enabled (self->device);
    hotspot_enabled = phosh_wifi_device_is_hotspot_master (self->device);
  } else {
    wifi_absent = !phosh_wifi_manager_get_present (self->wifi);
    wifi_disabled = !phosh_wifi_manager_get_enabled (self->wifi);
    hotspot_enabled = phosh_wifi_manager_is_hotspot_master (self->wifi);
  }
  devices = get_networks_model (self);

  if (wifi_absent) {
    icon_name = "network-wireless-hardware-disabled-symbolic";
    title = _("No Wi-Fi Device Found");
    button_label = NULL;
  } else if (wifi_disabled) {
    icon_name = "network-wireless-disabled-symbolic";
    title = _("Wi-Fi Disabled");
    button_label = _("Enable Wi-Fi");
  } else if (hotspot_enabled) {
    icon_name = "network-wireless-hotspot-symbolic";
    title = _("Wi-Fi Hotspot Active");
    button_label = _("Turn Off");
  } else if (g_list_model_get_item (devices, 0) == NULL) {
    icon_name = "network-wireless-no-route-symbolic";
    title = _("No Wi-Fi Hotspots");
    button_label = NULL;
  } else {
    empty_state = FALSE;
  }

  if (empty_state) {
    phosh_status_page_placeholder_set_icon_name (self->empty_state, icon_name);
    phosh_status_page_placeholder_set_title (self->empty_state, title);
    gtk_button_set_label (self->empty_state_btn, button_label);
    gtk_widget_set_visible (GTK_WIDGET (self->empty_state_btn), button_label != NULL);
    gtk_stack_set_visible_child_name (self->stack, "empty-state");
  } else {
    gtk_stack_set_visible_child_name (self->stack, "list_box");
  }

  gtk_widget_set_visible (GTK_WIDGET (self->wifi_scan), !wifi_disabled && !hotspot_enabled);
}


static void
on_ssid_changed (PhoshWifiStatusPage *self)
{
  const char *ssid;

  g_assert (PHOSH_IS_WIFI_STATUS_PAGE (self));

  ssid = self->device ? phosh_wifi_device_get_ssid (self->device) :
                        phosh_wifi_manager_get_ssid (self->wifi);
  if (ssid && self->connecting_network && g_str_equal (ssid, self->connecting_network)) {
    g_signal_emit_by_name (self, "done", NULL);
    g_clear_pointer (&self->connecting_network, g_free);
  }
}


static void
on_scanning_changed (PhoshWifiStatusPage *self)
{
  gboolean scanning;
  const char *page;

  g_assert (PHOSH_IS_WIFI_STATUS_PAGE (self));

  scanning = self->device ? phosh_wifi_device_get_scanning (self->device) :
                            phosh_wifi_manager_get_scanning (self->wifi);
  if (scanning)
    gtk_spinner_start (self->wifi_scan_spinner);
  else
    gtk_spinner_stop (self->wifi_scan_spinner);

  page = scanning ? "spinner" : "button";
  gtk_stack_set_visible_child_name (self->wifi_scan, page);
}


static void
on_placeholder_clicked (PhoshWifiStatusPage *self, GtkWidget *widget)
{
  if (self->device) {
    if (!phosh_wifi_device_get_enabled (self->device))
      phosh_wifi_device_set_enabled (self->device, TRUE);
    else if (phosh_wifi_device_is_hotspot_master (self->device))
      phosh_wifi_device_set_hotspot_master (self->device, FALSE);
    return;
  }

  gboolean wifi_disabled = !phosh_wifi_manager_get_enabled (self->wifi);
  gboolean hotspot_enabled = phosh_wifi_manager_is_hotspot_master (self->wifi);
  GListStore *devs = phosh_wifi_manager_get_devices (self->wifi);
  PhoshWifiDevice *primary = phosh_wifi_manager_get_primary_device (self->wifi);

  if (wifi_disabled) {
    if (devs && g_list_model_get_n_items (G_LIST_MODEL (devs)) > 1 && primary) {
      g_message ("Wi-Fi status-page placeholder clicked (%s): enabling %s",
                 G_OBJECT_TYPE_NAME (widget), phosh_wifi_device_get_iface (primary));
      phosh_wifi_device_set_enabled (primary, TRUE);
    } else {
      g_message ("Wi-Fi status-page placeholder clicked (%s): enabling WirelessEnabled",
                 G_OBJECT_TYPE_NAME (widget));
      phosh_wifi_manager_set_enabled (self->wifi, TRUE);
    }
  } else if (hotspot_enabled) {
    phosh_wifi_manager_set_hotspot_master (self->wifi, FALSE);
  }
}


static void
on_wifi_scan_clicked (PhoshWifiStatusPage *self)
{
  if (self->device)
    phosh_wifi_device_request_scan (self->device);
  else
    phosh_wifi_manager_request_scan (self->wifi);
}


static void
on_network_activated (PhoshWifiStatusPage *self, GtkWidget *row)
{
  gint index;
  g_autoptr (PhoshWifiNetwork) network = NULL;

  g_return_if_fail (GTK_IS_LIST_BOX_ROW (row));

  index = gtk_list_box_row_get_index (GTK_LIST_BOX_ROW (row));
  network = g_list_model_get_item (get_networks_model (self), index);
  if (!network)
    return;

  /* Remember the network we're connecting to so we can close the
   * status page if connecting works */
  g_free (self->connecting_network);
  self->connecting_network = g_strdup (phosh_wifi_network_get_ssid (network));

  if (self->device)
    phosh_wifi_device_connect_network (self->device, network);
  else
    phosh_wifi_manager_connect_network (self->wifi, network);
}


static GtkWidget *
create_network_row (gpointer item, gpointer user_data)
{
  PhoshWifiNetwork *network = PHOSH_WIFI_NETWORK (item);
  GtkWidget *row;

  row = phosh_wifi_network_row_new (network);
  return row;
}


static void
phosh_wifi_status_page_set_property (GObject      *object,
                                     guint         property_id,
                                     const GValue *value,
                                     GParamSpec   *pspec)
{
  PhoshWifiStatusPage *self = PHOSH_WIFI_STATUS_PAGE (object);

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
phosh_wifi_status_page_get_property (GObject    *object,
                                     guint       property_id,
                                     GValue     *value,
                                     GParamSpec *pspec)
{
  PhoshWifiStatusPage *self = PHOSH_WIFI_STATUS_PAGE (object);

  switch (property_id) {
  case PROP_WIFI_DEVICE:
    g_value_set_object (value, self->device);
    break;
  default:
    G_OBJECT_WARN_INVALID_PROPERTY_ID (object, property_id, pspec);
    break;
  }
}


static void
phosh_wifi_status_page_constructed (GObject *object)
{
  PhoshWifiStatusPage *self = PHOSH_WIFI_STATUS_PAGE (object);
  PhoshShell *shell;
  GListModel *model;

  G_OBJECT_CLASS (phosh_wifi_status_page_parent_class)->constructed (object);

  shell = phosh_shell_get_default ();
  self->wifi = g_object_ref (phosh_shell_get_wifi_manager (shell));

  if (self->wifi == NULL) {
    g_warning ("Failed to get Wi-Fi manager");
    return;
  }

  model = get_networks_model (self);

  if (self->device) {
    g_object_connect (self->device,
                      "swapped-object-signal::notify::present", set_visible_page, self,
                      "swapped-object-signal::notify::enabled", set_visible_page, self,
                      "swapped-object-signal::notify::iface", update_title, self,
                      "swapped-object-signal::notify::is-hotspot-master", set_visible_page, self,
                      "swapped-object-signal::notify::ssid", on_ssid_changed, self,
                      "swapped-object-signal::notify::scanning", on_scanning_changed, self,
                      NULL);
  } else {
    g_object_connect (self->wifi,
                      "swapped-object-signal::notify::present", set_visible_page, self,
                      "swapped-object-signal::notify::enabled", set_visible_page, self,
                      "swapped-object-signal::notify::is-hotspot-master", set_visible_page, self,
                      "swapped-object-signal::notify::ssid", on_ssid_changed, self,
                      "swapped-object-signal::notify::scanning", on_scanning_changed, self,
                      NULL);
    if (phosh_wifi_manager_get_devices (self->wifi)) {
      g_signal_connect_object (phosh_wifi_manager_get_devices (self->wifi),
                               "items-changed",
                               G_CALLBACK (update_title),
                               self,
                               G_CONNECT_SWAPPED);
    }
  }

  g_signal_connect_object (model,
                           "items-changed",
                           G_CALLBACK (set_visible_page),
                           self,
                           G_CONNECT_SWAPPED);

  gtk_list_box_bind_model (self->networks,
                           model,
                           create_network_row,
                           NULL,
                           NULL);
  set_visible_page (self);
}


static void
phosh_wifi_status_page_dispose (GObject *object)
{
  PhoshWifiStatusPage *self = PHOSH_WIFI_STATUS_PAGE (object);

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

  g_clear_pointer (&self->connecting_network, g_free);

  G_OBJECT_CLASS (phosh_wifi_status_page_parent_class)->dispose (object);
}


static void
phosh_wifi_status_page_class_init (PhoshWifiStatusPageClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

  object_class->constructed = phosh_wifi_status_page_constructed;
  object_class->dispose = phosh_wifi_status_page_dispose;
  object_class->get_property = phosh_wifi_status_page_get_property;
  object_class->set_property = phosh_wifi_status_page_set_property;

  props[PROP_WIFI_DEVICE] =
    g_param_spec_object ("wifi-device", "", "",
                         PHOSH_TYPE_WIFI_DEVICE,
                         G_PARAM_READWRITE |
                         G_PARAM_CONSTRUCT_ONLY |
                         G_PARAM_STATIC_STRINGS);

  g_object_class_install_properties (object_class, PROP_LAST_PROP, props);

  gtk_widget_class_set_template_from_resource (widget_class,
                                               "/mobi/phosh/ui/wifi-status-page.ui");

  gtk_widget_class_bind_template_child (widget_class, PhoshWifiStatusPage, wifi_scan);
  gtk_widget_class_bind_template_child (widget_class, PhoshWifiStatusPage, wifi_scan_spinner);
  gtk_widget_class_bind_template_child (widget_class, PhoshWifiStatusPage, stack);
  gtk_widget_class_bind_template_child (widget_class, PhoshWifiStatusPage, networks);
  gtk_widget_class_bind_template_child (widget_class, PhoshWifiStatusPage, empty_state);
  gtk_widget_class_bind_template_child (widget_class, PhoshWifiStatusPage, empty_state_btn);

  gtk_widget_class_bind_template_callback (widget_class, on_network_activated);
  gtk_widget_class_bind_template_callback (widget_class, on_placeholder_clicked);
  gtk_widget_class_bind_template_callback (widget_class, on_wifi_scan_clicked);
}


static void
phosh_wifi_status_page_init (PhoshWifiStatusPage *self)
{
  gtk_widget_init_template (GTK_WIDGET (self));
}


GtkWidget *
phosh_wifi_status_page_new (void)
{
  return g_object_new (PHOSH_TYPE_WIFI_STATUS_PAGE, NULL);
}


GtkWidget *
phosh_wifi_status_page_new_for_device (PhoshWifiManager *manager,
                                       PhoshWifiDevice  *device)
{
  g_return_val_if_fail (PHOSH_IS_WIFI_DEVICE (device), NULL);

  return g_object_new (PHOSH_TYPE_WIFI_STATUS_PAGE,
                       "wifi-device", device,
                       "visible", TRUE,
                       NULL);
}
