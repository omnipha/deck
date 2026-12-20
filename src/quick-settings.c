/*
 * Copyright (C) 2024 Tether Operations Limited
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Author: Arun Mani J <arun.mani@tether.to>
 */

#define G_LOG_DOMAIN "phosh-quick-settings"

#include "phosh-config.h"

#include "quick-settings.h"

#include "bt-status-page.h"
#include "feedback-status-page.h"
#include "plugin-loader.h"
#include "quick-setting.h"
#include "quick-settings-box.h"
#include "shell-priv.h"
#include "wifi-info.h"
#include "wifi-status-page.h"
#include "wwan/wwan-manager.h"

#define CUSTOM_QUICK_SETTINGS_SCHEMA "mobi.phosh.shell.plugins"
#define CUSTOM_QUICK_SETTINGS_KEY "quick-settings"

/**
 * PhoshQuickSettings:
 *
 * A widget to display quick-settings using PhoshQuickSettingsBox.
 *
 * `PhoshQuickSettings` holds the default quick-settings and those loaded as plugins. It manages
 * their interaction with user by launching appropriate actions.
 *
 * For example, tapping a Wi-Fi quick-setting would toggle its off/on state. Long pressing a
 * rotation quick-setting would change the rotation configuration.
 */

struct _PhoshQuickSettings {
  GtkBin parent;

  PhoshQuickSettingsBox *box;

  GSettings *plugin_settings;
  PhoshPluginLoader *plugin_loader;
  GPtrArray *custom_quick_settings;

  PhoshWifiManager *wifi_manager;
  GHashTable *extra_wifi_settings; /* PhoshWifiDevice* -> PhoshQuickSetting* */
};

G_DEFINE_TYPE (PhoshQuickSettings, phosh_quick_settings, GTK_TYPE_BIN);


static void
on_wwan_clicked (PhoshQuickSettings *self, PhoshQuickSetting *child)
{
  PhoshShell *shell = phosh_shell_get_default ();
  PhoshWWan *wwan;
  gboolean enabled;

  wwan = phosh_shell_get_wwan (shell);
  g_return_if_fail (PHOSH_IS_WWAN (wwan));

  if (!phosh_wwan_is_present (wwan)) {
    g_message ("WWAN quick-setting clicked (%s): no modem present, ignoring",
               G_OBJECT_TYPE_NAME (child));
    return;
  }

  if (phosh_wwan_has_sim (wwan))
    enabled = phosh_wwan_is_enabled (wwan);
  else
    enabled = phosh_wwan_manager_get_enabled (PHOSH_WWAN_MANAGER (wwan));

  g_message ("WWAN quick-setting clicked (%s): toggling WwanEnabled %s -> %s",
             G_OBJECT_TYPE_NAME (child),
             enabled ? "true" : "false",
             !enabled ? "true" : "false");
  phosh_wwan_set_enabled (wwan, !enabled);
}


static void
on_wifi_clicked (PhoshQuickSettings *self, PhoshQuickSetting *child)
{
  PhoshShell *shell = phosh_shell_get_default ();
  PhoshWifiManager *manager;
  GListStore *devices;
  gboolean enabled;

  manager = phosh_shell_get_wifi_manager (shell);
  g_return_if_fail (PHOSH_IS_WIFI_MANAGER (manager));

  devices = phosh_wifi_manager_get_devices (manager);
  if (devices && g_list_model_get_n_items (G_LIST_MODEL (devices)) > 1) {
    PhoshWifiDevice *primary = phosh_wifi_manager_get_primary_device (manager);

    if (primary) {
      enabled = phosh_wifi_device_get_enabled (primary);
      g_message ("Wi-Fi quick-setting clicked (%s): toggling %s %s -> %s",
                 G_OBJECT_TYPE_NAME (child),
                 phosh_wifi_device_get_iface (primary),
                 enabled ? "on" : "off",
                 !enabled ? "on" : "off");
      phosh_wifi_device_set_enabled (primary, !enabled);
      return;
    }
  }

  enabled = phosh_wifi_manager_get_enabled (manager);
  g_message ("Wi-Fi quick-setting clicked (%s): toggling WirelessEnabled %s -> %s",
             G_OBJECT_TYPE_NAME (child),
             enabled ? "true" : "false",
             !enabled ? "true" : "false");
  phosh_wifi_manager_set_enabled (manager, !enabled);
}


static void
on_extra_wifi_clicked (PhoshQuickSettings *self, PhoshQuickSetting *child)
{
  PhoshWifiDevice *dev = g_object_get_data (G_OBJECT (child), "phosh-wifi-device");
  gboolean enabled;

  g_return_if_fail (PHOSH_IS_WIFI_DEVICE (dev));

  enabled = phosh_wifi_device_get_enabled (dev);
  g_message ("Wi-Fi quick-setting clicked (%s): toggling %s %s -> %s",
             G_OBJECT_TYPE_NAME (child),
             phosh_wifi_device_get_iface (dev),
             enabled ? "on" : "off",
             !enabled ? "on" : "off");
  phosh_wifi_device_set_enabled (dev, !enabled);
}


static void
sync_extra_wifi_settings (PhoshQuickSettings *self)
{
  GListModel *devices;
  g_autoptr (PhoshWifiDevice) primary = NULL;
  guint n_devs;
  GHashTableIter iter;
  gpointer key, val;
  g_autoptr (GPtrArray) to_remove = g_ptr_array_new ();

  if (!self->wifi_manager || !self->extra_wifi_settings)
    return;

  devices = G_LIST_MODEL (phosh_wifi_manager_get_devices (self->wifi_manager));
  if (!devices)
    return;

  n_devs = g_list_model_get_n_items (devices);
  primary = n_devs > 0 ? g_list_model_get_item (devices, 0) : NULL;

  /* Mark tiles whose device disappeared or got promoted to primary (index 0) */
  g_hash_table_iter_init (&iter, self->extra_wifi_settings);
  while (g_hash_table_iter_next (&iter, &key, &val)) {
    PhoshWifiDevice *wdev = PHOSH_WIFI_DEVICE (key);
    gboolean keep = FALSE;

    if (wdev != primary) {
      for (guint i = 1; i < n_devs; i++) {
        g_autoptr (PhoshWifiDevice) cur = g_list_model_get_item (devices, i);

        if (cur == wdev) {
          keep = TRUE;
          break;
        }
      }
    }

    if (!keep)
      g_ptr_array_add (to_remove, g_object_ref (wdev));
  }

  for (guint i = 0; i < to_remove->len; i++) {
    PhoshWifiDevice *wdev = g_ptr_array_index (to_remove, i);
    PhoshQuickSetting *qs = g_hash_table_lookup (self->extra_wifi_settings, wdev);

    if (qs) {
      g_signal_handlers_disconnect_by_data (qs, self);
      phosh_quick_settings_box_remove (self->box, qs);
    }
    g_hash_table_remove (self->extra_wifi_settings, wdev);
    g_object_unref (wdev);
  }

  /* Add tiles for every non-primary Wi-Fi device */
  for (guint i = 1; i < n_devs; i++) {
    g_autoptr (PhoshWifiDevice) wdev = g_list_model_get_item (devices, i);
    GtkWidget *icon;
    GtkWidget *page;
    GtkWidget *qs;

    if (g_hash_table_contains (self->extra_wifi_settings, wdev))
      continue;

    icon = phosh_wifi_info_new_for_device (self->wifi_manager, wdev);
    page = phosh_wifi_status_page_new_for_device (self->wifi_manager, wdev);
    qs = phosh_quick_setting_new (PHOSH_STATUS_PAGE (page));
    gtk_widget_set_visible (qs, TRUE);
    phosh_quick_setting_set_status_icon (PHOSH_QUICK_SETTING (qs), PHOSH_STATUS_ICON (icon));
    g_object_bind_property (icon, "present", qs, "sensitive", G_BINDING_SYNC_CREATE);
    phosh_quick_setting_set_long_press_action_name (PHOSH_QUICK_SETTING (qs),
                                                    "panel.launch-panel");
    phosh_quick_setting_set_long_press_action_target (PHOSH_QUICK_SETTING (qs),
                                                      "(\"wifi\", @av [])");
    g_object_set_data_full (G_OBJECT (qs), "phosh-wifi-device",
                            g_object_ref (wdev), g_object_unref);
    g_signal_connect_swapped (qs, "clicked", G_CALLBACK (on_extra_wifi_clicked), self);

    phosh_quick_settings_box_add (self->box, PHOSH_QUICK_SETTING (qs));
    g_hash_table_insert (self->extra_wifi_settings,
                         g_object_ref (wdev),
                         PHOSH_QUICK_SETTING (qs));
  }
}


static void
on_bt_clicked (PhoshQuickSettings *self, PhoshQuickSetting *child)
{
  PhoshShell *shell = phosh_shell_get_default ();
  PhoshBtManager *manager;
  gboolean enabled;

  manager = phosh_shell_get_bt_manager (shell);
  g_return_if_fail (PHOSH_IS_BT_MANAGER (manager));

  enabled = phosh_bt_manager_get_enabled (manager);
  phosh_bt_manager_set_enabled (manager, !enabled);
}


static void
on_battery_clicked (PhoshQuickSettings *self, PhoshQuickSetting *child)
{
  GActionGroup *group;

  group = gtk_widget_get_action_group (GTK_WIDGET (self), "settings");
  g_return_if_fail (group);
  g_action_group_activate_action (group,
                                  "launch-panel",
                                  g_variant_new ("(s@av)", "power", g_variant_new ("av", NULL)));
}


static void
on_rotate_clicked (PhoshQuickSettings *self, PhoshQuickSetting *child)
{
  PhoshShell *shell = phosh_shell_get_default ();
  PhoshRotationManager *rotation_manager;
  PhoshRotationManagerMode mode;
  PhoshMonitorTransform transform;
  gboolean locked;

  rotation_manager = phosh_shell_get_rotation_manager (shell);
  g_return_if_fail (rotation_manager);
  mode = phosh_rotation_manager_get_mode (rotation_manager);

  switch (mode) {
  case PHOSH_ROTATION_MANAGER_MODE_OFF:
    transform = phosh_rotation_manager_get_transform (rotation_manager) ?
      PHOSH_MONITOR_TRANSFORM_NORMAL : PHOSH_MONITOR_TRANSFORM_270;
    phosh_rotation_manager_set_transform (rotation_manager, transform);
    break;
  case PHOSH_ROTATION_MANAGER_MODE_SENSOR:
    locked = phosh_rotation_manager_get_orientation_locked (rotation_manager);
    phosh_rotation_manager_set_orientation_locked (rotation_manager, !locked);
    break;
  default:
    g_assert_not_reached ();
  }
}


static void
on_rotate_long_pressed (PhoshQuickSettings *self, PhoshQuickSetting *child)
{
  PhoshShell *shell = phosh_shell_get_default ();
  PhoshRotationManager *rotation_manager;
  PhoshRotationManagerMode mode;

  rotation_manager = phosh_shell_get_rotation_manager (shell);
  g_return_if_fail (rotation_manager);

  mode = phosh_rotation_manager_get_mode (rotation_manager);
  switch (mode) {
  case PHOSH_ROTATION_MANAGER_MODE_OFF:
    mode = PHOSH_ROTATION_MANAGER_MODE_SENSOR;
    break;
  case PHOSH_ROTATION_MANAGER_MODE_SENSOR:
    mode = PHOSH_ROTATION_MANAGER_MODE_OFF;
    break;
  default:
    g_assert_not_reached ();
  }
  g_debug ("Changing rotation mode to %d", mode);
  phosh_rotation_manager_set_mode (rotation_manager, mode);
}


static void
on_feedback_clicked (PhoshQuickSettings *self, PhoshQuickSetting *child)
{
  PhoshShell *shell = phosh_shell_get_default ();
  PhoshFeedbackManager *manager;

  manager = phosh_shell_get_feedback_manager (shell);
  g_return_if_fail (PHOSH_IS_FEEDBACK_MANAGER (manager));

  phosh_feedback_manager_toggle (manager);
}


static void
on_torch_clicked (PhoshQuickSettings *self, PhoshQuickSetting *child)
{
  PhoshShell *shell = phosh_shell_get_default ();
  PhoshTorchManager *manager;

  manager = phosh_shell_get_torch_manager (shell);
  g_return_if_fail (PHOSH_IS_TORCH_MANAGER (manager));

  phosh_torch_manager_toggle (manager);
}


static void
on_docked_clicked (PhoshQuickSettings *self, PhoshQuickSetting *child)
{
  PhoshShell *shell = phosh_shell_get_default ();
  PhoshDockedManager *manager;
  gboolean enabled;

  manager = phosh_shell_get_docked_manager (shell);
  g_return_if_fail (PHOSH_IS_DOCKED_MANAGER (manager));

  enabled = phosh_docked_manager_get_enabled (manager);
  phosh_docked_manager_set_enabled (manager, !enabled);
}


static void
on_vpn_clicked (PhoshQuickSettings *self, PhoshQuickSetting *child)
{
  PhoshShell *shell = phosh_shell_get_default ();
  PhoshVpnManager *vpn_manager;

  vpn_manager = phosh_shell_get_vpn_manager (shell);
  g_return_if_fail (PHOSH_IS_VPN_MANAGER (vpn_manager));

  phosh_vpn_manager_toggle_last_connection (vpn_manager);
}


static void
unload_custom_quick_setting (GtkWidget *quick_setting)
{
  PhoshQuickSettingsBox *box = PHOSH_QUICK_SETTINGS_BOX (gtk_widget_get_parent (quick_setting));
  phosh_quick_settings_box_remove (box, PHOSH_QUICK_SETTING (quick_setting));
}


static void
load_custom_quick_settings (PhoshQuickSettings *self, GSettings *settings, char *key)
{
  g_auto (GStrv) plugins = NULL;
  GtkWidget *widget;

  g_ptr_array_remove_range (self->custom_quick_settings, 0, self->custom_quick_settings->len);
  plugins = g_settings_get_strv (self->plugin_settings, CUSTOM_QUICK_SETTINGS_KEY);

  if (plugins == NULL)
    return;

  for (int i = 0; plugins[i]; i++) {
    g_debug ("Loading custom quick setting: %s", plugins[i]);
    widget = phosh_plugin_loader_load_plugin (self->plugin_loader, plugins[i]);

    if (widget == NULL) {
      g_warning ("Custom quick setting '%s' not found", plugins[i]);
    } else {
      phosh_quick_settings_box_add (self->box, PHOSH_QUICK_SETTING (widget));
      g_ptr_array_add (self->custom_quick_settings, widget);
    }
  }
}


static void
phosh_quick_settings_dispose (GObject *object)
{
  PhoshQuickSettings *self = PHOSH_QUICK_SETTINGS (object);

  if (self->wifi_manager) {
    GListStore *devs = phosh_wifi_manager_get_devices (self->wifi_manager);

    if (devs)
      g_signal_handlers_disconnect_by_data (devs, self);
    g_clear_object (&self->wifi_manager);
  }
  g_clear_pointer (&self->extra_wifi_settings, g_hash_table_destroy);

  g_clear_object (&self->plugin_settings);
  g_clear_object (&self->plugin_loader);
  if (self->custom_quick_settings) {
    g_ptr_array_free (self->custom_quick_settings, TRUE);
    self->custom_quick_settings = NULL;
  }

  G_OBJECT_CLASS (phosh_quick_settings_parent_class)->dispose (object);
}


static void
phosh_quick_settings_class_init (PhoshQuickSettingsClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

  object_class->dispose = phosh_quick_settings_dispose;

  g_type_ensure (PHOSH_TYPE_QUICK_SETTINGS_BOX);
  g_type_ensure (PHOSH_TYPE_QUICK_SETTING);

  g_type_ensure (PHOSH_TYPE_BT_STATUS_PAGE);
  g_type_ensure (PHOSH_TYPE_FEEDBACK_STATUS_PAGE);
  g_type_ensure (PHOSH_TYPE_WIFI_STATUS_PAGE);

  gtk_widget_class_set_template_from_resource (widget_class,
                                               "/mobi/phosh/ui/quick-settings.ui");

  gtk_widget_class_bind_template_child (widget_class, PhoshQuickSettings, box);

  gtk_widget_class_bind_template_callback (widget_class, on_wwan_clicked);
  gtk_widget_class_bind_template_callback (widget_class, on_wifi_clicked);
  gtk_widget_class_bind_template_callback (widget_class, on_bt_clicked);
  gtk_widget_class_bind_template_callback (widget_class, on_battery_clicked);
  gtk_widget_class_bind_template_callback (widget_class, on_rotate_clicked);
  gtk_widget_class_bind_template_callback (widget_class, on_rotate_long_pressed);
  gtk_widget_class_bind_template_callback (widget_class, on_feedback_clicked);
  gtk_widget_class_bind_template_callback (widget_class, on_torch_clicked);
  gtk_widget_class_bind_template_callback (widget_class, on_docked_clicked);
  gtk_widget_class_bind_template_callback (widget_class, on_vpn_clicked);
}


static void
phosh_quick_settings_init (PhoshQuickSettings *self)
{
  const char *plugin_dirs[] = { PHOSH_PLUGINS_DIR, NULL};

  gtk_widget_init_template (GTK_WIDGET (self));

  g_object_bind_property (phosh_shell_get_default (), "locked",
                          self->box, "can-show-status",
                          G_BINDING_SYNC_CREATE | G_BINDING_INVERT_BOOLEAN);

  self->plugin_settings = g_settings_new (CUSTOM_QUICK_SETTINGS_SCHEMA);
  self->plugin_loader = phosh_plugin_loader_new ((GStrv) plugin_dirs,
                                                 PHOSH_EXTENSION_POINT_QUICK_SETTING_WIDGET);
  self->custom_quick_settings = g_ptr_array_new_with_free_func ((GDestroyNotify) unload_custom_quick_setting);

  g_signal_connect_object (self->plugin_settings, "changed::" CUSTOM_QUICK_SETTINGS_KEY,
                           G_CALLBACK (load_custom_quick_settings), self, G_CONNECT_SWAPPED);

  load_custom_quick_settings (self, NULL, NULL);

  self->extra_wifi_settings = g_hash_table_new_full (g_direct_hash, g_direct_equal,
                                                     g_object_unref, NULL);
  self->wifi_manager = g_object_ref (phosh_shell_get_wifi_manager (phosh_shell_get_default ()));
  if (self->wifi_manager && phosh_wifi_manager_get_devices (self->wifi_manager)) {
    g_signal_connect_object (phosh_wifi_manager_get_devices (self->wifi_manager),
                             "items-changed",
                             G_CALLBACK (sync_extra_wifi_settings),
                             self,
                             G_CONNECT_SWAPPED);
    sync_extra_wifi_settings (self);
  }
}


GtkWidget *
phosh_quick_settings_new (void)
{
  return g_object_new (PHOSH_TYPE_QUICK_SETTINGS, NULL);
}


void
phosh_quick_settings_hide_status (PhoshQuickSettings *self)
{
  g_return_if_fail (PHOSH_QUICK_SETTINGS (self));

  phosh_quick_settings_box_hide_status (self->box);
}
