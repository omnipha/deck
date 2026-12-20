/*
 * Copyright (C) 2026 Omnipha Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "testlib.h"

#include "battery-info.h"
#include "battery-manager.h"
#include "battery-manager-priv.h"
#include "quick-setting.h"
#include "shell-priv.h"

#include <glib/gstdio.h>


static void
write_attr (const char *dir, const char *attr, const char *value)
{
  g_autofree char *path = g_build_filename (dir, attr, NULL);
  g_autoptr (GError) err = NULL;
  gboolean ok;

  ok = g_file_set_contents (path, value, -1, &err);
  g_assert_no_error (err);
  g_assert_true (ok);
}


static char *
make_supply_dir (const char *root, const char *name)
{
  char *path = g_build_filename (root, name, NULL);

  g_assert_cmpint (g_mkdir_with_parents (path, 0755), ==, 0);
  return path;
}


static void
remove_tree (const char *path)
{
  g_autoptr (GDir) dir = NULL;
  const char *name;

  dir = g_dir_open (path, 0, NULL);
  if (dir) {
    while ((name = g_dir_read_name (dir)) != NULL) {
      g_autofree char *child = g_build_filename (path, name, NULL);

      if (g_file_test (child, G_FILE_TEST_IS_DIR))
        remove_tree (child);
      else
        g_unlink (child);
    }
  }
  g_rmdir (path);
}


static void
setup_pd_charging_tree (const char *root)
{
  g_autofree char *usbc = make_supply_dir (root, "max77705-usbc");
  g_autofree char *charger = make_supply_dir (root, "max77705-charger");
  g_autofree char *wireless = make_supply_dir (root, "wireless");
  g_autofree char *battery = make_supply_dir (root, "max170xx_battery");

  write_attr (usbc, "type", "USB\n");
  write_attr (usbc, "online", "1\n");
  write_attr (usbc, "usb_type", "C [PD]\n");
  write_attr (usbc, "voltage_now", "9000000\n");
  write_attr (usbc, "current_max", "3000000\n");

  /* Charger exposes battery target voltage (4.35 V), not supply voltage */
  write_attr (charger, "type", "USB\n");
  write_attr (charger, "online", "1\n");
  write_attr (charger, "usb_type", "Unknown C [PD]\n");
  write_attr (charger, "voltage_max_design", "4350000\n");

  write_attr (wireless, "type", "Wireless\n");
  write_attr (wireless, "online", "0\n");
  write_attr (wireless, "voltage_now", "0\n");

  write_attr (battery, "type", "Battery\n");
  write_attr (battery, "present", "1\n");
  write_attr (battery, "scope", "System\n");
  write_attr (battery, "status", "Charging\n");
  write_attr (battery, "capacity", "65\n");
  write_attr (battery, "voltage_now", "4150000\n");
  write_attr (battery, "current_now", "3420000\n");
}


static GtkLabel *
get_quick_setting_label (PhoshQuickSetting *qs)
{
  g_autoptr (GList) box_children = NULL;
  g_autoptr (GList) button_box_children = NULL;
  GtkWidget *button_box_wid;

  box_children = gtk_container_get_children (GTK_CONTAINER (qs));
  button_box_wid = gtk_bin_get_child (g_list_nth_data (box_children, 0));
  button_box_children = gtk_container_get_children (GTK_CONTAINER (button_box_wid));

  return GTK_LABEL (g_list_nth_data (button_box_children, 1));
}


static void
test_battery_manager_sysfs_states (void)
{
  GTestDBus *bus;
  g_autoptr (GError) err = NULL;
  g_autofree char *root = NULL;
  g_autofree char *usbc = NULL;
  g_autofree char *charger = NULL;
  g_autofree char *wireless = NULL;
  g_autofree char *battery = NULL;
  g_autofree char *peripheral = NULL;
  g_autoptr (PhoshBatteryManager) mgr = NULL;
  gboolean present = FALSE;
  uint percent = 0;

  bus = phosh_test_dbus_setup ();

  root = g_dir_make_tmp ("phosh-battery-test-XXXXXX", &err);
  g_assert_no_error (err);
  g_assert_nonnull (root);

  setup_pd_charging_tree (root);

  /* Peripheral battery (scope=Device) must be ignored */
  peripheral = make_supply_dir (root, "stylus_battery");
  write_attr (peripheral, "type", "Battery\n");
  write_attr (peripheral, "present", "1\n");
  write_attr (peripheral, "scope", "Device\n");
  write_attr (peripheral, "status", "Discharging\n");
  write_attr (peripheral, "capacity", "12\n");
  write_attr (peripheral, "voltage_now", "1500000\n");
  write_attr (peripheral, "current_now", "-10000\n");

  mgr = phosh_battery_manager_new ();
  phosh_battery_manager_set_power_supply_dir (mgr, root);

  g_object_get (mgr, "present", &present, "percent", &percent, NULL);
  g_assert_true (present);
  g_assert_cmpuint (percent, ==, 65);
  g_assert_true (phosh_battery_manager_get_supply_connected (mgr));
  /* Negotiated PD voltage (9 V), NOT battery voltage (4.15 V) or charger design (4.35 V) */
  g_assert_cmpfloat_with_epsilon (phosh_battery_manager_get_supply_voltage (mgr), 9.0, 1e-6);
  g_assert_true (phosh_battery_manager_get_charging (mgr));
  /* Measured battery V*I (4.15 * 3.42 = 14.193 W), NOT negotiated 9 V * 3 A (27 W) */
  g_assert_cmpfloat_with_epsilon (phosh_battery_manager_get_charging_power (mgr), 14.193, 1e-4);

  /* Negative battery current while status=Charging must not fabricate charging watts */
  battery = g_build_filename (root, "max170xx_battery", NULL);
  write_attr (battery, "current_now", "-250000\n");
  phosh_battery_manager_refresh_power_supply (mgr);
  g_assert_true (phosh_battery_manager_get_supply_connected (mgr));
  g_assert_cmpfloat_with_epsilon (phosh_battery_manager_get_supply_voltage (mgr), 9.0, 1e-6);
  g_assert_true (phosh_battery_manager_get_charging (mgr));
  g_assert_cmpfloat (phosh_battery_manager_get_charging_power (mgr), <, 0.0);

  /* Full state keeps negotiated voltage but drops charging watts */
  write_attr (battery, "status", "Full\n");
  write_attr (battery, "capacity", "98\n");
  write_attr (battery, "current_now", "6250\n");
  phosh_battery_manager_refresh_power_supply (mgr);
  g_assert_true (phosh_battery_manager_get_supply_connected (mgr));
  g_assert_cmpfloat_with_epsilon (phosh_battery_manager_get_supply_voltage (mgr), 9.0, 1e-6);
  g_assert_false (phosh_battery_manager_get_charging (mgr));
  g_assert_cmpfloat (phosh_battery_manager_get_charging_power (mgr), <, 0.0);

  /* Disconnecting supply clears both supply voltage and charging power */
  usbc = g_build_filename (root, "max77705-usbc", NULL);
  charger = g_build_filename (root, "max77705-charger", NULL);
  write_attr (usbc, "online", "0\n");
  write_attr (usbc, "voltage_now", "0\n");
  write_attr (charger, "online", "0\n");
  write_attr (battery, "status", "Discharging\n");
  write_attr (battery, "current_now", "-450000\n");
  phosh_battery_manager_refresh_power_supply (mgr);
  g_assert_false (phosh_battery_manager_get_supply_connected (mgr));
  g_assert_cmpfloat_with_epsilon (phosh_battery_manager_get_supply_voltage (mgr), 0.0, 1e-6);
  g_assert_false (phosh_battery_manager_get_charging (mgr));
  g_assert_cmpfloat (phosh_battery_manager_get_charging_power (mgr), <, 0.0);

  /* Wireless supply when USB-C is offline */
  wireless = g_build_filename (root, "wireless", NULL);
  write_attr (wireless, "online", "1\n");
  write_attr (wireless, "voltage_now", "9000000\n");
  write_attr (battery, "status", "Charging\n");
  write_attr (battery, "voltage_now", "4000000\n");
  write_attr (battery, "current_now", "2000000\n");
  phosh_battery_manager_refresh_power_supply (mgr);
  g_assert_true (phosh_battery_manager_get_supply_connected (mgr));
  g_assert_cmpfloat_with_epsilon (phosh_battery_manager_get_supply_voltage (mgr), 9.0, 1e-6);
  g_assert_true (phosh_battery_manager_get_charging (mgr));
  g_assert_cmpfloat_with_epsilon (phosh_battery_manager_get_charging_power (mgr), 8.0, 1e-4);

  g_clear_object (&mgr);
  remove_tree (root);
  phosh_test_dbus_teardown (bus);
}


static void
test_battery_info_quick_setting_states (void)
{
  GTestDBus *bus;
  g_autoptr (GError) err = NULL;
  g_autofree char *root = NULL;
  g_autofree char *usbc = NULL;
  g_autofree char *charger = NULL;
  g_autofree char *battery = NULL;
  PhoshBatteryManager *mgr;
  PhoshBatteryInfo *qs_info;
  PhoshBatteryInfo *topbar_info;
  PhoshQuickSetting *qs;
  GtkLabel *qs_label;

  bus = phosh_test_dbus_setup ();

  root = g_dir_make_tmp ("phosh-battery-info-test-XXXXXX", &err);
  g_assert_no_error (err);
  setup_pd_charging_tree (root);

  mgr = phosh_shell_get_battery_manager (phosh_shell_get_default ());
  phosh_battery_manager_set_power_supply_dir (mgr, root);

  /* Let idle_init + UPower probe settle without overwriting sysfs battery state */
  for (int i = 0; i < 20 && g_main_context_pending (NULL); i++)
    g_main_context_iteration (NULL, FALSE);

  topbar_info = PHOSH_BATTERY_INFO (phosh_battery_info_new ());
  g_assert_false (phosh_battery_info_get_show_supply_info (topbar_info));

  qs_info = PHOSH_BATTERY_INFO (phosh_battery_info_new ());
  phosh_battery_info_set_show_supply_info (qs_info, TRUE);
  g_assert_true (phosh_battery_info_get_show_supply_info (qs_info));

  qs = PHOSH_QUICK_SETTING (phosh_quick_setting_new (NULL));
  phosh_quick_setting_set_status_icon (qs, PHOSH_STATUS_ICON (qs_info));
  qs_label = get_quick_setting_label (qs);

  /* Connected 9 V PD + Charging: percentage + negotiated voltage + measured watts */
  g_assert_cmpstr (phosh_status_icon_get_info (PHOSH_STATUS_ICON (topbar_info)), ==, "65%");
  g_assert_cmpstr (gtk_label_get_text (qs_label), ==, "65%\n9 V · 14.2 W");

  /* Connected fractional PPS voltage (8.4 V) + Charging */
  usbc = g_build_filename (root, "max77705-usbc", NULL);
  battery = g_build_filename (root, "max170xx_battery", NULL);
  write_attr (usbc, "voltage_now", "8400000\n");
  write_attr (battery, "voltage_now", "4200000\n");
  write_attr (battery, "current_now", "2500000\n");
  phosh_battery_manager_refresh_power_supply (mgr);
  g_assert_cmpstr (gtk_label_get_text (qs_label), ==, "65%\n8.4 V · 10.5 W");

  /* Connected 9 V PD + Full (not charging): percentage + negotiated voltage only */
  write_attr (usbc, "voltage_now", "9000000\n");
  write_attr (battery, "status", "Full\n");
  write_attr (battery, "capacity", "98\n");
  phosh_battery_manager_refresh_power_supply (mgr);
  g_assert_cmpstr (gtk_label_get_text (qs_label), ==, "98% · 9 V");

  /* Disconnected: percentage only, both supply voltage and watts absent */
  charger = g_build_filename (root, "max77705-charger", NULL);
  write_attr (usbc, "online", "0\n");
  write_attr (usbc, "voltage_now", "0\n");
  write_attr (charger, "online", "0\n");
  write_attr (battery, "status", "Discharging\n");
  write_attr (battery, "capacity", "65\n");
  phosh_battery_manager_refresh_power_supply (mgr);
  g_assert_cmpstr (gtk_label_get_text (qs_label), ==, "65%");
  g_assert_cmpstr (phosh_status_icon_get_info (PHOSH_STATUS_ICON (topbar_info)), ==, "65%");

  /* Reconnected 5 V standard USB + Charging */
  write_attr (usbc, "online", "1\n");
  write_attr (usbc, "usb_type", "[C] PD\n");
  write_attr (usbc, "voltage_now", "5000000\n");
  write_attr (battery, "status", "Charging\n");
  write_attr (battery, "voltage_now", "4000000\n");
  write_attr (battery, "current_now", "1500000\n");
  phosh_battery_manager_refresh_power_supply (mgr);
  g_assert_cmpstr (gtk_label_get_text (qs_label), ==, "65%\n5 V · 6.0 W");

  gtk_widget_destroy (GTK_WIDGET (qs));
  gtk_widget_destroy (GTK_WIDGET (topbar_info));
  phosh_battery_manager_set_power_supply_dir (mgr, NULL);
  remove_tree (root);
  phosh_test_dbus_teardown (bus);
}


static void
test_battery_manager_upower_pending_charge (void)
{
  GTestDBus *bus;
  g_autoptr (GError) err = NULL;
  g_autofree char *root = NULL;
  g_autofree char *charger = NULL;
  g_autofree char *battery = NULL;
  g_autoptr (PhoshBatteryManager) mgr = NULL;
  g_autofree char *icon_name = NULL;
  uint percent = 0;

  bus = phosh_test_dbus_setup ();

  root = g_dir_make_tmp ("phosh-battery-pending-test-XXXXXX", &err);
  g_assert_no_error (err);
  g_assert_nonnull (root);

  charger = make_supply_dir (root, "pm8150b-charger");
  write_attr (charger, "type", "USB\n");
  write_attr (charger, "online", "1\n");
  write_attr (charger, "usb_type", "[SDP] DCP CDP C PD\n");
  write_attr (charger, "voltage_now", "5000000\n");

  battery = make_supply_dir (root, "bq28z610-0");
  write_attr (battery, "type", "Battery\n");
  write_attr (battery, "present", "1\n");
  write_attr (battery, "scope", "System\n");
  write_attr (battery, "status", "Not charging\n");
  write_attr (battery, "capacity", "100\n");
  write_attr (battery, "voltage_now", "8551000\n");
  write_attr (battery, "current_now", "0\n");

  mgr = phosh_battery_manager_new ();
  phosh_battery_manager_set_power_supply_dir (mgr, root);

  /* PENDING_CHARGE at 100% with supply connected -> charged icon, idle charging state */
  phosh_battery_manager_update_upower_state (mgr, UP_DEVICE_STATE_PENDING_CHARGE, 100.0);
  g_object_get (mgr, "icon-name", &icon_name, "percent", &percent, NULL);
  g_assert_cmpstr (icon_name, ==, "battery-level-100-charged-symbolic");
  g_assert_cmpuint (percent, ==, 100);
  g_assert_true (phosh_battery_manager_get_supply_connected (mgr));
  g_assert_false (phosh_battery_manager_get_charging (mgr));
  g_assert_cmpfloat (phosh_battery_manager_get_charging_power (mgr), <, 0.0);
  g_clear_pointer (&icon_name, g_free);

  /* PENDING_CHARGE at 100% during a CV top-off pulse preserves sysfs charging telemetry */
  write_attr (battery, "status", "Charging\n");
  write_attr (battery, "current_now", "120000\n");
  phosh_battery_manager_refresh_power_supply (mgr);
  g_object_get (mgr, "icon-name", &icon_name, NULL);
  g_assert_cmpstr (icon_name, ==, "battery-level-100-charged-symbolic");
  g_assert_true (phosh_battery_manager_get_charging (mgr));
  g_assert_cmpfloat_with_epsilon (phosh_battery_manager_get_charging_power (mgr),
                                  8.551 * 0.12,
                                  1e-4);
  g_clear_pointer (&icon_name, g_free);

  /* PENDING_CHARGE below 100% with supply connected -> charging icon and charging state */
  write_attr (battery, "status", "Not charging\n");
  write_attr (battery, "capacity", "65\n");
  write_attr (battery, "current_now", "0\n");
  phosh_battery_manager_update_upower_state (mgr, UP_DEVICE_STATE_PENDING_CHARGE, 65.0);
  g_object_get (mgr, "icon-name", &icon_name, "percent", &percent, NULL);
  g_assert_cmpstr (icon_name, ==, "battery-level-60-charging-symbolic");
  g_assert_cmpuint (percent, ==, 65);
  g_assert_true (phosh_battery_manager_get_charging (mgr));
  g_clear_pointer (&icon_name, g_free);

  /* PENDING_CHARGE at 99% still shows charging presentation */
  phosh_battery_manager_update_upower_state (mgr, UP_DEVICE_STATE_PENDING_CHARGE, 99.0);
  g_object_get (mgr, "icon-name", &icon_name, "percent", &percent, NULL);
  g_assert_cmpstr (icon_name, ==, "battery-level-90-charging-symbolic");
  g_assert_cmpuint (percent, ==, 99);
  g_assert_true (phosh_battery_manager_get_charging (mgr));
  g_clear_pointer (&icon_name, g_free);

  /* Disconnecting supply while UPower stays PENDING_CHARGE falls back to plain icon */
  write_attr (charger, "online", "0\n");
  write_attr (charger, "voltage_now", "0\n");
  phosh_battery_manager_update_upower_state (mgr, UP_DEVICE_STATE_PENDING_CHARGE, 65.0);
  g_object_get (mgr, "icon-name", &icon_name, NULL);
  g_assert_cmpstr (icon_name, ==, "battery-level-60-symbolic");
  g_assert_false (phosh_battery_manager_get_supply_connected (mgr));
  g_assert_false (phosh_battery_manager_get_charging (mgr));
  g_clear_pointer (&icon_name, g_free);

  phosh_battery_manager_update_upower_state (mgr, UP_DEVICE_STATE_PENDING_CHARGE, 100.0);
  g_object_get (mgr, "icon-name", &icon_name, NULL);
  g_assert_cmpstr (icon_name, ==, "battery-level-100-symbolic");
  g_assert_false (phosh_battery_manager_get_charging (mgr));
  g_clear_pointer (&icon_name, g_free);

  /* Reconnecting supply updates PENDING_CHARGE icon via refresh_power_supply alone */
  write_attr (charger, "online", "1\n");
  write_attr (charger, "voltage_now", "5000000\n");
  phosh_battery_manager_update_upower_state (mgr, UP_DEVICE_STATE_PENDING_CHARGE, 65.0);
  write_attr (charger, "online", "0\n");
  phosh_battery_manager_refresh_power_supply (mgr);
  g_object_get (mgr, "icon-name", &icon_name, NULL);
  g_assert_cmpstr (icon_name, ==, "battery-level-60-symbolic");
  g_assert_false (phosh_battery_manager_get_charging (mgr));
  g_clear_pointer (&icon_name, g_free);

  write_attr (charger, "online", "1\n");
  phosh_battery_manager_refresh_power_supply (mgr);
  g_object_get (mgr, "icon-name", &icon_name, NULL);
  g_assert_cmpstr (icon_name, ==, "battery-level-60-charging-symbolic");
  g_assert_true (phosh_battery_manager_get_charging (mgr));
  g_clear_pointer (&icon_name, g_free);

  /* DISCHARGING stays unchanged even with supply online or sysfs Charging */
  write_attr (battery, "status", "Charging\n");
  phosh_battery_manager_update_upower_state (mgr, UP_DEVICE_STATE_DISCHARGING, 65.0);
  g_object_get (mgr, "icon-name", &icon_name, NULL);
  g_assert_cmpstr (icon_name, ==, "battery-level-60-symbolic");
  g_assert_false (phosh_battery_manager_get_charging (mgr));
  g_clear_pointer (&icon_name, g_free);

  write_attr (charger, "online", "0\n");
  write_attr (battery, "status", "Discharging\n");
  phosh_battery_manager_update_upower_state (mgr, UP_DEVICE_STATE_DISCHARGING, 65.0);
  g_object_get (mgr, "icon-name", &icon_name, NULL);
  g_assert_cmpstr (icon_name, ==, "battery-level-60-symbolic");
  g_assert_false (phosh_battery_manager_get_charging (mgr));
  g_clear_pointer (&icon_name, g_free);

  /* Plain FULLY_CHARGED stays unchanged */
  write_attr (charger, "online", "1\n");
  write_attr (battery, "status", "Charging\n");
  phosh_battery_manager_update_upower_state (mgr, UP_DEVICE_STATE_FULLY_CHARGED, 98.0);
  g_object_get (mgr, "icon-name", &icon_name, NULL);
  g_assert_cmpstr (icon_name, ==, "battery-level-100-charged-symbolic");
  g_assert_false (phosh_battery_manager_get_charging (mgr));
  g_clear_pointer (&icon_name, g_free);

  /* Plain CHARGING stays unchanged */
  phosh_battery_manager_update_upower_state (mgr, UP_DEVICE_STATE_CHARGING, 65.0);
  g_object_get (mgr, "icon-name", &icon_name, NULL);
  g_assert_cmpstr (icon_name, ==, "battery-level-60-charging-symbolic");
  g_assert_true (phosh_battery_manager_get_charging (mgr));

  g_clear_object (&mgr);
  remove_tree (root);
  phosh_test_dbus_teardown (bus);
}


static void
test_quick_settings_ui_enables_supply_info (void)
{
  g_autoptr (GBytes) bytes = NULL;
  g_autoptr (GError) err = NULL;
  const char *xml;

  bytes = g_resources_lookup_data ("/mobi/phosh/ui/quick-settings.ui",
                                   G_RESOURCE_LOOKUP_FLAGS_NONE,
                                   &err);
  g_assert_no_error (err);
  xml = g_bytes_get_data (bytes, NULL);
  g_assert_nonnull (xml);

  g_assert_nonnull (strstr (xml, "id=\"batteryinfo\""));
  g_assert_nonnull (strstr (xml, "<property name=\"show-supply-info\">1</property>"));
  g_assert_nonnull (strstr (xml, "on_battery_clicked"));
}


int
main (int   argc,
      char *argv[])
{
  gtk_test_init (&argc, &argv, NULL);

  g_test_add_func ("/phosh/battery-manager/sysfs-states",
                   test_battery_manager_sysfs_states);
  g_test_add_func ("/phosh/battery-manager/upower-pending-charge",
                   test_battery_manager_upower_pending_charge);
  g_test_add_func ("/phosh/battery-info/quick-setting-states",
                   test_battery_info_quick_setting_states);
  g_test_add_func ("/phosh/battery-info/quick-settings-ui-enables-supply-info",
                   test_quick_settings_ui_enables_supply_info);

  return g_test_run ();
}
