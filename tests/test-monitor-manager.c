/*
 * Copyright (C) 2021 Purism SPC
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Author: Guido Günther <agx@sigxcpu.org>
 */

#include "phosh-display-dbus.h"
#include "dbus/gsd-color-dbus.h"
#include "monitor-manager.h"
#include "shell-priv.h"
#include "wlr-output-management-unstable-v1-client-protocol.h"

#include "testlib-full-shell.h"

#ifdef HAVE_WAYLAND_SERVER
#include <errno.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wayland-server.h>
#include "wlr-gamma-control-unstable-v1-client-protocol.h"
#include "wlr-gamma-control-unstable-v1-server-protocol.h"
#endif

#define BUS_NAME "org.gnome.Mutter.DisplayConfig"
#define OBJECT_PATH "/org/gnome/Mutter/DisplayConfig"

#define GSD_COLOR_BUS_NAME "org.gnome.SettingsDaemon.Color"
#define GSD_COLOR_OBJECT_PATH "/org/gnome/SettingsDaemon/Color"

#define POP_TIMEOUT 50000000
#define WAIT_TIMEOUT_US 10000000

static gint monitor_manager_gamma_warnings;

static GLogWriterOutput
test_log_writer (GLogLevelFlags   log_level,
                 const GLogField *fields,
                 gsize            n_fields,
                 gpointer         user_data)
{
  const char *domain = NULL;
  const char *message = NULL;

  for (gsize i = 0; i < n_fields; i++) {
    if (g_strcmp0 (fields[i].key, "GLIB_DOMAIN") == 0)
      domain = fields[i].value;
    else if (g_strcmp0 (fields[i].key, "MESSAGE") == 0)
      message = fields[i].value;
  }

  if ((log_level & G_LOG_LEVEL_WARNING) &&
      g_strcmp0 (domain, "phosh-monitor-manager") == 0 &&
      message && g_str_has_prefix (message, "Failed to set gamma")) {
    g_atomic_int_inc (&monitor_manager_gamma_warnings);
  }

  return g_log_writer_default (log_level, fields, n_fields, user_data);
}


typedef struct {
  GMainContext   *ctx;
  GMainLoop      *loop;
  PhoshDBusColor *skeleton;
  guint           bus_id;
  gboolean        exported;
} GsdColorMock;

static void
on_color_bus_acquired (GDBusConnection *connection,
                       const char      *name,
                       gpointer         user_data)
{
  GsdColorMock *mock = user_data;
  g_autoptr (GError) err = NULL;

  g_dbus_interface_skeleton_export (G_DBUS_INTERFACE_SKELETON (mock->skeleton),
                                    connection,
                                    GSD_COLOR_OBJECT_PATH,
                                    &err);
  g_assert_no_error (err);
}


static void
on_color_name_acquired (GDBusConnection *connection,
                        const char      *name,
                        gpointer         user_data)
{
  GsdColorMock *mock = user_data;

  mock->exported = TRUE;
  if (mock->loop && g_main_loop_is_running (mock->loop))
    g_main_loop_quit (mock->loop);
}


static GsdColorMock *
gsd_color_mock_new (guint initial_temp)
{
  GsdColorMock *mock = g_new0 (GsdColorMock, 1);

  mock->ctx = g_main_context_new ();
  g_main_context_push_thread_default (mock->ctx);
  mock->loop = g_main_loop_new (mock->ctx, FALSE);
  mock->skeleton = phosh_dbus_color_skeleton_new ();
  phosh_dbus_color_set_temperature (mock->skeleton, initial_temp);

  mock->bus_id = g_bus_own_name (G_BUS_TYPE_SESSION,
                                 GSD_COLOR_BUS_NAME,
                                 G_BUS_NAME_OWNER_FLAGS_NONE,
                                 on_color_bus_acquired,
                                 on_color_name_acquired,
                                 NULL,
                                 mock,
                                 NULL);
  g_assert_true (mock->bus_id > 0);
  while (!mock->exported)
    g_main_context_iteration (mock->ctx, TRUE);

  return mock;
}


static void
gsd_color_mock_free (GsdColorMock *mock)
{
  if (!mock)
    return;

  if (mock->skeleton)
    g_dbus_interface_skeleton_unexport (G_DBUS_INTERFACE_SKELETON (mock->skeleton));
  g_clear_handle_id (&mock->bus_id, g_bus_unown_name);
  for (int i = 0; i < 20; i++) {
    while (g_main_context_pending (mock->ctx))
      g_main_context_iteration (mock->ctx, FALSE);
    g_usleep (5000);
  }
  g_clear_object (&mock->skeleton);
  g_clear_pointer (&mock->loop, g_main_loop_unref);
  g_main_context_pop_thread_default (mock->ctx);
  g_clear_pointer (&mock->ctx, g_main_context_unref);
  g_free (mock);
}

G_DEFINE_AUTOPTR_CLEANUP_FUNC (GsdColorMock, gsd_color_mock_free)


static void
on_night_light_temp_notified (PhoshMonitorManager *mm,
                              GParamSpec          *pspec,
                              gpointer             user_data)
{
  GAsyncQueue *q = user_data;
  guint32 temp = phosh_monitor_manager_get_night_light_temp (mm);

  g_async_queue_push (q, GUINT_TO_POINTER (temp));
}


static void
wait_for_night_light_temp (GsdColorMock        *mock,
                           PhoshMonitorManager *mm,
                           GAsyncQueue         *q,
                           guint32              expected_temp)
{
  gint64 deadline = g_get_monotonic_time () + WAIT_TIMEOUT_US;

  while (phosh_monitor_manager_get_night_light_temp (mm) != expected_temp) {
    while (g_main_context_pending (mock->ctx))
      g_main_context_iteration (mock->ctx, FALSE);
    g_assert_cmpint (g_get_monotonic_time (), <, deadline);
    g_async_queue_timeout_pop (q, 20000);
  }
}


#ifdef HAVE_WAYLAND_SERVER
typedef struct {
  PhoshMonitorManager *mm;
  PhoshMonitor        *monitor;
  struct zwlr_gamma_control_v1 *gamma_control;
  guint32              n_gamma_entries;
  gboolean             night_light_supported;
  GAsyncQueue         *done;
} MonitorGammaUpdate;


static gboolean
apply_monitor_gamma_on_shell_thread (gpointer user_data)
{
  MonitorGammaUpdate *upd = user_data;

  upd->monitor->gamma_control = upd->gamma_control;
  upd->monitor->n_gamma_entries = upd->n_gamma_entries;
  g_object_notify (G_OBJECT (upd->monitor), "n-gamma-entries");
  upd->night_light_supported = phosh_monitor_manager_get_night_light_supported (upd->mm);
  g_async_queue_push (upd->done, GINT_TO_POINTER (1));

  return G_SOURCE_REMOVE;
}


static void
set_monitor_gamma_sync (PhoshMonitorManager          *mm,
                        PhoshMonitor                 *monitor,
                        struct zwlr_gamma_control_v1 *gamma_control,
                        guint32                       n_gamma_entries,
                        gboolean                     *out_night_light_supported)
{
  MonitorGammaUpdate upd = {
    .mm = mm,
    .monitor = monitor,
    .gamma_control = gamma_control,
    .n_gamma_entries = n_gamma_entries,
    .done = g_async_queue_new (),
  };

  g_main_context_invoke (NULL, apply_monitor_gamma_on_shell_thread, &upd);
  g_assert_nonnull (g_async_queue_timeout_pop (upd.done, WAIT_TIMEOUT_US));
  if (out_night_light_supported)
    *out_night_light_supported = upd.night_light_supported;
  g_async_queue_unref (upd.done);
}


typedef struct {
  struct wl_display                  *server_dpy;
  struct wl_client                   *server_client;
  struct wl_global                   *output_global;
  struct wl_global                   *gamma_mgr_global;
  struct wl_display                  *client_dpy;
  struct wl_registry                 *client_registry;
  struct wl_output                   *client_output;
  struct zwlr_gamma_control_manager_v1 *client_gamma_mgr;
  struct zwlr_gamma_control_v1       *client_gamma_ctrl;
  guint32                             gamma_size;
  guint                               set_gamma_count;
  guint16                             last_red_mid;
  guint16                             last_blue_mid;
} MockGammaWayland;


static void
mock_gamma_ctrl_set_gamma (struct wl_client   *client,
                           struct wl_resource *resource,
                           int32_t             fd)
{
  MockGammaWayland *mock = wl_resource_get_user_data (resource);
  size_t expected_bytes;
  g_autofree guint16 *buf = NULL;
  ssize_t total = 0;
  struct stat st;

  g_assert_cmpint (fd, >=, 0);
  g_assert_cmpint (fstat (fd, &st), ==, 0);
  expected_bytes = (size_t)mock->gamma_size * 3 * sizeof (guint16);
  g_assert_cmpuint ((size_t)st.st_size, ==, expected_bytes);

  buf = g_malloc0 (expected_bytes);
  g_assert_cmpint (lseek (fd, 0, SEEK_SET), ==, 0);
  while ((size_t)total < expected_bytes) {
    ssize_t n = read (fd, (char *)buf + total, expected_bytes - (size_t)total);
    if (n < 0 && errno == EINTR)
      continue;
    g_assert_cmpint (n, >, 0);
    total += n;
  }
  close (fd);

  mock->last_red_mid = buf[mock->gamma_size / 2];
  mock->last_blue_mid = buf[mock->gamma_size * 2 + mock->gamma_size / 2];
  mock->set_gamma_count++;
}


static void
mock_gamma_ctrl_destroy (struct wl_client   *client,
                         struct wl_resource *resource)
{
  wl_resource_destroy (resource);
}


static const struct zwlr_gamma_control_v1_interface mock_gamma_ctrl_impl = {
  .set_gamma = mock_gamma_ctrl_set_gamma,
  .destroy = mock_gamma_ctrl_destroy,
};


static void
mock_gamma_mgr_get_gamma_control (struct wl_client   *client,
                                  struct wl_resource *resource,
                                  uint32_t            id,
                                  struct wl_resource *output)
{
  MockGammaWayland *mock = wl_resource_get_user_data (resource);
  struct wl_resource *ctrl_res;

  ctrl_res = wl_resource_create (client, &zwlr_gamma_control_v1_interface,
                                 wl_resource_get_version (resource), id);
  wl_resource_set_implementation (ctrl_res, &mock_gamma_ctrl_impl, mock, NULL);
  zwlr_gamma_control_v1_send_gamma_size (ctrl_res, mock->gamma_size);
}


static void
mock_gamma_mgr_destroy (struct wl_client   *client,
                        struct wl_resource *resource)
{
  wl_resource_destroy (resource);
}


static const struct zwlr_gamma_control_manager_v1_interface mock_gamma_mgr_impl = {
  .get_gamma_control = mock_gamma_mgr_get_gamma_control,
  .destroy = mock_gamma_mgr_destroy,
};


static void
bind_mock_output (struct wl_client *client,
                  void             *data,
                  uint32_t          version,
                  uint32_t          id)
{
  struct wl_resource *res;

  res = wl_resource_create (client, &wl_output_interface, MIN (version, 1), id);
  wl_resource_set_implementation (res, NULL, data, NULL);
}


static void
bind_mock_gamma_mgr (struct wl_client *client,
                     void             *data,
                     uint32_t          version,
                     uint32_t          id)
{
  struct wl_resource *res;

  res = wl_resource_create (client, &zwlr_gamma_control_manager_v1_interface,
                            MIN (version, 1), id);
  wl_resource_set_implementation (res, &mock_gamma_mgr_impl, data, NULL);
}


static void
client_registry_global (void               *data,
                        struct wl_registry *registry,
                        uint32_t            name,
                        const char         *interface,
                        uint32_t            version)
{
  MockGammaWayland *mock = data;

  if (g_strcmp0 (interface, wl_output_interface.name) == 0) {
    mock->client_output = wl_registry_bind (registry, name, &wl_output_interface, 1);
  } else if (g_strcmp0 (interface, zwlr_gamma_control_manager_v1_interface.name) == 0) {
    mock->client_gamma_mgr = wl_registry_bind (registry, name,
                                               &zwlr_gamma_control_manager_v1_interface, 1);
  }
}


static void
client_registry_global_remove (void               *data,
                               struct wl_registry *registry,
                               uint32_t            name)
{
}


static const struct wl_registry_listener client_registry_listener = {
  .global = client_registry_global,
  .global_remove = client_registry_global_remove,
};


static void
pump_mock_wayland (MockGammaWayland *mock)
{
  struct wl_event_loop *evloop = wl_display_get_event_loop (mock->server_dpy);

  for (int i = 0; i < 4; i++) {
    wl_display_flush (mock->client_dpy);
    wl_event_loop_dispatch (evloop, 0);
    wl_display_flush_clients (mock->server_dpy);
    wl_display_dispatch_pending (mock->client_dpy);
  }
}


static void
wait_for_mock_gamma_count (MockGammaWayland *mock, guint expected)
{
  gint64 deadline = g_get_monotonic_time () + WAIT_TIMEOUT_US;

  while (mock->set_gamma_count < expected) {
    pump_mock_wayland (mock);
    if (mock->set_gamma_count >= expected)
      break;
    g_assert_cmpint (g_get_monotonic_time (), <, deadline);
    g_usleep (5000);
  }
  g_assert_cmpuint (mock->set_gamma_count, ==, expected);
}


static MockGammaWayland *
mock_gamma_wayland_new (guint32 gamma_size)
{
  int sv[2];
  MockGammaWayland *mock = g_new0 (MockGammaWayland, 1);
  struct wl_event_loop *evloop;

  mock->gamma_size = gamma_size;
  g_assert_cmpint (socketpair (AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv), ==, 0);

  mock->server_dpy = wl_display_create ();
  g_assert_nonnull (mock->server_dpy);
  mock->output_global = wl_global_create (mock->server_dpy, &wl_output_interface,
                                          1, mock, bind_mock_output);
  mock->gamma_mgr_global = wl_global_create (mock->server_dpy,
                                             &zwlr_gamma_control_manager_v1_interface,
                                             1, mock, bind_mock_gamma_mgr);
  mock->server_client = wl_client_create (mock->server_dpy, sv[1]);
  g_assert_nonnull (mock->server_client);

  mock->client_dpy = wl_display_connect_to_fd (sv[0]);
  g_assert_nonnull (mock->client_dpy);
  mock->client_registry = wl_display_get_registry (mock->client_dpy);
  wl_registry_add_listener (mock->client_registry, &client_registry_listener, mock);

  evloop = wl_display_get_event_loop (mock->server_dpy);
  for (int i = 0; i < 4 && (!mock->client_output || !mock->client_gamma_mgr); i++) {
    wl_display_flush (mock->client_dpy);
    wl_event_loop_dispatch (evloop, 10);
    wl_display_flush_clients (mock->server_dpy);
    wl_display_dispatch (mock->client_dpy);
  }
  g_assert_nonnull (mock->client_output);
  g_assert_nonnull (mock->client_gamma_mgr);

  mock->client_gamma_ctrl = zwlr_gamma_control_manager_v1_get_gamma_control (
    mock->client_gamma_mgr, mock->client_output);
  g_assert_nonnull (mock->client_gamma_ctrl);
  pump_mock_wayland (mock);

  return mock;
}


static void
mock_gamma_wayland_free (MockGammaWayland *mock)
{
  if (!mock)
    return;

  g_clear_pointer (&mock->client_gamma_ctrl, zwlr_gamma_control_v1_destroy);
  g_clear_pointer (&mock->client_gamma_mgr, zwlr_gamma_control_manager_v1_destroy);
  g_clear_pointer (&mock->client_output, wl_output_destroy);
  g_clear_pointer (&mock->client_registry, wl_registry_destroy);
  g_clear_pointer (&mock->client_dpy, wl_display_disconnect);
  g_clear_pointer (&mock->output_global, wl_global_destroy);
  g_clear_pointer (&mock->gamma_mgr_global, wl_global_destroy);
  g_clear_pointer (&mock->server_dpy, wl_display_destroy);
  g_free (mock);
}

G_DEFINE_AUTOPTR_CLEANUP_FUNC (MockGammaWayland, mock_gamma_wayland_free)
#endif


static void
test_phosh_monitor_manager_current_state (PhoshTestFullShellFixture *fixture, gconstpointer unused)
{
  g_autoptr (GError) err = NULL;
  g_autoptr (PhoshDBusDisplayConfig) proxy = NULL;
  g_autoptr (GVariant) monitors = NULL;
  g_autoptr (GVariant) logical = NULL;
  g_autoptr (GVariant) props = NULL;
  GVariantIter iter;
  guint serial;
  gboolean success;

  /* Wait until comp/shell are up */
  g_assert_nonnull (g_async_queue_timeout_pop (fixture->queue, POP_TIMEOUT));

  proxy = phosh_dbus_display_config_proxy_new_for_bus_sync (G_BUS_TYPE_SESSION,
                                                            G_DBUS_PROXY_FLAGS_NONE,
                                                            BUS_NAME,
                                                            OBJECT_PATH,
                                                            NULL,
                                                            &err);
  g_assert_no_error (err);
  g_assert_true (PHOSH_DBUS_IS_DISPLAY_CONFIG_PROXY (proxy));

  success = phosh_dbus_display_config_call_get_current_state_sync (proxy,
                                                                   &serial,
                                                                   &monitors,
                                                                   &logical,
                                                                   &props,
                                                                   NULL,
                                                                   &err);
  g_assert_no_error (err);
  g_assert_true (success);
  g_assert_cmpint (serial, ==, 2);

  g_variant_iter_init (&iter, monitors);
  g_assert_cmpint (g_variant_iter_n_children (&iter), ==, 1);

  g_variant_iter_init (&iter, logical);
  g_assert_cmpint (g_variant_iter_n_children (&iter), ==, 1);

  /* Check more API calls */
  g_assert_false (phosh_dbus_display_config_get_night_light_supported (proxy));
  g_assert_false (phosh_dbus_display_config_get_panel_orientation_managed (proxy));
  g_assert_true (phosh_dbus_display_config_get_apply_monitors_config_allowed (proxy));
  g_assert_cmpint (phosh_dbus_display_config_get_power_save_mode (proxy), ==, 0);

  {
    GVariant *luminance = phosh_dbus_display_config_get_luminance (proxy);
    g_autoptr (GVariant) entry = NULL;
    const char *connector = NULL;
    guint32 color_mode = 99;
    double lum = 0.0, def_lum = 0.0;

    g_assert_nonnull (luminance);
    g_assert_true (g_variant_is_of_type (luminance, G_VARIANT_TYPE ("aa{sv}")));
    g_assert_cmpuint (g_variant_n_children (luminance), ==, 1);

    entry = g_variant_get_child_value (luminance, 0);
    g_assert_true (g_variant_lookup (entry, "connector", "&s", &connector));
    g_assert_nonnull (connector);
    g_assert_true (g_variant_lookup (entry, "color-mode", "u", &color_mode));
    g_assert_cmpuint (color_mode, ==, 0);
    g_assert_true (g_variant_lookup (entry, "luminance", "d", &lum));
    g_assert_cmpfloat_with_epsilon (lum, 100.0, 0.001);
    g_assert_true (g_variant_lookup (entry, "default", "d", &def_lum));
    g_assert_cmpfloat_with_epsilon (def_lum, 100.0, 0.001);
  }
}


static void
set_power_save_mode_sync (PhoshDBusDisplayConfig *proxy, gint32 mode)
{
  g_autoptr (GError) err = NULL;
  g_autoptr (GVariant) res = NULL;

  res = g_dbus_proxy_call_sync (G_DBUS_PROXY (proxy),
                                "org.freedesktop.DBus.Properties.Set",
                                g_variant_new ("(ssv)",
                                               BUS_NAME,
                                               "PowerSaveMode",
                                               g_variant_new_int32 (mode)),
                                G_DBUS_CALL_FLAGS_NONE,
                                -1,
                                NULL,
                                &err);
  g_assert_no_error (err);
}


static void
test_phosh_monitor_manager_dpms_blanked (PhoshTestFullShellFixture *fixture, gconstpointer unused)
{
  g_autoptr (GError) err = NULL;
  g_autoptr (PhoshDBusDisplayConfig) proxy = NULL;
  g_autoptr (GVariant) monitors = NULL;
  g_autoptr (GVariant) logical = NULL;
  g_autoptr (GVariant) props = NULL;
  g_autoptr (GVariant) crtcs = NULL;
  g_autoptr (GVariant) outputs = NULL;
  g_autoptr (GVariant) modes = NULL;
  GVariantIter iter;
  guint serial;
  int max_w, max_h;
  gboolean success;

  g_assert_nonnull (g_async_queue_timeout_pop (fixture->queue, POP_TIMEOUT));

  proxy = phosh_dbus_display_config_proxy_new_for_bus_sync (G_BUS_TYPE_SESSION,
                                                            G_DBUS_PROXY_FLAGS_NONE,
                                                            BUS_NAME,
                                                            OBJECT_PATH,
                                                            NULL,
                                                            &err);
  g_assert_no_error (err);
  g_assert_true (PHOSH_DBUS_IS_DISPLAY_CONFIG_PROXY (proxy));

  /* Blank primary output via DisplayConfig PowerSaveMode = 3 (DPMS off) */
  set_power_save_mode_sync (proxy, 3);
  g_usleep (200000);

  success = phosh_dbus_display_config_call_get_current_state_sync (proxy,
                                                                   &serial,
                                                                   &monitors,
                                                                   &logical,
                                                                   &props,
                                                                   NULL,
                                                                   &err);
  g_assert_no_error (err);
  g_assert_true (success);

  g_variant_iter_init (&iter, monitors);
  g_assert_cmpint (g_variant_iter_n_children (&iter), ==, 1);

  g_variant_iter_init (&iter, logical);
  g_assert_cmpint (g_variant_iter_n_children (&iter), ==, 1);

  success = phosh_dbus_display_config_call_get_resources_sync (proxy,
                                                               &serial,
                                                               &crtcs,
                                                               &outputs,
                                                               &modes,
                                                               &max_w,
                                                               &max_h,
                                                               NULL,
                                                               &err);
  g_assert_no_error (err);
  g_assert_true (success);

  g_variant_iter_init (&iter, crtcs);
  g_assert_cmpint (g_variant_iter_n_children (&iter), ==, 1);

  set_power_save_mode_sync (proxy, 0);
  g_usleep (100000);
}


static void
test_phosh_monitor_manager_night_light_no_gamma (PhoshTestFullShellFixture *fixture,
                                                 gconstpointer              unused)
{
  g_autoptr (GsdColorMock) mock = NULL;
  g_autoptr (GAsyncQueue) q = NULL;
  PhoshMonitorManager *mm;
  PhoshMonitor *monitor;
  gulong sig_id;

  g_assert_nonnull (g_async_queue_timeout_pop (fixture->queue, POP_TIMEOUT));
  g_atomic_int_set (&monitor_manager_gamma_warnings, 0);

  mm = phosh_shell_get_monitor_manager (phosh_shell_get_default ());
  g_assert_true (PHOSH_IS_MONITOR_MANAGER (mm));
  g_assert_cmpuint (phosh_monitor_manager_get_num_monitors (mm), ==, 1);

  monitor = phosh_monitor_manager_get_monitor (mm, 0);
  g_assert_true (PHOSH_IS_MONITOR (monitor));
  g_assert_false (phosh_monitor_has_gamma (monitor));
  g_assert_false (phosh_monitor_manager_get_night_light_supported (mm));

  q = g_async_queue_new ();
  sig_id = g_signal_connect (mm, "notify::night-light-temp",
                             G_CALLBACK (on_night_light_temp_notified), q);

  /* Export gsd-color with initial temperature: no-gamma monitor must not warn */
  mock = gsd_color_mock_new (4500);
  wait_for_night_light_temp (mock, mm, q, 4500);

  /* Update color temperature: no-gamma monitor must still be skipped cleanly */
  phosh_dbus_color_set_temperature (mock->skeleton, 3700);
  wait_for_night_light_temp (mock, mm, q, 3700);

  g_assert_false (phosh_monitor_manager_get_night_light_supported (mm));
  g_assert_cmpint (g_atomic_int_get (&monitor_manager_gamma_warnings), ==, 0);

  g_signal_handler_disconnect (mm, sig_id);
}


#ifdef HAVE_WAYLAND_SERVER
static void
test_phosh_monitor_manager_night_light_gamma (PhoshTestFullShellFixture *fixture,
                                              gconstpointer              unused)
{
  g_autoptr (MockGammaWayland) wl_mock = NULL;
  g_autoptr (GsdColorMock) color_mock = NULL;
  g_autoptr (GAsyncQueue) q = NULL;
  PhoshMonitorManager *mm;
  PhoshMonitor *monitor;
  gboolean supported = TRUE;
  gulong sig_id;

  g_assert_nonnull (g_async_queue_timeout_pop (fixture->queue, POP_TIMEOUT));
  g_atomic_int_set (&monitor_manager_gamma_warnings, 0);

  mm = phosh_shell_get_monitor_manager (phosh_shell_get_default ());
  monitor = phosh_monitor_manager_get_monitor (mm, 0);
  g_assert_false (phosh_monitor_has_gamma (monitor));

  q = g_async_queue_new ();
  sig_id = g_signal_connect (mm, "notify::night-light-temp",
                             G_CALLBACK (on_night_light_temp_notified), q);

  /* 1. No-gamma monitor skips gamma programming without warning */
  color_mock = gsd_color_mock_new (4500);
  wait_for_night_light_temp (color_mock, mm, q, 4500);
  g_assert_cmpint (g_atomic_int_get (&monitor_manager_gamma_warnings), ==, 0);

  /* 2. Supported-gamma monitor applies LUT on color-temperature change */
  wl_mock = mock_gamma_wayland_new (256);
  set_monitor_gamma_sync (mm, monitor, wl_mock->client_gamma_ctrl, 256, &supported);
  g_assert_true (supported);
  g_assert_cmpuint (wl_mock->set_gamma_count, ==, 0);

  phosh_dbus_color_set_temperature (color_mock->skeleton, 3400);
  wait_for_night_light_temp (color_mock, mm, q, 3400);
  wait_for_mock_gamma_count (wl_mock, 1);
  g_assert_cmpuint (wl_mock->last_red_mid, >, wl_mock->last_blue_mid);
  g_assert_cmpint (g_atomic_int_get (&monitor_manager_gamma_warnings), ==, 0);

  /* 3. Reverting to no-gamma skips set_gamma cleanly without warning */
  set_monitor_gamma_sync (mm, monitor, NULL, 0, &supported);
  g_assert_false (supported);

  phosh_dbus_color_set_temperature (color_mock->skeleton, 5000);
  wait_for_night_light_temp (color_mock, mm, q, 5000);
  pump_mock_wayland (wl_mock);
  g_assert_cmpuint (wl_mock->set_gamma_count, ==, 1);
  g_assert_cmpint (g_atomic_int_get (&monitor_manager_gamma_warnings), ==, 0);

  g_signal_handler_disconnect (mm, sig_id);
}
#endif


static gboolean
invoke_power_key_on_shell_thread (gpointer user_data)
{
  GAsyncQueue *done = user_data;
  PhoshShell *shell = phosh_shell_get_default ();
  PhoshKeyboardEvents *kbevents = phosh_shell_get_keyboard_events (shell);

  g_action_group_activate_action (G_ACTION_GROUP (kbevents),
                                  "XF86PowerOff",
                                  g_variant_new_boolean (TRUE));
  g_action_group_activate_action (G_ACTION_GROUP (kbevents),
                                  "XF86PowerOff",
                                  g_variant_new_boolean (FALSE));
  g_async_queue_push (done, GINT_TO_POINTER (1));

  return G_SOURCE_REMOVE;
}


static void
trigger_power_key_sync (void)
{
  g_autoptr (GAsyncQueue) done = g_async_queue_new ();

  g_main_context_invoke (NULL, invoke_power_key_on_shell_thread, done);
  g_assert_nonnull (g_async_queue_timeout_pop (done, WAIT_TIMEOUT_US));
}


typedef struct {
  struct wl_display *display;
  struct wl_registry *registry;
  struct zwlr_output_manager_v1 *manager;
  struct zwlr_output_head_v1 *head;
  uint32_t serial;
  gboolean done;
  gboolean config_done;
  gboolean config_ok;
} TestOutputCtl;


static void
test_head_noop_name (void *data, struct zwlr_output_head_v1 *head, const char *name) {}
static void
test_head_noop_desc (void *data, struct zwlr_output_head_v1 *head, const char *desc) {}
static void
test_head_noop_size (void *data, struct zwlr_output_head_v1 *head, int32_t w, int32_t h) {}
static void
test_head_noop_mode (void *data, struct zwlr_output_head_v1 *head, struct zwlr_output_mode_v1 *m) {}
static void
test_head_noop_enabled (void *data, struct zwlr_output_head_v1 *head, int32_t enabled) {}
static void
test_head_noop_cur_mode (void *data, struct zwlr_output_head_v1 *head, struct zwlr_output_mode_v1 *m) {}
static void
test_head_noop_pos (void *data, struct zwlr_output_head_v1 *head, int32_t x, int32_t y) {}
static void
test_head_noop_transform (void *data, struct zwlr_output_head_v1 *head, int32_t t) {}
static void
test_head_noop_scale (void *data, struct zwlr_output_head_v1 *head, wl_fixed_t scale) {}
static void
test_head_noop_finished (void *data, struct zwlr_output_head_v1 *head) {}
static void
test_head_noop_make (void *data, struct zwlr_output_head_v1 *head, const char *make) {}
static void
test_head_noop_model (void *data, struct zwlr_output_head_v1 *head, const char *model) {}
static void
test_head_noop_serial (void *data, struct zwlr_output_head_v1 *head, const char *serial) {}

static const struct zwlr_output_head_v1_listener test_head_listener = {
  .name = test_head_noop_name,
  .description = test_head_noop_desc,
  .physical_size = test_head_noop_size,
  .mode = test_head_noop_mode,
  .enabled = test_head_noop_enabled,
  .current_mode = test_head_noop_cur_mode,
  .position = test_head_noop_pos,
  .transform = test_head_noop_transform,
  .scale = test_head_noop_scale,
  .finished = test_head_noop_finished,
  .make = test_head_noop_make,
  .model = test_head_noop_model,
  .serial_number = test_head_noop_serial,
};


static void
test_om_handle_head (void                          *data,
                     struct zwlr_output_manager_v1 *manager,
                     struct zwlr_output_head_v1    *head)
{
  TestOutputCtl *ctl = data;

  if (!ctl->head)
    ctl->head = head;
  zwlr_output_head_v1_add_listener (head, &test_head_listener, ctl);
}


static void
test_om_handle_done (void                          *data,
                     struct zwlr_output_manager_v1 *manager,
                     uint32_t                       serial)
{
  TestOutputCtl *ctl = data;

  ctl->serial = serial;
  ctl->done = TRUE;
}


static void
test_om_handle_finished (void *data, struct zwlr_output_manager_v1 *manager)
{
}


static const struct zwlr_output_manager_v1_listener test_om_listener = {
  .head = test_om_handle_head,
  .done = test_om_handle_done,
  .finished = test_om_handle_finished,
};


static void
test_cfg_succeeded (void *data, struct zwlr_output_configuration_v1 *cfg)
{
  TestOutputCtl *ctl = data;

  ctl->config_done = TRUE;
  ctl->config_ok = TRUE;
  zwlr_output_configuration_v1_destroy (cfg);
}


static void
test_cfg_failed (void *data, struct zwlr_output_configuration_v1 *cfg)
{
  TestOutputCtl *ctl = data;

  ctl->config_done = TRUE;
  ctl->config_ok = FALSE;
  zwlr_output_configuration_v1_destroy (cfg);
}


static void
test_cfg_cancelled (void *data, struct zwlr_output_configuration_v1 *cfg)
{
  TestOutputCtl *ctl = data;

  ctl->config_done = TRUE;
  ctl->config_ok = FALSE;
  zwlr_output_configuration_v1_destroy (cfg);
}


static const struct zwlr_output_configuration_v1_listener test_cfg_listener = {
  .succeeded = test_cfg_succeeded,
  .failed = test_cfg_failed,
  .cancelled = test_cfg_cancelled,
};


static void
test_reg_global (void               *data,
                 struct wl_registry *registry,
                 uint32_t            name,
                 const char         *interface,
                 uint32_t            version)
{
  TestOutputCtl *ctl = data;

  if (g_strcmp0 (interface, zwlr_output_manager_v1_interface.name) == 0) {
    ctl->manager = wl_registry_bind (registry,
                                     name,
                                     &zwlr_output_manager_v1_interface,
                                     MIN (version, 2));
    zwlr_output_manager_v1_add_listener (ctl->manager, &test_om_listener, ctl);
  }
}


static void
test_reg_global_remove (void *data, struct wl_registry *registry, uint32_t name)
{
}


static const struct wl_registry_listener test_reg_listener = {
  .global = test_reg_global,
  .global_remove = test_reg_global_remove,
};


static void
test_phosh_monitor_manager_power_key_wake (PhoshTestFullShellFixture *fixture,
                                           gconstpointer              unused)
{
  g_autoptr (GError) err = NULL;
  g_autoptr (PhoshDBusDisplayConfig) proxy = NULL;
  PhoshMonitorManager *mm;
  PhoshMonitor *monitor;
  TestOutputCtl ctl = { 0 };
  struct zwlr_output_configuration_v1 *cfg;
  gint64 deadline;

  g_assert_nonnull (g_async_queue_timeout_pop (fixture->queue, POP_TIMEOUT));

  mm = phosh_shell_get_monitor_manager (phosh_shell_get_default ());
  g_assert_cmpuint (phosh_monitor_manager_get_num_monitors (mm), ==, 1);

  /* Path 1: disable head externally via wlr-output-management (wlr-randr --off) */
  ctl.display = wl_display_connect (NULL);
  g_assert_nonnull (ctl.display);
  ctl.registry = wl_display_get_registry (ctl.display);
  wl_registry_add_listener (ctl.registry, &test_reg_listener, &ctl);
  wl_display_roundtrip (ctl.display);
  g_assert_nonnull (ctl.manager);
  wl_display_roundtrip (ctl.display);
  g_assert_true (ctl.done);
  g_assert_nonnull (ctl.head);

  cfg = zwlr_output_manager_v1_create_configuration (ctl.manager, ctl.serial);
  zwlr_output_configuration_v1_add_listener (cfg, &test_cfg_listener, &ctl);
  zwlr_output_configuration_v1_disable_head (cfg, ctl.head);
  zwlr_output_configuration_v1_apply (cfg);
  while (!ctl.config_done)
    wl_display_dispatch (ctl.display);
  g_assert_true (ctl.config_ok);

  deadline = g_get_monotonic_time () + WAIT_TIMEOUT_US;
  while (phosh_monitor_manager_get_num_monitors (mm) != 0) {
    g_assert_cmpint (g_get_monotonic_time (), <, deadline);
    g_usleep (10000);
  }
  g_assert_true (phosh_monitor_manager_has_outputs_off (mm));

  /* KEY_POWER press + release must re-enable the disabled output */
  trigger_power_key_sync ();

  deadline = g_get_monotonic_time () + WAIT_TIMEOUT_US;
  while (phosh_monitor_manager_get_num_monitors (mm) != 1 ||
         phosh_monitor_manager_has_outputs_off (mm)) {
    g_assert_cmpint (g_get_monotonic_time (), <, deadline);
    g_usleep (10000);
  }
  monitor = phosh_monitor_manager_get_monitor (mm, 0);
  g_assert_nonnull (monitor);
  g_assert_cmpint (phosh_monitor_get_power_save_mode (monitor), ==, PHOSH_MONITOR_POWER_SAVE_MODE_ON);

  /* Path 2: blank via DisplayConfig PowerSaveMode = 3 (wlr-output-power-management) */
  proxy = phosh_dbus_display_config_proxy_new_for_bus_sync (G_BUS_TYPE_SESSION,
                                                            G_DBUS_PROXY_FLAGS_NONE,
                                                            BUS_NAME,
                                                            OBJECT_PATH,
                                                            NULL,
                                                            &err);
  g_assert_no_error (err);
  set_power_save_mode_sync (proxy, 3);

  deadline = g_get_monotonic_time () + WAIT_TIMEOUT_US;
  while (phosh_monitor_get_power_save_mode (monitor) != PHOSH_MONITOR_POWER_SAVE_MODE_OFF) {
    g_assert_cmpint (g_get_monotonic_time (), <, deadline);
    g_usleep (10000);
  }
  g_assert_true (phosh_monitor_manager_has_outputs_off (mm));

  trigger_power_key_sync ();

  deadline = g_get_monotonic_time () + WAIT_TIMEOUT_US;
  while (phosh_monitor_get_power_save_mode (monitor) != PHOSH_MONITOR_POWER_SAVE_MODE_ON ||
         phosh_monitor_manager_has_outputs_off (mm)) {
    g_assert_cmpint (g_get_monotonic_time (), <, deadline);
    g_usleep (10000);
  }
  g_assert_cmpint (phosh_dbus_display_config_get_power_save_mode (PHOSH_DBUS_DISPLAY_CONFIG (mm)), ==, 0);

  g_clear_pointer (&ctl.head, zwlr_output_head_v1_destroy);
  g_clear_pointer (&ctl.manager, zwlr_output_manager_v1_destroy);
  g_clear_pointer (&ctl.registry, wl_registry_destroy);
  g_clear_pointer (&ctl.display, wl_display_disconnect);
}


int
main (int argc, char *argv[])
{
  g_autoptr (PhoshTestFullShellFixtureCfg) cfg = NULL;

  g_log_set_writer_func (test_log_writer, NULL, NULL);
  g_test_init (&argc, &argv, NULL);

  cfg = phosh_test_full_shell_fixture_cfg_new ("phosh-monitor-manager");

  PHOSH_FULL_SHELL_TEST_ADD ("/phosh/dbus/monitor-manager/current_state", cfg,
                             test_phosh_monitor_manager_current_state);
  PHOSH_FULL_SHELL_TEST_ADD ("/phosh/dbus/monitor-manager/dpms_blanked", cfg,
                             test_phosh_monitor_manager_dpms_blanked);
  PHOSH_FULL_SHELL_TEST_ADD ("/phosh/dbus/monitor-manager/night_light_no_gamma", cfg,
                             test_phosh_monitor_manager_night_light_no_gamma);
  PHOSH_FULL_SHELL_TEST_ADD ("/phosh/dbus/monitor-manager/power_key_wake", cfg,
                             test_phosh_monitor_manager_power_key_wake);
#ifdef HAVE_WAYLAND_SERVER
  PHOSH_FULL_SHELL_TEST_ADD ("/phosh/dbus/monitor-manager/night_light_gamma", cfg,
                             test_phosh_monitor_manager_night_light_gamma);
#endif

  return g_test_run ();
}
