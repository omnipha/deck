/*
 * Copyright (C) 2021 Purism SPC
 *               2025 The Phosh Developers
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Author: Guido Günther <agx@sigxcpu.org>
 */

#include "util.h"

#define phosh_test_assert_cmp_markup(in, esc, cmp)                        \
  do {                                                        \
    g_autofree char *escaped = phosh_util_escape_markup (in, esc);   \
    g_assert_cmpstr (escaped, ==, cmp);                              \
  } while (0);

static void
test_phosh_util_escape_markup (void)
{
  /* correct markup */
  phosh_test_assert_cmp_markup ("&amp;&amp;", TRUE, "&amp;&amp;");
  phosh_test_assert_cmp_markup ("&quot;&quot;", TRUE, "&quot;&quot;");
  phosh_test_assert_cmp_markup ("&apos;&apos;", TRUE, "&apos;&apos;");
  phosh_test_assert_cmp_markup ("&lt;&lt;", TRUE, "&lt;&lt;");
  phosh_test_assert_cmp_markup ("&gt;&gt;", TRUE, "&gt;&gt;");
  phosh_test_assert_cmp_markup ("<b>bold</b>", TRUE, "<b>bold</b>");
  phosh_test_assert_cmp_markup ("<i>italic</i>", TRUE, "<i>italic</i>");
  phosh_test_assert_cmp_markup ("<u>underline</u>", TRUE, "<u>underline</u>");
  phosh_test_assert_cmp_markup ("<u>&amp;</u>", TRUE, "<u>&amp;</u>");

  /* unknown tags and entities */
  phosh_test_assert_cmp_markup ("&foo;&foo;", TRUE, "&amp;foo;&amp;foo;");
  phosh_test_assert_cmp_markup ("<p>para</p>", TRUE, "&lt;p>para&lt;/p>");
  /* Make sure we match the full tag */
  phosh_test_assert_cmp_markup ("<pp>para</pp>", TRUE, "&lt;pp>para&lt;/pp>");
  phosh_test_assert_cmp_markup ("&lt;", FALSE, "&amp;lt;");

  /* broken markups */
  /* unbalanced markup */
  phosh_test_assert_cmp_markup ("<p>para</i>", TRUE, "&lt;p&gt;para&lt;/i&gt;");
  phosh_test_assert_cmp_markup ("<p>para</pp>", TRUE, "&lt;p>para&lt;/pp>");
}


static void
test_phosh_util_data_uri_to_pixbuf (void)
{
  /* smallest valid png. see https://evanhahn.com/worlds-smallest-png/ */
  const char *valid_uri = "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABAQAAAAA3bvkkAAAAC"
    "klEQVR4AWNgAAAAAgABc3UBGAAAAABJRU5ErkJggg==";
  const char *not_a_png = "data:image/png;base64,aGkgdGhlcmUh";
  GdkPixbuf* pixbuf = NULL;
  g_autoptr (GError) error = NULL;

  pixbuf = phosh_util_data_uri_to_pixbuf (valid_uri, &error);
  g_assert_no_error (error);
  g_assert_nonnull (pixbuf);
  g_assert_finalize_object (pixbuf);

  pixbuf = phosh_util_data_uri_to_pixbuf (not_a_png, &error);
  g_assert_null (pixbuf);
  g_assert_error (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_UNKNOWN_TYPE);

  g_clear_error (&error);
  pixbuf = phosh_util_data_uri_to_pixbuf ("not-an_uri", &error);
  g_assert_null (pixbuf);
  g_assert_error (error, G_IO_ERROR, G_IO_ERROR_FAILED);
}


static void
test_phosh_util_calculate_supported_mode_scales_integer (void)
{
  int num;
  g_autofree float *scales = NULL;

  /* Phone mode (e.g. PinePhone or Librem 5 */
  scales = phosh_util_calculate_supported_mode_scales (720,
                                                       1440,
                                                       &num,
                                                       FALSE);
  g_assert_cmpint (num, ==, 2);
  g_assert_true (G_APPROX_VALUE (scales[0], 1.0, FLT_EPSILON));
  g_assert_true (G_APPROX_VALUE (scales[1], 2.0, FLT_EPSILON));

  g_clear_pointer (&scales, g_free);
  scales = phosh_util_calculate_supported_mode_scales (3840,
                                                       2160,
                                                       &num, FALSE);
  g_assert_cmpint (num, ==, 4);
  g_assert_true (G_APPROX_VALUE (scales[0], 1.0, FLT_EPSILON));
  g_assert_true (G_APPROX_VALUE (scales[1], 2.0, FLT_EPSILON));
  g_assert_true (G_APPROX_VALUE (scales[2], 3.0, FLT_EPSILON));
  g_assert_true (G_APPROX_VALUE (scales[3], 4.0, FLT_EPSILON));
}


static void
test_phosh_util_calculate_supported_mode_scales_fractional (void)
{
  int num;
  g_autofree float *scales = NULL;

  /* 4K Mode */
  scales = phosh_util_calculate_supported_mode_scales (720,
                                                       1440,
                                                       &num,
                                                       TRUE);
  g_assert_cmpint (num, ==, 5);

  g_assert_true (G_APPROX_VALUE (scales[0], 1.0, FLT_EPSILON));
  g_assert_true (G_APPROX_VALUE (scales[1], 1.25, FLT_EPSILON));
  g_assert_true (G_APPROX_VALUE (scales[2], 1.5, FLT_EPSILON));
  g_assert_cmpfloat (scales[3], >=, 1.75);
  g_assert_cmpfloat (scales[3], <=, 1.76);
  g_assert_true (G_APPROX_VALUE (scales[4], 2.0, FLT_EPSILON));

  g_clear_pointer (&scales, g_free);
  scales = phosh_util_calculate_supported_mode_scales (3840,
                                                       2160,
                                                       &num,
                                                       TRUE);
  g_assert_cmpint (num, ==, 13);
  g_assert_true (G_APPROX_VALUE (scales[0], 1.0, FLT_EPSILON));
  g_assert_true (G_APPROX_VALUE (scales[1], 1.25, FLT_EPSILON));
  /* ... */
  g_assert_true (G_APPROX_VALUE (scales[11], 3.75, FLT_EPSILON));
  g_assert_true (G_APPROX_VALUE (scales[12], 4.0, FLT_EPSILON));

  /* Portrait panel where height is not divisible by 3 (e.g. 1440x3040) */
  g_clear_pointer (&scales, g_free);
  scales = phosh_util_calculate_supported_mode_scales (1440,
                                                       3040,
                                                       &num,
                                                       TRUE);
  g_assert_cmpint (num, ==, 13);
  g_assert_true (G_APPROX_VALUE (scales[0], 1.0, FLT_EPSILON));
  g_assert_true (G_APPROX_VALUE (scales[4], 2.0, FLT_EPSILON));
  g_assert_true (G_APPROX_VALUE (scales[8], 3.0, FLT_EPSILON));
  g_assert_true (G_APPROX_VALUE (scales[12], 4.0, FLT_EPSILON));
}


static void
test_phosh_util_settings_panel_ui_actions (void)
{
  const struct {
    const char *resource;
    const char *panel;
    const char *prop_prefix;
  } cases[] = {
    { "/mobi/phosh/ui/audio-settings.ui", "sound", "action" },
    { "/mobi/phosh/ui/brightness-settings.ui", "power", "action" },
    { "/mobi/phosh/ui/wifi-status-page.ui", "wifi", "action" },
    { "/mobi/phosh/ui/bt-status-page.ui", "bluetooth", "action" },
    { "/mobi/phosh/ui/quick-settings.ui", "wwan", "long-press-action" },
    { "/mobi/phosh/ui/quick-settings.ui", "wifi", "long-press-action" },
    { "/mobi/phosh/ui/quick-settings.ui", "bluetooth", "long-press-action" },
    { "/mobi/phosh/ui/quick-settings.ui", "power", "long-press-action" },
    { "/mobi/phosh/ui/quick-settings.ui", "display", "long-press-action" },
    { "/mobi/phosh/ui/quick-settings.ui", "network", "long-press-action" },
  };

  for (gsize i = 0; i < G_N_ELEMENTS (cases); i++) {
    g_autoptr (GBytes) bytes = NULL;
    g_autoptr (GError) error = NULL;
    g_autofree char *expected = NULL;
    g_autofree char *forbidden_mobile = NULL;
    g_autofree char *forbidden_empty_subpage = NULL;
    const char *xml;

    bytes = g_resources_lookup_data (cases[i].resource, G_RESOURCE_LOOKUP_FLAGS_NONE, &error);
    g_assert_no_error (error);
    xml = g_bytes_get_data (bytes, NULL);
    g_assert_nonnull (xml);

    expected = g_strdup_printf ("<property name=\"%s-name\">panel.launch-panel</property>"
                                "<property name=\"%s-target\">(\"%s\", @av [])</property>",
                                cases[i].prop_prefix, cases[i].prop_prefix, cases[i].panel);
    forbidden_mobile = g_strdup_printf ("<property name=\"%s-name\">panel.launch-mobile-panel</property>"
                                        "<property name=\"%s-target\">(\"%s\"",
                                        cases[i].prop_prefix, cases[i].prop_prefix, cases[i].panel);
    forbidden_empty_subpage = g_strdup_printf ("<property name=\"%s-target\">(\"%s\", [&lt;\"\"&gt;])</property>",
                                               cases[i].prop_prefix, cases[i].panel);

    g_assert_nonnull (strstr (xml, expected));
    g_assert_null (strstr (xml, forbidden_mobile));
    g_assert_null (strstr (xml, forbidden_empty_subpage));
  }
}


static void
test_phosh_dbus_proxy_release_sync (void)
{
  g_autoptr (GTestDBus) dbus = NULL;
  g_autoptr (GDBusConnection) conn = NULL;
  g_autoptr (GDBusProxy) proxy = NULL;
  g_autoptr (GObject) dummy = NULL;
  g_autoptr (GError) err = NULL;
  gint64 elapsed_us;
  gint64 t0;

  phosh_dbus_proxy_release_sync (NULL, "ReleaseLight");
  dummy = g_object_new (G_TYPE_OBJECT, NULL);
  phosh_dbus_proxy_release_sync (dummy, "ReleaseLight");

  dbus = g_test_dbus_new (G_TEST_DBUS_NONE);
  g_test_dbus_up (dbus);
  conn = g_dbus_connection_new_for_address_sync (g_test_dbus_get_bus_address (dbus),
                                                 G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                                 G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
                                                 NULL,
                                                 NULL,
                                                 &err);
  g_assert_no_error (err);

  proxy = g_dbus_proxy_new_sync (conn,
                                 G_DBUS_PROXY_FLAGS_DO_NOT_LOAD_PROPERTIES |
                                 G_DBUS_PROXY_FLAGS_DO_NOT_CONNECT_SIGNALS |
                                 G_DBUS_PROXY_FLAGS_DO_NOT_AUTO_START,
                                 NULL,
                                 "net.hadess.SensorProxy",
                                 "/net/hadess/SensorProxy",
                                 "net.hadess.SensorProxy",
                                 NULL,
                                 &err);
  g_assert_no_error (err);

  t0 = g_get_monotonic_time ();
  phosh_dbus_proxy_release_sync (proxy, "ReleaseLight");
  elapsed_us = g_get_monotonic_time () - t0;
  g_assert_cmpint (elapsed_us, <, 200 * G_TIME_SPAN_MILLISECOND);

  g_test_dbus_down (dbus);
}


static void
test_phosh_get_desktop_app_info_for_app_id_lowercase (void)
{
  g_autoptr (GDesktopAppInfo) direct = NULL;
  g_autoptr (GDesktopAppInfo) rev_dns = NULL;

  direct = phosh_get_desktop_app_info_for_app_id ("Demo-Lowercase");
  g_assert_nonnull (direct);
  g_assert_cmpstr (g_app_info_get_id (G_APP_INFO (direct)), ==, "demo-lowercase.desktop");

  rev_dns = phosh_get_desktop_app_info_for_app_id ("org.example.Demo-Lowercase");
  g_assert_nonnull (rev_dns);
  g_assert_cmpstr (g_app_info_get_id (G_APP_INFO (rev_dns)), ==, "demo-lowercase.desktop");
}


int
main (int argc, char *argv[])
{
  gtk_test_init (&argc, &argv, NULL);

  g_test_add_func ("/phosh/util/escacpe-markup", test_phosh_util_escape_markup);
  g_test_add_func ("/phosh/util/data-uri-to-pixbuf", test_phosh_util_data_uri_to_pixbuf);
  g_test_add_func ("/phosh/util/scale/integer",
                   test_phosh_util_calculate_supported_mode_scales_integer);
  g_test_add_func ("/phosh/util/scale/fractional",
                   test_phosh_util_calculate_supported_mode_scales_fractional);
  g_test_add_func ("/phosh/util/settings-panel-ui-actions",
                   test_phosh_util_settings_panel_ui_actions);
  g_test_add_func ("/phosh/util/dbus-proxy-release-sync",
                   test_phosh_dbus_proxy_release_sync);
  g_test_add_func ("/phosh/util/desktop-app-info-lowercase",
                   test_phosh_get_desktop_app_info_for_app_id_lowercase);

  return g_test_run ();
}
