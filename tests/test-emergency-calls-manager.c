/*
 * Copyright (C) 2026 Omnipha Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "shell-priv.h"
#include "emergency-calls-manager.h"

#include "testlib-full-shell.h"
#include "calls-emergency-dbus.h"

#define BUS_NAME    "org.gnome.Calls"
#define OBJECT_PATH "/org/gnome/Calls"
#define POP_TIMEOUT 50000000

typedef struct {
  GDBusConnection         *connection;
  PhoshDBusEmergencyCalls *skel;
  guint                    bus_id;
  guint                    export_id;
  guint                    contacts_requests;
  gboolean                 exported;
} DelayedCallsMock;


static gboolean
on_handle_get_emergency_contacts (PhoshDBusEmergencyCalls *interface,
                                  GDBusMethodInvocation   *invocation,
                                  DelayedCallsMock        *mock)
{
  GVariantBuilder builder;

  mock->contacts_requests++;
  g_variant_builder_init (&builder, G_VARIANT_TYPE ("a(ssia{sv})"));
  g_variant_builder_open (&builder, G_VARIANT_TYPE ("(ssia{sv})"));
  g_variant_builder_add (&builder, "s", "112");
  g_variant_builder_add (&builder, "s", "Emergency Services");
  g_variant_builder_add (&builder, "i", 0);
  g_variant_builder_add (&builder, "a{sv}", NULL);
  g_variant_builder_close (&builder);

  phosh_dbus_emergency_calls_complete_get_emergency_contacts (interface,
                                                              invocation,
                                                              g_variant_builder_end (&builder));
  return TRUE;
}


static gboolean
on_export_object (gpointer user_data)
{
  DelayedCallsMock *mock = user_data;
  g_autoptr (GError) err = NULL;

  mock->export_id = 0;
  mock->skel = phosh_dbus_emergency_calls_skeleton_new ();
  g_signal_connect (mock->skel,
                    "handle-get-emergency-contacts",
                    G_CALLBACK (on_handle_get_emergency_contacts),
                    mock);

  g_dbus_interface_skeleton_export (G_DBUS_INTERFACE_SKELETON (mock->skel),
                                    mock->connection,
                                    OBJECT_PATH,
                                    &err);
  g_assert_no_error (err);
  mock->exported = TRUE;
  return G_SOURCE_REMOVE;
}


static void
on_bus_acquired (GDBusConnection *connection,
                 const char      *name,
                 gpointer         user_data)
{
  DelayedCallsMock *mock = user_data;

  mock->connection = g_object_ref (connection);
  /* Simulate gnome-calls claiming org.gnome.Calls before exporting /org/gnome/Calls */
  mock->export_id = g_timeout_add (120, on_export_object, mock);
}


static void
delayed_calls_mock_dispose (DelayedCallsMock *mock)
{
  g_clear_handle_id (&mock->export_id, g_source_remove);
  g_clear_handle_id (&mock->bus_id, g_bus_unown_name);
  if (mock->skel)
    g_dbus_interface_skeleton_unexport (G_DBUS_INTERFACE_SKELETON (mock->skel));
  g_clear_object (&mock->skel);
  g_clear_object (&mock->connection);
  g_free (mock);
}


static void
on_contacts_changed (GListModel *model,
                     guint       position,
                     guint       removed,
                     guint       added,
                     gpointer    user_data)
{
  GMainLoop *loop = user_data;

  /* items-changed fires before on_update_finish() calls set_if_enabled(); defer quit */
  if (added > 0)
    g_idle_add_once ((GSourceOnceFunc) g_main_loop_quit, loop);
}


static gboolean
on_timeout (gpointer unused)
{
  g_assert_not_reached ();
  return G_SOURCE_REMOVE;
}


static void
test_emergency_calls_delayed_export (PhoshTestFullShellFixture *fixture, gconstpointer unused)
{
  g_autoptr (GSettings) settings = NULL;
  g_autoptr (GMainLoop) loop = NULL;
  DelayedCallsMock *mock;
  PhoshShell *shell;
  PhoshEmergencyCallsManager *ecm;
  GListStore *contacts;
  GAction *action;
  gulong items_id;
  guint timeout_id;

  g_assert_nonnull (g_async_queue_timeout_pop (fixture->queue, POP_TIMEOUT));

  settings = g_settings_new ("mobi.phosh.shell.emergency-calls");
  g_settings_set_boolean (settings, "enabled", TRUE);

  shell = phosh_shell_get_default ();
  ecm = phosh_shell_get_emergency_calls_manager (shell);
  g_assert_nonnull (ecm);
  contacts = phosh_emergency_calls_manager_get_list_store (ecm);
  g_assert_cmpuint (g_list_model_get_n_items (G_LIST_MODEL (contacts)), ==, 0);

  loop = g_main_loop_new (NULL, FALSE);
  mock = g_new0 (DelayedCallsMock, 1);
  items_id = g_signal_connect (contacts, "items-changed", G_CALLBACK (on_contacts_changed), loop);
  timeout_id = g_timeout_add_seconds (5, on_timeout, NULL);

  mock->bus_id = g_bus_own_name (G_BUS_TYPE_SESSION,
                                 BUS_NAME,
                                 G_BUS_NAME_OWNER_FLAGS_NONE,
                                 on_bus_acquired,
                                 NULL,
                                 NULL,
                                 mock,
                                 NULL);
  g_assert_cmpuint (mock->bus_id, >, 0);

  g_main_loop_run (loop);

  g_source_remove (timeout_id);
  g_signal_handler_disconnect (contacts, items_id);

  g_assert_true (mock->exported);
  g_assert_cmpuint (mock->contacts_requests, ==, 1);
  g_assert_cmpuint (g_list_model_get_n_items (G_LIST_MODEL (contacts)), ==, 1);
  action = g_action_map_lookup_action (G_ACTION_MAP (shell), "emergency.toggle-menu");
  g_assert_true (g_action_get_enabled (action));

  delayed_calls_mock_dispose (mock);
}


static void
test_emergency_calls_dispose_cancels_inflight (PhoshTestFullShellFixture *fixture,
                                               gconstpointer              unused)
{
  g_autoptr (GSettings) settings = NULL;
  g_autoptr (GMainLoop) loop = NULL;
  DelayedCallsMock *mock;
  PhoshShell *shell;
  PhoshEmergencyCallsManager *ecm;
  GListStore *contacts;
  gulong items_id;
  guint timeout_id;

  g_assert_nonnull (g_async_queue_timeout_pop (fixture->queue, POP_TIMEOUT));

  settings = g_settings_new ("mobi.phosh.shell.emergency-calls");
  g_settings_set_boolean (settings, "enabled", TRUE);

  shell = phosh_shell_get_default ();
  ecm = phosh_shell_get_emergency_calls_manager (shell);
  g_assert_nonnull (ecm);
  contacts = phosh_emergency_calls_manager_get_list_store (ecm);

  loop = g_main_loop_new (NULL, FALSE);
  mock = g_new0 (DelayedCallsMock, 1);
  items_id = g_signal_connect (contacts, "items-changed", G_CALLBACK (on_contacts_changed), loop);
  timeout_id = g_timeout_add_seconds (5, on_timeout, NULL);

  mock->bus_id = g_bus_own_name (G_BUS_TYPE_SESSION,
                                 BUS_NAME,
                                 G_BUS_NAME_OWNER_FLAGS_NONE,
                                 on_bus_acquired,
                                 NULL,
                                 NULL,
                                 mock,
                                 NULL);
  g_assert_cmpuint (mock->bus_id, >, 0);

  g_main_loop_run (loop);
  g_source_remove (timeout_id);
  g_signal_handler_disconnect (contacts, items_id);

  /* Trigger CallEmergencyContact in-flight right before shell/ecm teardown cancels it */
  phosh_emergency_calls_manager_call (ecm, "112");

  delayed_calls_mock_dispose (mock);
}


int
main (int argc, char *argv[])
{
  g_autoptr (PhoshTestFullShellFixtureCfg) cfg = NULL;

  g_test_init (&argc, &argv, NULL);
  cfg = phosh_test_full_shell_fixture_cfg_new ("phosh-emergency-calls-manager");

  PHOSH_FULL_SHELL_TEST_ADD ("/phosh/dbus/emergency-calls-manager/delayed-export",
                             cfg,
                             test_emergency_calls_delayed_export);
  PHOSH_FULL_SHELL_TEST_ADD ("/phosh/dbus/emergency-calls-manager/dispose-cancels-inflight",
                             cfg,
                             test_emergency_calls_dispose_cancels_inflight);

  return g_test_run ();
}
