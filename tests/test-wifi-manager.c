/*
 * Copyright (C) 2026 Omnipha Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "testlib.h"
#include "wifi-manager.h"


static gboolean
on_timeout (gpointer data)
{
  gboolean *done = data;

  *done = TRUE;
  return G_SOURCE_REMOVE;
}


static void
test_wifi_manager_nl80211_fallback (void)
{
  GTestDBus *bus;
  g_autoptr (PhoshWifiManager) wifi = NULL;
  gboolean done = FALSE;
  guint timeout_id;
  const char *icon_name;

  bus = phosh_test_dbus_setup ();
  wifi = phosh_wifi_manager_new ();
  g_assert_true (PHOSH_IS_WIFI_MANAGER (wifi));

  timeout_id = g_timeout_add (250, on_timeout, &done);
  while (!done)
    g_main_context_iteration (NULL, TRUE);

  g_assert_false (done && timeout_id == 0);

  icon_name = phosh_wifi_manager_get_icon_name (wifi);
  g_assert_nonnull (icon_name);

  if (phosh_wifi_manager_get_present (wifi) &&
      phosh_wifi_manager_get_state (wifi) == NM_ACTIVE_CONNECTION_STATE_ACTIVATED) {
    g_assert_true (phosh_wifi_manager_get_enabled (wifi));
    g_assert_true (g_str_has_prefix (icon_name, "network-wireless-"));
    g_assert_cmpstr (icon_name, !=, "network-wireless-disabled-symbolic");
    g_assert_cmpstr (icon_name, !=, "network-wireless-offline-symbolic");
  }

  /* Must be safe no-ops without NetworkManager */
  phosh_wifi_manager_set_enabled (wifi, !phosh_wifi_manager_get_enabled (wifi));
  phosh_wifi_manager_request_scan (wifi);
  phosh_wifi_manager_set_hotspot_master (wifi, TRUE);

  g_clear_object (&wifi);
  phosh_test_dbus_teardown (bus);
}


int
main (int   argc,
      char *argv[])
{
  g_test_init (&argc, &argv, NULL);

  g_test_add_func ("/phosh/wifi-manager/nl80211-fallback",
                   test_wifi_manager_nl80211_fallback);

  return g_test_run ();
}
