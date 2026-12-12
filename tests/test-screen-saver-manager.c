/*
 * Copyright (C) 2026 Omnipha
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "testlib-compositor.h"

#include "shell-priv.h"
#include "keyboard-events.h"
#include "monitor-manager-priv.h"
#include "phosh-idle-dbus.h"
#include "screen-saver-manager.h"
#include "wall-clock.h"

#include "wlr-output-management-unstable-v1-client-protocol.h"

#include <glib.h>
#include <handy.h>

typedef struct {
  struct wl_display           *display;
  struct wl_registry          *registry;
  struct zwlr_output_manager_v1 *manager;
  GPtrArray                   *heads;
  GPtrArray                   *modes;
  uint32_t                     serial;
  gboolean                     done;
  gboolean                     config_done;
  gboolean                     config_ok;
} OutputDisabler;

static void nop_void (void) {}

static void
mode_finished (void *data, struct zwlr_output_mode_v1 *mode)
{
  GPtrArray *modes = data;

  g_ptr_array_remove (modes, mode);
  zwlr_output_mode_v1_destroy (mode);
}

static const struct zwlr_output_mode_v1_listener mode_listener = {
  .size = (void *)nop_void,
  .refresh = (void *)nop_void,
  .preferred = (void *)nop_void,
  .finished = mode_finished,
};

static void
head_mode (void *data, struct zwlr_output_head_v1 *h, struct zwlr_output_mode_v1 *mode)
{
  OutputDisabler *ctl = data;

  g_ptr_array_add (ctl->modes, mode);
  zwlr_output_mode_v1_add_listener (mode, &mode_listener, ctl->modes);
}

static void
head_finished (void *data, struct zwlr_output_head_v1 *h)
{
  OutputDisabler *ctl = data;

  g_ptr_array_remove (ctl->heads, h);
  zwlr_output_head_v1_destroy (h);
}

static const struct zwlr_output_head_v1_listener head_listener = {
  .name = (void *)nop_void,
  .description = (void *)nop_void,
  .physical_size = (void *)nop_void,
  .mode = head_mode,
  .enabled = (void *)nop_void,
  .current_mode = (void *)nop_void,
  .position = (void *)nop_void,
  .transform = (void *)nop_void,
  .scale = (void *)nop_void,
  .make = (void *)nop_void,
  .model = (void *)nop_void,
  .serial_number = (void *)nop_void,
  .finished = head_finished,
};

static void
manager_head (void *data, struct zwlr_output_manager_v1 *m, struct zwlr_output_head_v1 *head)
{
  OutputDisabler *ctl = data;

  g_ptr_array_add (ctl->heads, head);
  zwlr_output_head_v1_add_listener (head, &head_listener, ctl);
}

static void
manager_done (void *data, struct zwlr_output_manager_v1 *m, uint32_t serial)
{
  OutputDisabler *ctl = data;

  ctl->serial = serial;
  ctl->done = TRUE;
}

static const struct zwlr_output_manager_v1_listener manager_listener = {
  .head = manager_head,
  .done = manager_done,
  .finished = (void *)nop_void,
};

static void
config_result (void *data, struct zwlr_output_configuration_v1 *cfg, gboolean ok)
{
  OutputDisabler *ctl = data;

  ctl->config_done = TRUE;
  ctl->config_ok = ok;
  zwlr_output_configuration_v1_destroy (cfg);
}

static void
config_succeeded (void *data, struct zwlr_output_configuration_v1 *cfg)
{
  config_result (data, cfg, TRUE);
}

static void
config_failed (void *data, struct zwlr_output_configuration_v1 *cfg)
{
  config_result (data, cfg, FALSE);
}

static const struct zwlr_output_configuration_v1_listener config_listener = {
  .succeeded = config_succeeded,
  .failed = config_failed,
  .cancelled = config_failed,
};

static void
registry_global (void               *data,
                 struct wl_registry *registry,
                 uint32_t            name,
                 const char         *interface,
                 uint32_t            version)
{
  OutputDisabler *ctl = data;

  if (g_strcmp0 (interface, zwlr_output_manager_v1_interface.name) == 0) {
    ctl->manager = wl_registry_bind (registry,
                                     name,
                                     &zwlr_output_manager_v1_interface,
                                     MIN (version, 2));
    zwlr_output_manager_v1_add_listener (ctl->manager, &manager_listener, ctl);
  }
}

static const struct wl_registry_listener registry_listener = {
  .global = registry_global,
  .global_remove = (void *)nop_void,
};

static gboolean
on_idle (gpointer data)
{
  gtk_main_quit ();
  *(gboolean *)data = TRUE;
  return G_SOURCE_REMOVE;
}

static void
drain_main_loop_ms (guint ms)
{
  gint64 deadline = g_get_monotonic_time () + (gint64)ms * 1000;

  while (g_get_monotonic_time () < deadline) {
    while (g_main_context_pending (NULL))
      g_main_context_iteration (NULL, FALSE);
    g_usleep (5000);
  }
  while (g_main_context_pending (NULL))
    g_main_context_iteration (NULL, FALSE);
}

static void
compositor_setup (PhoshTestCompositorFixture *fixture, gconstpointer unused)
{
  g_autoptr (GError) err = NULL;

  g_setenv ("WLR_HEADLESS_OUTPUTS", "1", TRUE);

  fixture->tmpdir = g_dir_make_tmp ("phosh-test-comp.XXXXXX", &err);
  g_assert_no_error (err);

  fixture->bus = g_test_dbus_new (G_TEST_DBUS_NONE);
  g_test_dbus_up (fixture->bus);

  g_setenv ("NO_AT_BRIDGE", "1", TRUE);
  g_setenv ("XDG_RUNTIME_DIR", fixture->tmpdir, TRUE);

  fixture->state = phosh_test_compositor_new (FALSE);
  g_assert_nonnull (fixture->state);
}

static void
compositor_teardown (PhoshTestCompositorFixture *fixture, gconstpointer unused)
{
  phosh_test_compositor_teardown (fixture, NULL);
  g_unsetenv ("WLR_HEADLESS_OUTPUTS");
}

static void
on_pb_long_press_count (PhoshScreenSaverManager *ss, gpointer user_data)
{
  guint *count = user_data;

  (*count)++;
}

static void
activate_power_button (PhoshKeyboardEvents *kbe, gboolean pressed)
{
  g_action_group_activate_action (G_ACTION_GROUP (kbe),
                                  "XF86PowerOff",
                                  g_variant_new_boolean (pressed));
}

static void
disable_all_heads (OutputDisabler *ctl)
{
  struct zwlr_output_configuration_v1 *cfg;

  cfg = zwlr_output_manager_v1_create_configuration (ctl->manager, ctl->serial);
  zwlr_output_configuration_v1_add_listener (cfg, &config_listener, ctl);

  for (guint i = 0; i < ctl->heads->len; i++) {
    struct zwlr_output_head_v1 *head = g_ptr_array_index (ctl->heads, i);
    zwlr_output_configuration_v1_disable_head (cfg, head);
  }

  zwlr_output_configuration_v1_apply (cfg);
  wl_display_roundtrip (ctl->display);
  for (int i = 0; i < 40 && !ctl->config_done; i++)
    drain_main_loop_ms (25);
  g_assert_true (ctl->config_done);
  g_assert_true (ctl->config_ok);
  drain_main_loop_ms (100);
}

static void
test_power_button_wake_and_long_press (PhoshTestCompositorFixture *fixture,
                                       gconstpointer               unused)
{
  PhoshShell *shell;
  PhoshMonitorManager *mm;
  PhoshScreenSaverManager *ss;
  PhoshKeyboardEvents *kbe;
  PhoshMonitor *primary;
  OutputDisabler ctl = { 0 };
  GLogLevelFlags flags;
  gboolean success = FALSE;
  guint long_press_count = 0;

  gtk_init (NULL, NULL);
  hdy_init ();

  g_log_writer_default_set_debug_domains ((const char * const[]){ "all", NULL });
  flags = g_log_set_always_fatal (0);
  g_log_set_always_fatal (flags & ~G_LOG_LEVEL_WARNING);

  shell = phosh_shell_new ();
  g_assert_true (PHOSH_IS_SHELL (shell));
  phosh_shell_set_default (shell);

  mm = phosh_shell_get_monitor_manager (shell);
  g_assert_cmpuint (phosh_monitor_manager_get_num_monitors (mm), ==, 1);

  g_idle_add (on_idle, &success);
  gtk_main ();
  g_assert_true (success);

  ss = phosh_shell_get_screen_saver_manager (shell);
  g_assert_nonnull (ss);
  kbe = phosh_shell_get_keyboard_events (shell);
  g_assert_nonnull (kbe);
  g_signal_connect (ss, "pb-long-press", G_CALLBACK (on_pb_long_press_count), &long_press_count);

  phosh_shell_set_locked (shell, FALSE);
  drain_main_loop_ms (100);

  primary = phosh_shell_get_primary_monitor (shell);
  g_assert_nonnull (primary);
  g_assert_cmpint (phosh_monitor_get_power_save_mode (primary), ==, PHOSH_MONITOR_POWER_SAVE_MODE_ON);
  g_assert_false (phosh_monitor_manager_has_powered_off_outputs (mm));

  /* 1. Long press while screen is ON must preserve pb-long-press without blanking. */
  activate_power_button (kbe, TRUE);
  for (int i = 0; i < 85 && long_press_count == 0; i++)
    drain_main_loop_ms (25);
  g_assert_cmpuint (long_press_count, ==, 1);
  activate_power_button (kbe, FALSE);
  drain_main_loop_ms (100);
  g_assert_cmpint (phosh_monitor_get_power_save_mode (primary), ==, PHOSH_MONITOR_POWER_SAVE_MODE_ON);

  /* 2. Short press while screen is ON must blank (wlr-output-power OFF). */
  activate_power_button (kbe, TRUE);
  drain_main_loop_ms (50);
  activate_power_button (kbe, FALSE);
  for (int i = 0; i < 40 && phosh_monitor_get_power_save_mode (primary) != PHOSH_MONITOR_POWER_SAVE_MODE_OFF; i++)
    drain_main_loop_ms (25);
  g_assert_cmpint (phosh_monitor_get_power_save_mode (primary), ==, PHOSH_MONITOR_POWER_SAVE_MODE_OFF);
  g_assert_true (phosh_monitor_manager_has_powered_off_outputs (mm));
  g_assert_cmpuint (long_press_count, ==, 1);

  /* 3. Power key while output powered off must wake on press and not re-blank on release. */
  activate_power_button (kbe, TRUE);
  for (int i = 0; i < 40 && phosh_monitor_get_power_save_mode (primary) != PHOSH_MONITOR_POWER_SAVE_MODE_ON; i++)
    drain_main_loop_ms (25);
  g_assert_cmpint (phosh_monitor_get_power_save_mode (primary), ==, PHOSH_MONITOR_POWER_SAVE_MODE_ON);
  activate_power_button (kbe, FALSE);
  drain_main_loop_ms (150);
  g_assert_cmpint (phosh_monitor_get_power_save_mode (primary), ==, PHOSH_MONITOR_POWER_SAVE_MODE_ON);
  g_assert_false (phosh_monitor_manager_has_powered_off_outputs (mm));
  g_assert_cmpuint (long_press_count, ==, 1);

  /* 4. Disabling output via zwlr_output_manager_v1 (wlr-randr --off) leaves active==FALSE
   *    and primary_monitor==NULL; power key press must re-enable and wake the output. */
  ctl.heads = g_ptr_array_new_with_free_func ((GDestroyNotify)zwlr_output_head_v1_destroy);
  ctl.modes = g_ptr_array_new_with_free_func ((GDestroyNotify)zwlr_output_mode_v1_destroy);
  ctl.display = wl_display_connect (NULL);
  g_assert_nonnull (ctl.display);
  ctl.registry = wl_display_get_registry (ctl.display);
  wl_registry_add_listener (ctl.registry, &registry_listener, &ctl);
  wl_display_roundtrip (ctl.display);
  g_assert_nonnull (ctl.manager);
  wl_display_roundtrip (ctl.display);
  g_assert_true (ctl.done);
  g_assert_cmpuint (ctl.heads->len, ==, 1);

  disable_all_heads (&ctl);
  g_assert_cmpuint (phosh_monitor_manager_get_num_monitors (mm), ==, 0);
  g_assert_null (phosh_shell_get_primary_monitor (shell));
  g_assert_true (phosh_monitor_manager_has_powered_off_outputs (mm));

  activate_power_button (kbe, TRUE);
  activate_power_button (kbe, FALSE);
  for (int i = 0; i < 60 && (phosh_monitor_manager_get_num_monitors (mm) == 0 ||
                              phosh_shell_get_primary_monitor (shell) == NULL); i++)
    drain_main_loop_ms (25);
  g_assert_cmpuint (phosh_monitor_manager_get_num_monitors (mm), ==, 1);
  primary = phosh_shell_get_primary_monitor (shell);
  g_assert_nonnull (primary);
  g_assert_cmpint (phosh_monitor_get_power_save_mode (primary), ==, PHOSH_MONITOR_POWER_SAVE_MODE_ON);
  drain_main_loop_ms (150);
  g_assert_cmpuint (phosh_monitor_manager_get_num_monitors (mm), ==, 1);
  g_assert_false (phosh_monitor_manager_has_powered_off_outputs (mm));
  g_assert_cmpuint (long_press_count, ==, 1);

  g_log_set_always_fatal (flags);

  g_clear_pointer (&ctl.modes, g_ptr_array_unref);
  g_clear_pointer (&ctl.heads, g_ptr_array_unref);
  g_clear_pointer (&ctl.manager, zwlr_output_manager_v1_destroy);
  g_clear_pointer (&ctl.registry, wl_registry_destroy);
  g_clear_pointer (&ctl.display, wl_display_disconnect);

  g_assert_finalize_object (shell);
  drain_main_loop_ms (20);
}

typedef struct {
  PhoshIdleDBusObjectManagerClient *client;
  guint watch_id;
  guint fired_count;
  gboolean add_done;
  gboolean remove_done;
} IdleWatchTracker;

static void
on_idle_watch_fired (PhoshIdleDBusIdleMonitor *proxy,
                     guint                     id,
                     gpointer                  user_data)
{
  IdleWatchTracker *tracker = user_data;

  if (id == tracker->watch_id)
    tracker->fired_count++;
}

static void
on_idle_manager_client_ready (GObject *source, GAsyncResult *res, gpointer user_data)
{
  IdleWatchTracker *tracker = user_data;
  g_autoptr (GError) err = NULL;
  GDBusObjectManager *mgr;

  mgr = phosh_idle_dbus_object_manager_client_new_for_bus_finish (res, &err);
  g_assert_no_error (err);
  tracker->client = PHOSH_IDLE_DBUS_OBJECT_MANAGER_CLIENT (mgr);
}

static void
on_add_idle_watch_done (GObject *source, GAsyncResult *res, gpointer user_data)
{
  IdleWatchTracker *tracker = user_data;
  g_autoptr (GError) err = NULL;
  gboolean ok;

  ok = phosh_idle_dbus_idle_monitor_call_add_idle_watch_finish (
    PHOSH_IDLE_DBUS_IDLE_MONITOR (source), &tracker->watch_id, res, &err);
  g_assert_no_error (err);
  g_assert_true (ok);
  tracker->add_done = TRUE;
}

static void
on_remove_idle_watch_done (GObject *source, GAsyncResult *res, gpointer user_data)
{
  IdleWatchTracker *tracker = user_data;
  g_autoptr (GError) err = NULL;
  gboolean ok;

  ok = phosh_idle_dbus_idle_monitor_call_remove_watch_finish (
    PHOSH_IDLE_DBUS_IDLE_MONITOR (source), res, &err);
  g_assert_no_error (err);
  g_assert_true (ok);
  tracker->remove_done = TRUE;
}

static void
test_idle_timers_reset_on_unblank (PhoshTestCompositorFixture *fixture,
                                   gconstpointer               unused)
{
  PhoshShell *shell;
  PhoshScreenSaverManager *ss;
  PhoshMonitor *primary;
  GLogLevelFlags flags;
  gboolean success = FALSE;
  gboolean active = FALSE;
  g_autoptr (PhoshIdleDBusObjectManagerClient) client = NULL;
  g_autoptr (GDBusObject) object = NULL;
  g_autoptr (PhoshIdleDBusIdleMonitor) proxy = NULL;
  IdleWatchTracker tracker = { 0 };

  gtk_init (NULL, NULL);
  hdy_init ();

  g_log_writer_default_set_debug_domains ((const char * const[]){ "all", NULL });
  flags = g_log_set_always_fatal (0);
  g_log_set_always_fatal (flags & ~G_LOG_LEVEL_WARNING);

  shell = phosh_shell_new ();
  g_assert_true (PHOSH_IS_SHELL (shell));
  phosh_shell_set_default (shell);

  g_idle_add (on_idle, &success);
  gtk_main ();
  g_assert_true (success);

  ss = phosh_shell_get_screen_saver_manager (shell);
  g_assert_nonnull (ss);
  primary = phosh_shell_get_primary_monitor (shell);
  g_assert_nonnull (primary);

  phosh_shell_set_locked (shell, FALSE);
  drain_main_loop_ms (100);

  phosh_idle_dbus_object_manager_client_new_for_bus (
    G_BUS_TYPE_SESSION,
    G_DBUS_OBJECT_MANAGER_CLIENT_FLAGS_NONE,
    "org.gnome.Mutter.IdleMonitor",
    "/org/gnome/Mutter/IdleMonitor",
    NULL,
    on_idle_manager_client_ready,
    &tracker);
  for (int i = 0; i < 80 && !tracker.client; i++)
    drain_main_loop_ms (25);
  g_assert_nonnull (tracker.client);
  client = tracker.client;

  object = g_dbus_object_manager_get_object (G_DBUS_OBJECT_MANAGER (client),
                                             "/org/gnome/Mutter/IdleMonitor/Core");
  g_assert_true (PHOSH_IDLE_DBUS_IS_OBJECT (object));
  proxy = phosh_idle_dbus_object_get_idle_monitor (PHOSH_IDLE_DBUS_OBJECT (object));
  g_assert_true (G_IS_DBUS_PROXY (proxy));

  g_signal_connect (proxy, "watch-fired", G_CALLBACK (on_idle_watch_fired), &tracker);
  phosh_idle_dbus_idle_monitor_call_add_idle_watch (
    proxy, 250, NULL, on_add_idle_watch_done, &tracker);
  for (int i = 0; i < 80 && !tracker.add_done; i++)
    drain_main_loop_ms (25);
  g_assert_true (tracker.add_done);
  g_assert_cmpuint (tracker.watch_id, >, 0);

  for (int i = 0; i < 80 && tracker.fired_count < 1; i++)
    drain_main_loop_ms (25);
  g_assert_cmpuint (tracker.fired_count, ==, 1);

  /* Blank via power save mode (simulating idle screensaver activation) */
  phosh_shell_enable_power_save (shell, TRUE);
  for (int i = 0; i < 40 && phosh_monitor_get_power_save_mode (primary) != PHOSH_MONITOR_POWER_SAVE_MODE_OFF; i++)
    drain_main_loop_ms (25);
  g_assert_cmpint (phosh_monitor_get_power_save_mode (primary), ==, PHOSH_MONITOR_POWER_SAVE_MODE_OFF);
  g_object_get (ss, "active", &active, NULL);
  g_assert_true (active);

  /* Unblank without wl_seat input (e.g. DisplayConfig PowerSaveMode=0 / ScreenSaver.SetActive(false)) */
  phosh_shell_enable_power_save (shell, FALSE);
  for (int i = 0; i < 40 && phosh_monitor_get_power_save_mode (primary) != PHOSH_MONITOR_POWER_SAVE_MODE_ON; i++)
    drain_main_loop_ms (25);
  g_assert_cmpint (phosh_monitor_get_power_save_mode (primary), ==, PHOSH_MONITOR_POWER_SAVE_MODE_ON);
  g_object_get (ss, "active", &active, NULL);
  g_assert_false (active);

  /* Idle watch must re-arm on unblank and fire again after the interval */
  for (int i = 0; i < 80 && tracker.fired_count < 2; i++)
    drain_main_loop_ms (25);
  g_assert_cmpuint (tracker.fired_count, ==, 2);

  phosh_idle_dbus_idle_monitor_call_remove_watch (
    proxy, tracker.watch_id, NULL, on_remove_idle_watch_done, &tracker);
  for (int i = 0; i < 80 && !tracker.remove_done; i++)
    drain_main_loop_ms (25);
  g_assert_true (tracker.remove_done);

  g_log_set_always_fatal (flags);

  g_assert_finalize_object (shell);
  drain_main_loop_ms (20);
}

int
main (int argc, char *argv[])
{
  g_autoptr (PhoshWallClock) wall_clock = phosh_wall_clock_new ();

  g_test_init (&argc, &argv, NULL);
  phosh_wall_clock_set_default (wall_clock);

  g_test_add ("/phosh/screen-saver-manager/power-button-wake",
              PhoshTestCompositorFixture,
              NULL,
              compositor_setup,
              test_power_button_wake_and_long_press,
              compositor_teardown);
  g_test_add ("/phosh/screen-saver-manager/idle-timers-reset-on-unblank",
              PhoshTestCompositorFixture,
              NULL,
              compositor_setup,
              test_idle_timers_reset_on_unblank,
              compositor_teardown);

  return g_test_run ();
}
