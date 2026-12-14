/*
 * Copyright (C) 2021 Purism SPC
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Author: Guido Günther <agx@sigxcpu.org>
 */

#include "phosh-screenshot-dbus.h"
#include "shell-priv.h"

#include "testlib-full-shell.h"

#define BUS_NAME "org.gnome.Shell.Screenshot"
#define OBJECT_PATH "/org/gnome/Shell/Screenshot"

#define POP_TIMEOUT 50000000

typedef struct {
  GAsyncQueue *done;
  gboolean ret;
} TakeScreenshotData;


static gboolean
take_screenshot_on_shell_thread (gpointer user_data)
{
  TakeScreenshotData *data = user_data;
  PhoshScreenshotManager *mgr = phosh_shell_get_screenshot_manager (phosh_shell_get_default ());

  data->ret = phosh_screenshot_manager_take_screenshot (mgr, NULL, NULL, FALSE, FALSE);
  g_async_queue_push (data->done, GINT_TO_POINTER (1));
  return G_SOURCE_REMOVE;
}


static char *
build_thumbnail_path (const char *path)
{
  g_autoptr (GError) err = NULL;
  g_autofree char *uri = g_filename_to_uri (path, NULL, &err);
  g_autofree char *digest = NULL;
  g_autofree char *name = NULL;

  g_assert_no_error (err);
  digest = g_compute_checksum_for_string (G_CHECKSUM_MD5, uri, -1);
  name = g_strconcat (digest, ".png", NULL);
  return g_build_filename (g_get_user_cache_dir (), "thumbnails", "normal", name, NULL);
}


static void
wait_for_valid_thumbnail (const char *thumb_path)
{
  gint64 deadline = g_get_monotonic_time () + 5 * G_USEC_PER_SEC;

  while (g_get_monotonic_time () < deadline) {
    if (gdk_pixbuf_get_file_info (thumb_path, NULL, NULL) != NULL)
      return;
    g_usleep (20000);
  }

  g_assert_nonnull (gdk_pixbuf_get_file_info (thumb_path, NULL, NULL));
}


static void
test_phosh_screenshot_png (PhoshTestFullShellFixture *fixture, gconstpointer unused)
{
  g_autoptr (GError) err = NULL;
  g_autoptr (PhoshDBusScreenshot) proxy = NULL;
  g_autofree char *used_name = NULL;
  g_autofree char *dirname = NULL;
  g_autofree char *filename = NULL;
  g_autofree char *path = NULL;
  g_autofree char *thumb_path = NULL;
  gboolean success1, success2;

  dirname = g_build_filename (TEST_OUTPUT_DIR, __func__, NULL);
  filename = g_strdup_printf ("screenshot-%d.png", g_test_rand_int ());
  path = g_build_filename (dirname, filename, NULL);
  thumb_path = build_thumbnail_path (path);
  g_assert_cmpint (g_mkdir_with_parents (dirname, 0755), ==, 0);

  /* Wait until comp/shell are up */
  g_assert_nonnull (g_async_queue_timeout_pop (fixture->queue, POP_TIMEOUT));

  proxy = phosh_dbus_screenshot_proxy_new_for_bus_sync (G_BUS_TYPE_SESSION,
                                                        G_DBUS_PROXY_FLAGS_NONE,
                                                        BUS_NAME,
                                                        OBJECT_PATH,
                                                        NULL,
                                                        &err);
  g_assert_no_error (err);
  g_assert_true (PHOSH_DBUS_IS_SCREENSHOT_PROXY (proxy));

  success1 = phosh_dbus_screenshot_call_screenshot_sync (proxy,
                                                         FALSE,
                                                         TRUE,
                                                         path,
                                                         &success2,
                                                         &used_name,
                                                         NULL,
                                                         &err);

  g_assert_no_error (err);
  g_assert_true (success1);
  g_assert_true (success2);
  g_assert_cmpstr (used_name, ==, path);
  g_test_message ("Screenshot at %s", used_name);
  g_assert_true (g_file_test (used_name, G_FILE_TEST_EXISTS));
  wait_for_valid_thumbnail (thumb_path);

  success1 = phosh_dbus_screenshot_call_screenshot_sync (proxy,
                                                         FALSE,
                                                         TRUE,
                                                         path,
                                                         &success2,
                                                         &used_name,
                                                         NULL,
                                                         &err);

  g_assert_no_error (err);
  g_assert_true (success1);
  /* 2nd screenshot with identical file name fails */
  g_assert_false (success2);

  g_assert_cmpint (unlink (path), ==, 0);

  /* Out-of-bounds area fails cleanly without wedging subsequent screenshots */
  success1 = phosh_dbus_screenshot_call_screenshot_area_sync (proxy,
                                                              100000,
                                                              100000,
                                                              100,
                                                              100,
                                                              FALSE,
                                                              path,
                                                              &success2,
                                                              &used_name,
                                                              NULL,
                                                              &err);
  g_assert_no_error (err);
  g_assert_true (success1);
  g_assert_false (success2);
  g_clear_pointer (&used_name, g_free);

  /* Reusing the same path replaces the cached thumbnail instead of failing with G_IO_ERROR_EXISTS */
  g_assert_true (g_file_set_contents (thumb_path, "stale", 5, &err));
  g_assert_no_error (err);

  success1 = phosh_dbus_screenshot_call_screenshot_sync (proxy,
                                                         FALSE,
                                                         FALSE,
                                                         path,
                                                         &success2,
                                                         &used_name,
                                                         NULL,
                                                         &err);
  g_assert_no_error (err);
  g_assert_true (success1);
  g_assert_true (success2);
  g_assert_true (g_file_test (used_name, G_FILE_TEST_EXISTS));
  wait_for_valid_thumbnail (thumb_path);
  g_assert_cmpint (unlink (path), ==, 0);
  g_assert_cmpint (unlink (thumb_path), ==, 0);

  /* Internal capture creates XDG_DATA_HOME/recently-used.xbel when absent */
  {
    g_autofree char *recent = g_build_filename (g_get_user_data_dir (), "recently-used.xbel", NULL);
    g_auto (GStrv) uris = NULL;
    gsize n_uris = 0;
    g_autofree char *saved_path = NULL;
    g_autoptr (GBookmarkFile) bookmarks = g_bookmark_file_new ();
    TakeScreenshotData data = {
      .done = g_async_queue_new (),
      .ret = FALSE,
    };
    gint64 deadline = g_get_monotonic_time () + 5 * G_USEC_PER_SEC;

    unlink (recent);
    g_idle_add (take_screenshot_on_shell_thread, &data);
    g_assert_nonnull (g_async_queue_timeout_pop (data.done, POP_TIMEOUT));
    g_async_queue_unref (data.done);
    g_assert_true (data.ret);
    while (!g_file_test (recent, G_FILE_TEST_EXISTS) && g_get_monotonic_time () < deadline)
      g_usleep (20000);
    g_assert_true (g_file_test (recent, G_FILE_TEST_EXISTS));
    g_assert_true (g_bookmark_file_load_from_file (bookmarks, recent, &err));
    g_assert_no_error (err);
    uris = g_bookmark_file_get_uris (bookmarks, &n_uris);
    g_assert_cmpuint (n_uris, ==, 1);
    saved_path = g_filename_from_uri (uris[0], NULL, &err);
    g_assert_no_error (err);
    g_assert_true (g_file_test (saved_path, G_FILE_TEST_EXISTS));
    g_assert_cmpint (unlink (saved_path), ==, 0);
    g_assert_cmpint (unlink (recent), ==, 0);
  }
}


int
main (int argc, char *argv[])
{
  g_autoptr (PhoshTestFullShellFixtureCfg) cfg = NULL;

  g_autofree char *env_dir = g_build_filename (TEST_OUTPUT_DIR, "test_phosh_screenshot_env", NULL);
  g_autofree char *data_dir = g_build_filename (env_dir, "data", NULL);
  g_autofree char *cache_dir = g_build_filename (env_dir, "cache", NULL);
  g_autofree char *config_dir = g_build_filename (env_dir, "config", NULL);

  g_setenv ("HOME", env_dir, TRUE);
  g_setenv ("XDG_DATA_HOME", data_dir, TRUE);
  g_setenv ("XDG_CACHE_HOME", cache_dir, TRUE);
  g_setenv ("XDG_CONFIG_HOME", config_dir, TRUE);
  g_test_init (&argc, &argv, NULL);

  cfg = phosh_test_full_shell_fixture_cfg_new ("phosh-screenshot-manager");

  PHOSH_FULL_SHELL_TEST_ADD ("/phosh/dbus/screenshot-manager/png", cfg, test_phosh_screenshot_png);

  return g_test_run ();
}
