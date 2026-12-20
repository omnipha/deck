/*
 * Copyright (C) 2021 Purism SPC
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Author: Guido Günther <agx@sigxcpu.org>
 */

#include "testlib-compositor.h"

#include "shell-priv.h"
#include "background-manager.h"
#include "layout-manager.h"
#include "phosh-wayland.h"
#include "toplevel-thumbnail.h"
#include "wall-clock.h"

#include <gdk/gdkwayland.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <gmobile.h>
#include <handy.h>


static void
compositor_setup (PhoshTestCompositorFixture *fixture, gconstpointer unused)
{
  g_setenv ("WLR_HEADLESS_OUTPUTS", "1", TRUE);

  phosh_test_compositor_setup (fixture, NULL);
}


static void
compositor_setup_dualhead (PhoshTestCompositorFixture *fixture, gconstpointer unused)
{
  g_setenv ("WLR_HEADLESS_OUTPUTS", "2", TRUE);

  phosh_test_compositor_setup (fixture, NULL);
}


static void
compositor_teardown (PhoshTestCompositorFixture *fixture, gconstpointer unused)
{
  phosh_test_compositor_teardown (fixture, NULL);
  g_unsetenv("WLR_HEADLESS_OUTPUTS");
}


static gboolean
on_idle (gpointer data)
{
  gtk_main_quit ();

  *(gboolean*)data = TRUE;

  return G_SOURCE_REMOVE;
}


/**
 * phosh_test_get_shell:
 * @saved_flags: Current logging flags
 *
 * Returns:(transfer full): A new shell object
 */
static PhoshShell *
phosh_test_get_shell (GLogLevelFlags *saved_flags)
{
  PhoshShell *shell;
  GLogLevelFlags flags;

  gtk_init (NULL, NULL);
  hdy_init ();

  g_log_writer_default_set_debug_domains ((const char * const[]){ "all", NULL });

  /* Drop warnings from the fatal log mask since there's plenty
   * when running without recommended DBus services */
  flags = g_log_set_always_fatal (0);
  g_log_set_always_fatal (flags & ~G_LOG_LEVEL_WARNING);

  shell = phosh_shell_new ();
  g_assert_true (PHOSH_IS_SHELL (shell));

  g_assert_false (phosh_shell_get_locked (shell));
  g_assert_false (phosh_shell_is_startup_finished (shell));
  g_assert_true (PHOSH_IS_MONITOR (phosh_shell_get_primary_monitor (shell)));

  if (saved_flags)
    *saved_flags = flags;

  return shell;
}


/**
 * phosh_test_drain_events:
 *
 * Start a new default main loop and drain events. This can
 * be useful to detect lingering async handlers.
 */
static void
phosh_test_drain_events (void)
{
  GMainLoop *loop;

  /* Process all pending events to spot missing cleanups */
  loop = g_main_loop_new (NULL, FALSE);
  while (g_main_context_pending (NULL))
    g_main_context_iteration (NULL, FALSE);
  g_main_loop_unref (loop);
}


static void
on_shell_ready (PhoshShell *shell, gboolean *ready)
{
  *ready = TRUE;
}


static void
test_shell_new (PhoshTestCompositorFixture *fixture, gconstpointer unused)
{
  PhoshShell *shell;
  PhoshMonitorManager *mm;
  GLogLevelFlags flags;
  gboolean success;
  gboolean ready = FALSE;

  shell = phosh_test_get_shell (&flags);
  phosh_shell_set_default (shell);

  g_signal_connect (shell, "ready", G_CALLBACK (on_shell_ready), &ready);

  mm = phosh_shell_get_monitor_manager (shell);
  g_assert_cmpint (phosh_monitor_manager_get_num_monitors (mm), ==, 1);

  g_idle_add (on_idle, &success);
  gtk_main ();

  /* No warnings allowed from here on */
  g_log_set_always_fatal (flags);

  g_assert_true (ready);
  g_assert_true (success);

  g_debug ("Finalizing shell");
  g_assert_finalize_object (shell);

  phosh_test_drain_events ();
}


static void
test_shell_new_two_outputs (PhoshTestCompositorFixture *fixture, gconstpointer unused)
{
  PhoshShell *shell;
  PhoshMonitorManager *mm;
  PhoshBackgroundManager *bm;
  g_autoptr (GList) bgs = NULL;
  GLogLevelFlags flags;
  gboolean success;

  shell = phosh_test_get_shell (&flags);
  phosh_shell_set_default (shell);

  mm = phosh_shell_get_monitor_manager (shell);
  g_assert_cmpint (phosh_monitor_manager_get_num_monitors (mm), ==, 2);

  /* Process events to startup shell */
  while (g_main_context_pending (NULL))
    g_main_context_iteration (NULL, FALSE);

  g_idle_add (on_idle, &success);
  gtk_main ();

  g_log_set_always_fatal (flags);
  g_assert_true (success);

  bm = phosh_shell_get_background_manager (shell);
  bgs = phosh_background_manager_get_backgrounds (bm);
  g_assert_cmpint (g_list_length (bgs), ==, 2);

  g_assert_finalize_object (shell);

  phosh_test_drain_events ();
}


static void
test_shell_external_display_panel (PhoshTestCompositorFixture *fixture, gconstpointer unused)
{
  g_autoptr (GError) err = NULL;
  g_autofree char *tmp_dir = NULL;
  g_autofree char *panel_dir = NULL;
  g_autofree char *panel_path = NULL;
  g_autofree char *prev_data_home = g_strdup (g_getenv ("XDG_DATA_HOME"));
  PhoshShell *shell;
  PhoshLayoutManager *lm;
  GLogLevelFlags flags;
  guint network_shift = 0, indicators_shift = 0, settings_shift = 0;
  gboolean success;

  tmp_dir = g_dir_make_tmp ("phosh-panel-XXXXXX", &err);
  g_assert_no_error (err);

  panel_dir = g_build_filename (tmp_dir, "gmobile", "display-panels", NULL);
  g_assert_cmpint (g_mkdir_with_parents (panel_dir, 0755), ==, 0);

  panel_path = g_build_filename (panel_dir, "omnipha,test-cutout.json", NULL);
  g_file_set_contents (panel_path,
                       "{\n"
                       "  \"name\": \"Test Cutout\",\n"
                       "  \"x-res\": 720,\n"
                       "  \"y-res\": 1440,\n"
                       "  \"border-radius\": 60,\n"
                       "  \"width\": 70,\n"
                       "  \"height\": 140,\n"
                       "  \"cutouts\": [\n"
                       "    {\n"
                       "      \"name\": \"camera-pill\",\n"
                       "      \"path\": \"M 580,20 L 690,20 L 690,64 L 580,64 Z\"\n"
                       "    }\n"
                       "  ]\n"
                       "}\n",
                       -1,
                       &err);
  g_assert_no_error (err);

  g_setenv ("XDG_DATA_HOME", tmp_dir, TRUE);
  g_setenv ("GMOBILE_DT_COMPATIBLES", "omnipha,test-cutout", TRUE);
  g_setenv ("PHOSH_DEBUG", "fake-builtin", TRUE);

  shell = phosh_test_get_shell (&flags);
  phosh_shell_set_default (shell);

  g_idle_add (on_idle, &success);
  gtk_main ();

  g_log_set_always_fatal (flags);
  g_assert_true (success);

  lm = phosh_shell_get_layout_manager (shell);
  g_assert_true (PHOSH_IS_LAYOUT_MANAGER (lm));
  phosh_layout_manager_get_box_shifts (lm, &network_shift, &indicators_shift, &settings_shift);
  g_assert_cmpuint (indicators_shift, >, network_shift);
  g_assert_cmpuint (indicators_shift, >=, 70);
  g_assert_cmpuint (phosh_layout_manager_get_clock_box_shift (lm), >=, 30);

  g_assert_finalize_object (shell);
  phosh_test_drain_events ();

  g_unsetenv ("PHOSH_DEBUG");
  g_unsetenv ("GMOBILE_DT_COMPATIBLES");
  if (prev_data_home)
    g_setenv ("XDG_DATA_HOME", prev_data_home, TRUE);
  else
    g_unsetenv ("XDG_DATA_HOME");

  g_unlink (panel_path);
  g_rmdir (panel_dir);
  {
    g_autofree char *gmobile_dir = g_build_filename (tmp_dir, "gmobile", NULL);
    g_rmdir (gmobile_dir);
  }
  g_rmdir (tmp_dir);
}


typedef struct _OutputHead {
  struct zwlr_output_head_v1 *wlr_head;
  struct zwlr_output_mode_v1 *preferred_mode;
  struct zwlr_output_mode_v1 *current_mode;
  gboolean                    enabled;
  GPtrArray                  *modes;
} OutputHead;

typedef struct _OutputController {
  struct wl_display           *display;
  struct wl_registry          *registry;
  struct zwlr_output_manager_v1 *manager;
  GPtrArray                   *heads;
  uint32_t                     serial;
  gboolean                     done;
  gboolean                     config_done;
  gboolean                     config_ok;
} OutputController;


static void
output_mode_handle_size (void *data, struct zwlr_output_mode_v1 *mode, int32_t w, int32_t h)
{
}


static void
output_mode_handle_refresh (void *data, struct zwlr_output_mode_v1 *mode, int32_t refresh)
{
}


static void
output_mode_handle_preferred (void *data, struct zwlr_output_mode_v1 *mode)
{
  OutputHead *head = data;

  head->preferred_mode = mode;
}


static void
output_mode_handle_finished (void *data, struct zwlr_output_mode_v1 *mode)
{
  OutputHead *head = data;

  if (head->preferred_mode == mode)
    head->preferred_mode = NULL;
  if (head->current_mode == mode)
    head->current_mode = NULL;
  g_ptr_array_remove (head->modes, mode);
  zwlr_output_mode_v1_destroy (mode);
}


static const struct zwlr_output_mode_v1_listener output_mode_listener = {
  .size = output_mode_handle_size,
  .refresh = output_mode_handle_refresh,
  .preferred = output_mode_handle_preferred,
  .finished = output_mode_handle_finished,
};


static void
output_head_free (gpointer data)
{
  OutputHead *head = data;

  g_clear_pointer (&head->modes, g_ptr_array_unref);
  g_clear_pointer (&head->wlr_head, zwlr_output_head_v1_destroy);
  g_free (head);
}


static void
output_head_handle_name (void *data, struct zwlr_output_head_v1 *h, const char *name)
{
}


static void
output_head_handle_description (void *data, struct zwlr_output_head_v1 *h, const char *desc)
{
}


static void
output_head_handle_physical_size (void *data, struct zwlr_output_head_v1 *h, int32_t w, int32_t h_mm)
{
}


static void
output_head_handle_mode (void *data, struct zwlr_output_head_v1 *h, struct zwlr_output_mode_v1 *mode)
{
  OutputHead *head = data;

  g_ptr_array_add (head->modes, mode);
  zwlr_output_mode_v1_add_listener (mode, &output_mode_listener, head);
}


static void
output_head_handle_enabled (void *data, struct zwlr_output_head_v1 *h, int32_t enabled)
{
  OutputHead *head = data;

  head->enabled = !!enabled;
}


static void
output_head_handle_current_mode (void *data, struct zwlr_output_head_v1 *h, struct zwlr_output_mode_v1 *mode)
{
  OutputHead *head = data;

  head->current_mode = mode;
}


static void
output_head_handle_position (void *data, struct zwlr_output_head_v1 *h, int32_t x, int32_t y)
{
}


static void
output_head_handle_transform (void *data, struct zwlr_output_head_v1 *h, int32_t transform)
{
}


static void
output_head_handle_scale (void *data, struct zwlr_output_head_v1 *h, wl_fixed_t scale)
{
}


static void
output_head_handle_make (void *data, struct zwlr_output_head_v1 *h, const char *make)
{
}


static void
output_head_handle_model (void *data, struct zwlr_output_head_v1 *h, const char *model)
{
}


static void
output_head_handle_serial_number (void *data, struct zwlr_output_head_v1 *h, const char *serial)
{
}


static void
output_head_handle_finished (void *data, struct zwlr_output_head_v1 *h)
{
  /* Destroyed via output_head_free on controller cleanup */
}


static const struct zwlr_output_head_v1_listener output_head_listener = {
  .name = output_head_handle_name,
  .description = output_head_handle_description,
  .physical_size = output_head_handle_physical_size,
  .mode = output_head_handle_mode,
  .enabled = output_head_handle_enabled,
  .current_mode = output_head_handle_current_mode,
  .position = output_head_handle_position,
  .transform = output_head_handle_transform,
  .scale = output_head_handle_scale,
  .make = output_head_handle_make,
  .model = output_head_handle_model,
  .serial_number = output_head_handle_serial_number,
  .finished = output_head_handle_finished,
};


static void
output_manager_handle_head (void                        *data,
                            struct zwlr_output_manager_v1 *manager,
                            struct zwlr_output_head_v1    *wlr_head)
{
  OutputController *ctl = data;
  OutputHead *head = g_new0 (OutputHead, 1);

  head->wlr_head = wlr_head;
  head->modes = g_ptr_array_new_with_free_func ((GDestroyNotify)zwlr_output_mode_v1_destroy);
  g_ptr_array_add (ctl->heads, head);
  zwlr_output_head_v1_add_listener (wlr_head, &output_head_listener, head);
}


static void
output_manager_handle_done (void                        *data,
                            struct zwlr_output_manager_v1 *manager,
                            uint32_t                       serial)
{
  OutputController *ctl = data;

  ctl->serial = serial;
  ctl->done = TRUE;
}


static void
output_manager_handle_finished (void *data, struct zwlr_output_manager_v1 *manager)
{
}


static const struct zwlr_output_manager_v1_listener output_manager_listener = {
  .head = output_manager_handle_head,
  .done = output_manager_handle_done,
  .finished = output_manager_handle_finished,
};


static void
output_config_handle_succeeded (void *data, struct zwlr_output_configuration_v1 *config)
{
  OutputController *ctl = data;

  ctl->config_done = TRUE;
  ctl->config_ok = TRUE;
  zwlr_output_configuration_v1_destroy (config);
}


static void
output_config_handle_failed (void *data, struct zwlr_output_configuration_v1 *config)
{
  OutputController *ctl = data;

  ctl->config_done = TRUE;
  ctl->config_ok = FALSE;
  zwlr_output_configuration_v1_destroy (config);
}


static void
output_config_handle_cancelled (void *data, struct zwlr_output_configuration_v1 *config)
{
  OutputController *ctl = data;

  ctl->config_done = TRUE;
  ctl->config_ok = FALSE;
  zwlr_output_configuration_v1_destroy (config);
}


static const struct zwlr_output_configuration_v1_listener output_config_listener = {
  .succeeded = output_config_handle_succeeded,
  .failed = output_config_handle_failed,
  .cancelled = output_config_handle_cancelled,
};


static void
registry_handle_global (void               *data,
                        struct wl_registry *registry,
                        uint32_t            name,
                        const char         *interface,
                        uint32_t            version)
{
  OutputController *ctl = data;

  if (g_strcmp0 (interface, zwlr_output_manager_v1_interface.name) == 0) {
    ctl->manager = wl_registry_bind (registry,
                                     name,
                                     &zwlr_output_manager_v1_interface,
                                     MIN (version, 2));
    zwlr_output_manager_v1_add_listener (ctl->manager, &output_manager_listener, ctl);
  }
}


static void
registry_handle_global_remove (void *data, struct wl_registry *registry, uint32_t name)
{
}


static const struct wl_registry_listener test_registry_listener = {
  .global = registry_handle_global,
  .global_remove = registry_handle_global_remove,
};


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
apply_all_heads_enabled_with_settle (OutputController *ctl, gboolean enabled, guint settle_ms)
{
  struct zwlr_output_configuration_v1 *config;

  ctl->config_done = FALSE;
  ctl->config_ok = FALSE;
  config = zwlr_output_manager_v1_create_configuration (ctl->manager, ctl->serial);
  zwlr_output_configuration_v1_add_listener (config, &output_config_listener, ctl);

  for (guint i = 0; i < ctl->heads->len; i++) {
    OutputHead *head = g_ptr_array_index (ctl->heads, i);

    if (enabled) {
      struct zwlr_output_configuration_head_v1 *ch;
      struct zwlr_output_mode_v1 *mode = head->preferred_mode;

      if (!mode && head->modes->len > 0)
        mode = g_ptr_array_index (head->modes, 0);
      g_assert_nonnull (mode);
      ch = zwlr_output_configuration_v1_enable_head (config, head->wlr_head);
      zwlr_output_configuration_head_v1_set_mode (ch, mode);
    } else {
      zwlr_output_configuration_v1_disable_head (config, head->wlr_head);
    }
  }

  zwlr_output_configuration_v1_apply (config);
  wl_display_roundtrip (ctl->display);
  for (int i = 0; i < 40 && !ctl->config_done; i++)
    drain_main_loop_ms (25);
  g_assert_true (ctl->config_done);
  g_assert_true (ctl->config_ok);
  if (settle_ms > 0)
    drain_main_loop_ms (settle_ms);
}


static void
apply_all_heads_enabled (OutputController *ctl, gboolean enabled)
{
  apply_all_heads_enabled_with_settle (ctl, enabled, 100);
}


static void
run_rapid_output_toggle_test (guint expected_monitors)
{
  /* Sweep post-enable pump durations so disable lands at different points in
   * monitor configure / layer-surface map roundtrips while keeping test runtime
   * well under Meson's default 30 s timeout under emulation. */
  const guint enable_delays_ms[] = { 0, 50, 200, 320 };
  PhoshShell *shell;
  PhoshMonitorManager *mm;
  OutputController ctl = { 0 };
  GLogLevelFlags flags;
  gboolean success = FALSE;

  shell = phosh_test_get_shell (&flags);
  phosh_shell_set_default (shell);

  mm = phosh_shell_get_monitor_manager (shell);
  g_assert_cmpuint (phosh_monitor_manager_get_num_monitors (mm), ==, expected_monitors);

  g_idle_add (on_idle, &success);
  gtk_main ();
  g_assert_true (success);

  /* Keep warnings non-fatal (chroot lacks optional icon/background assets),
   * while Gdk/GLib criticals and aborts (gdk_monitor_get_workarea, handler_unref_R)
   * fail the test immediately. */
  g_log_set_always_fatal (flags & ~G_LOG_LEVEL_WARNING);

  ctl.heads = g_ptr_array_new_with_free_func (output_head_free);
  ctl.display = wl_display_connect (NULL);
  g_assert_nonnull (ctl.display);
  ctl.registry = wl_display_get_registry (ctl.display);
  wl_registry_add_listener (ctl.registry, &test_registry_listener, &ctl);
  wl_display_roundtrip (ctl.display);
  g_assert_nonnull (ctl.manager);
  wl_display_roundtrip (ctl.display);
  g_assert_true (ctl.done);
  g_assert_cmpuint (ctl.heads->len, ==, expected_monitors);

  /* Exercise unlocked shell (home drag-surface mapped) matching --unlocked */
  phosh_shell_set_locked (shell, FALSE);
  drain_main_loop_ms (100);

  for (guint cycle = 0; cycle < G_N_ELEMENTS (enable_delays_ms); cycle++) {
    apply_all_heads_enabled_with_settle (&ctl, FALSE, 0);
    apply_all_heads_enabled_with_settle (&ctl, TRUE, enable_delays_ms[cycle]);
  }

  /* Settle cleanly and confirm the shell still sees all outputs active */
  drain_main_loop_ms (200);
  g_assert_cmpuint (phosh_monitor_manager_get_num_monitors (mm), ==, expected_monitors);

  g_log_set_always_fatal (flags);

  g_clear_pointer (&ctl.heads, g_ptr_array_unref);
  g_clear_pointer (&ctl.manager, zwlr_output_manager_v1_destroy);
  g_clear_pointer (&ctl.registry, wl_registry_destroy);
  g_clear_pointer (&ctl.display, wl_display_disconnect);

  g_assert_finalize_object (shell);
  phosh_test_drain_events ();
}


static void
test_shell_singlehead_rapid_toggle (PhoshTestCompositorFixture *fixture, gconstpointer unused)
{
  run_rapid_output_toggle_test (1);
}


static void
test_shell_dualhead_rapid_toggle (PhoshTestCompositorFixture *fixture, gconstpointer unused)
{
  run_rapid_output_toggle_test (2);
}


static void
test_shell_dualhead_toggle_all_outputs (PhoshTestCompositorFixture *fixture, gconstpointer unused)
{
  PhoshShell *shell;
  PhoshMonitorManager *mm;
  OutputController ctl = { 0 };
  GLogLevelFlags flags;
  gboolean success = FALSE;

  shell = phosh_test_get_shell (&flags);
  phosh_shell_set_default (shell);

  mm = phosh_shell_get_monitor_manager (shell);
  g_assert_cmpint (phosh_monitor_manager_get_num_monitors (mm), ==, 2);

  g_idle_add (on_idle, &success);
  gtk_main ();
  g_assert_true (success);

  /* Any critical from here on (re-entrant layer_surface_closed, drag_surface,
   * dangling panel/shield UAF) must fail the test cleanly. Keep warnings non-fatal
   * while panels recreate across monitor toggles since chroot lacks optional
   * icon/background assets. */
  g_log_set_always_fatal (flags & ~G_LOG_LEVEL_WARNING);

  ctl.heads = g_ptr_array_new_with_free_func (output_head_free);
  ctl.display = wl_display_connect (NULL);
  g_assert_nonnull (ctl.display);
  ctl.registry = wl_display_get_registry (ctl.display);
  wl_registry_add_listener (ctl.registry, &test_registry_listener, &ctl);
  wl_display_roundtrip (ctl.display);
  g_assert_nonnull (ctl.manager);
  wl_display_roundtrip (ctl.display);
  g_assert_true (ctl.done);
  g_assert_cmpuint (ctl.heads->len, ==, 2);

  for (int cycle = 0; cycle < 2; cycle++) {
    apply_all_heads_enabled (&ctl, FALSE);
    g_assert_cmpuint (phosh_monitor_manager_get_num_monitors (mm), ==, 0);

    apply_all_heads_enabled (&ctl, TRUE);
    g_assert_cmpuint (phosh_monitor_manager_get_num_monitors (mm), ==, 2);
  }

  g_log_set_always_fatal (flags);

  g_clear_pointer (&ctl.heads, g_ptr_array_unref);
  g_clear_pointer (&ctl.manager, zwlr_output_manager_v1_destroy);
  g_clear_pointer (&ctl.registry, wl_registry_destroy);
  g_clear_pointer (&ctl.display, wl_display_disconnect);

  g_assert_finalize_object (shell);
  phosh_test_drain_events ();
}


static void
test_shell_p3s_display_panel_profile (PhoshTestCompositorFixture *fixture, gconstpointer unused)
{
  g_autoptr (GError) err = NULL;
  g_autofree char *panel_path = NULL;
  g_autofree char *data = NULL;
  g_autoptr (GmDisplayPanel) panel = NULL;
  GListModel *cutouts;
  g_autoptr (GmCutout) cutout = NULL;
  const GmRect *bounds;
  PhoshShell *shell;
  PhoshMonitor *monitor;
  GLogLevelFlags flags;
  gboolean success;
  char *orig_name;
  PhoshMonitorConnectorType orig_type;

  panel_path = g_build_filename (TEST_DATA_DIR, "..", "..", "data",
                                 "gmobile", "display-panels", "samsung,p3s.json", NULL);
  g_assert_true (g_file_get_contents (panel_path, &data, NULL, &err));
  g_assert_no_error (err);

  panel = gm_display_panel_new_from_data (data, &err);
  g_assert_no_error (err);
  g_assert_nonnull (panel);
  g_assert_cmpint (gm_display_panel_get_x_res (panel), ==, 1440);
  g_assert_cmpint (gm_display_panel_get_y_res (panel), ==, 3200);
  g_assert_cmpint (gm_display_panel_get_border_radius (panel), ==, 168);

  cutouts = gm_display_panel_get_cutouts (panel);
  g_assert_cmpuint (g_list_model_get_n_items (cutouts), ==, 1);
  cutout = g_list_model_get_item (cutouts, 0);
  bounds = gm_cutout_get_bounds (cutout);
  g_assert_cmpint (bounds->x, ==, 672);
  g_assert_cmpint (bounds->y, ==, 16);
  g_assert_cmpint (bounds->width, ==, 96);
  g_assert_cmpint (bounds->height, ==, 96);

  shell = phosh_test_get_shell (&flags);
  phosh_shell_set_default (shell);
  g_idle_add (on_idle, &success);
  gtk_main ();
  g_log_set_always_fatal (flags);
  g_assert_true (success);

  monitor = phosh_shell_get_primary_monitor (shell);
  g_assert_nonnull (monitor);
  orig_name = monitor->name;
  orig_type = monitor->conn_type;

  monitor->name = "Unknown-1";
  monitor->conn_type = phosh_monitor_connector_type_from_name ("Unknown-1");
  g_assert_true (phosh_monitor_is_builtin (monitor));

  monitor->name = "DP-1";
  monitor->conn_type = phosh_monitor_connector_type_from_name ("DP-1");
  g_assert_false (phosh_monitor_is_builtin (monitor));

  monitor->name = "DSI-1";
  monitor->conn_type = phosh_monitor_connector_type_from_name ("DSI-1");
  g_assert_true (phosh_monitor_is_builtin (monitor));

  monitor->name = orig_name;
  monitor->conn_type = orig_type;

  g_assert_finalize_object (shell);
  phosh_test_drain_events ();
}


static gboolean
wait_for_shell_state (PhoshShell          *shell,
                      PhoshShellStateFlags state,
                      gboolean             enabled,
                      guint                timeout_ms)
{
  gint64 deadline = g_get_monotonic_time () + (gint64)timeout_ms * 1000;

  while (g_get_monotonic_time () < deadline) {
    gboolean has_state = (phosh_shell_get_state (shell) & state) != 0;

    if (has_state == enabled)
      return TRUE;
    drain_main_loop_ms (20);
  }
  return ((phosh_shell_get_state (shell) & state) != 0) == enabled;
}


static void
test_shell_idle_home_folded_after_output_toggle (PhoshTestCompositorFixture *fixture,
                                                 gconstpointer               unused)
{
  PhoshShell *shell;
  PhoshMonitorManager *mm;
  OutputController ctl = { 0 };
  GLogLevelFlags flags;
  gboolean success = FALSE;
  g_autoptr (GSettings) settings = NULL;
  g_auto (GStrv) force_adaptive = NULL;
  const char *expected_apps[] = {
    "firefox-esr.desktop",
    "org.gnome.Calendar.desktop",
    "org.gnome.Loupe.desktop",
    "org.gnome.Music.desktop",
    "org.gnome.Totem.desktop",
  };

  settings = g_settings_new ("mobi.phosh.shell");
  force_adaptive = g_settings_get_strv (settings, "force-adaptive");
  for (guint i = 0; i < G_N_ELEMENTS (expected_apps); i++)
    g_assert_true (g_strv_contains ((const char * const *) force_adaptive, expected_apps[i]));

  shell = phosh_test_get_shell (&flags);
  phosh_shell_set_default (shell);

  mm = phosh_shell_get_monitor_manager (shell);
  g_assert_cmpuint (phosh_monitor_manager_get_num_monitors (mm), ==, 1);

  g_idle_add (on_idle, &success);
  gtk_main ();
  g_assert_true (success);

  g_log_set_always_fatal (flags & ~G_LOG_LEVEL_WARNING);

  ctl.heads = g_ptr_array_new_with_free_func (output_head_free);
  ctl.display = wl_display_connect (NULL);
  g_assert_nonnull (ctl.display);
  ctl.registry = wl_display_get_registry (ctl.display);
  wl_registry_add_listener (ctl.registry, &test_registry_listener, &ctl);
  wl_display_roundtrip (ctl.display);
  g_assert_nonnull (ctl.manager);
  wl_display_roundtrip (ctl.display);
  g_assert_true (ctl.done);
  g_assert_cmpuint (ctl.heads->len, ==, 1);

  phosh_shell_set_locked (shell, FALSE);
  drain_main_loop_ms (150);
  g_assert_true ((phosh_shell_get_state (shell) & PHOSH_STATE_OVERVIEW) == 0);

  g_action_group_activate_action (G_ACTION_GROUP (phosh_shell_get_keyboard_events (shell)),
                                  "Super_L", NULL);
  g_assert_true (wait_for_shell_state (shell, PHOSH_STATE_OVERVIEW, TRUE, 3000));

  apply_all_heads_enabled (&ctl, FALSE);
  g_assert_cmpuint (phosh_monitor_manager_get_num_monitors (mm), ==, 0);
  g_assert_true ((phosh_shell_get_state (shell) & PHOSH_STATE_OVERVIEW) == 0);

  apply_all_heads_enabled (&ctl, TRUE);
  drain_main_loop_ms (200);
  g_assert_cmpuint (phosh_monitor_manager_get_num_monitors (mm), ==, 1);
  g_assert_true ((phosh_shell_get_state (shell) & PHOSH_STATE_OVERVIEW) == 0);

  g_action_group_activate_action (G_ACTION_GROUP (phosh_shell_get_keyboard_events (shell)),
                                  "Super_L", NULL);
  g_assert_true (wait_for_shell_state (shell, PHOSH_STATE_OVERVIEW, TRUE, 3000));

  g_log_set_always_fatal (flags);

  g_clear_pointer (&ctl.heads, g_ptr_array_unref);
  g_clear_pointer (&ctl.manager, zwlr_output_manager_v1_destroy);
  g_clear_pointer (&ctl.registry, wl_registry_destroy);
  g_clear_pointer (&ctl.display, wl_display_disconnect);

  g_assert_finalize_object (shell);
  phosh_test_drain_events ();
}


static void
on_test_thumbnail_failed (PhoshToplevelThumbnail *thumbnail, gboolean *failed)
{
  *failed = TRUE;
}


static void
test_shell_toplevel_thumbnail_gone (PhoshTestCompositorFixture *fixture, gconstpointer unused)
{
  PhoshShell *shell;
  PhoshToplevelManager *tm;
  PhoshToplevel *toplevel;
  PhoshToplevelThumbnail *thumbnail;
  GtkWidget *win;
  GLogLevelFlags flags;
  gboolean success = FALSE;
  gboolean failed = FALSE;

  shell = phosh_test_get_shell (&flags);
  phosh_shell_set_default (shell);

  g_idle_add (on_idle, &success);
  gtk_main ();
  g_assert_true (success);

  tm = phosh_shell_get_toplevel_manager (shell);
  win = gtk_window_new (GTK_WINDOW_TOPLEVEL);
  gtk_window_set_default_size (GTK_WINDOW (win), 200, 200);
  gtk_widget_show (win);
  drain_main_loop_ms (200);

  g_assert_cmpuint (phosh_toplevel_manager_get_num_toplevels (tm), >=, 1);
  toplevel = phosh_toplevel_manager_get_toplevel (tm, phosh_toplevel_manager_get_num_toplevels (tm) - 1);
  g_assert_nonnull (toplevel);

  /* Close the window immediately after requesting a thumbnail to exercise screencopy failure */
  thumbnail = phosh_toplevel_thumbnail_new_from_toplevel (toplevel, 100, 100);
  g_assert_nonnull (thumbnail);
  g_signal_connect (thumbnail, "failed", G_CALLBACK (on_test_thumbnail_failed), &failed);
  gtk_widget_destroy (win);
  drain_main_loop_ms (200);

  if (!failed)
    g_assert_true (phosh_thumbnail_is_ready (PHOSH_THUMBNAIL (thumbnail)));
  g_assert_finalize_object (thumbnail);

  g_log_set_always_fatal (flags);
  g_assert_finalize_object (shell);
  phosh_test_drain_events ();
}


int
main (int argc, char *argv[])
{
  g_autoptr (PhoshWallClock) wall_clock = phosh_wall_clock_new ();

  g_test_init (&argc, &argv, NULL);
  phosh_wall_clock_set_default (wall_clock);

  g_test_add ("/phosh/shell/new", PhoshTestCompositorFixture, NULL,
              compositor_setup, test_shell_new, compositor_teardown);
  g_test_add ("/phosh/shell/singlehead-rapid-toggle", PhoshTestCompositorFixture, NULL,
              compositor_setup, test_shell_singlehead_rapid_toggle, compositor_teardown);
  g_test_add ("/phosh/shell/dualhead", PhoshTestCompositorFixture, NULL,
              compositor_setup_dualhead, test_shell_new_two_outputs, compositor_teardown);
  g_test_add ("/phosh/shell/dualhead-toggle-all-outputs", PhoshTestCompositorFixture, NULL,
              compositor_setup_dualhead, test_shell_dualhead_toggle_all_outputs, compositor_teardown);
  g_test_add ("/phosh/shell/dualhead-rapid-toggle", PhoshTestCompositorFixture, NULL,
              compositor_setup_dualhead, test_shell_dualhead_rapid_toggle, compositor_teardown);
  g_test_add ("/phosh/shell/external-display-panel", PhoshTestCompositorFixture, NULL,
              compositor_setup, test_shell_external_display_panel, compositor_teardown);
  g_test_add ("/phosh/shell/p3s-display-panel-profile", PhoshTestCompositorFixture, NULL,
              compositor_setup, test_shell_p3s_display_panel_profile, compositor_teardown);
  g_test_add ("/phosh/shell/idle-home-folded-after-output-toggle", PhoshTestCompositorFixture, NULL,
              compositor_setup, test_shell_idle_home_folded_after_output_toggle, compositor_teardown);
  g_test_add ("/phosh/shell/toplevel-thumbnail-gone", PhoshTestCompositorFixture, NULL,
              compositor_setup, test_shell_toplevel_thumbnail_gone, compositor_teardown);

  return g_test_run ();
}
