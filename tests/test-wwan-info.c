/*
 * Copyright (C) 2026 Omnipha Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "testlib.h"

#include "quick-setting.h"
#include "shell-priv.h"
#include "wwan-info.h"
#include "wwan/phosh-wwan-iface.h"
#include "wwan/wwan-manager.h"

enum {
  PROP_0,
  PROP_SIGNAL_QUALITY,
  PROP_ACCESS_TEC,
  PROP_UNLOCKED,
  PROP_SIM,
  PROP_PRESENT,
  PROP_ENABLED,
  PROP_OPERATOR,
  PROP_REG_STATE,
  PROP_LAST_PROP,
};
static GParamSpec *test_wwan_props[PROP_LAST_PROP];

#define TEST_TYPE_WWAN (test_wwan_get_type ())
G_DECLARE_FINAL_TYPE (TestWWan, test_wwan, TEST, WWAN, PhoshWWanManager)

struct _TestWWan {
  PhoshWWanManager   parent;

  guint              signal_quality;
  char              *access_tec;
  gboolean           unlocked;
  gboolean           sim;
  gboolean           present;
  gboolean           enabled;
  char              *operator_name;
  PhoshWWanRegState  reg_state;
};

static void test_wwan_iface_init (PhoshWWanInterface *iface);
G_DEFINE_TYPE_WITH_CODE (TestWWan, test_wwan, PHOSH_TYPE_WWAN_MANAGER,
                         G_IMPLEMENT_INTERFACE (PHOSH_TYPE_WWAN,
                                                test_wwan_iface_init))

static TestWWan *stub_wwan = NULL;


PhoshWWan *
phosh_shell_get_wwan (PhoshShell *self)
{
  g_assert_nonnull (stub_wwan);
  return PHOSH_WWAN (stub_wwan);
}


static void
test_wwan_get_property (GObject    *object,
                        guint       property_id,
                        GValue     *value,
                        GParamSpec *pspec)
{
  TestWWan *self = TEST_WWAN (object);

  switch (property_id) {
  case PROP_SIGNAL_QUALITY:
    g_value_set_uint (value, self->signal_quality);
    break;
  case PROP_ACCESS_TEC:
    g_value_set_string (value, self->access_tec);
    break;
  case PROP_UNLOCKED:
    g_value_set_boolean (value, self->unlocked);
    break;
  case PROP_SIM:
    g_value_set_boolean (value, self->sim);
    break;
  case PROP_PRESENT:
    g_value_set_boolean (value, self->present);
    break;
  case PROP_ENABLED:
    g_value_set_boolean (value, self->enabled);
    break;
  case PROP_OPERATOR:
    g_value_set_string (value, self->operator_name);
    break;
  case PROP_REG_STATE:
    g_value_set_uint (value, self->reg_state);
    break;
  default:
    G_OBJECT_WARN_INVALID_PROPERTY_ID (object, property_id, pspec);
    break;
  }
}


static void
test_wwan_finalize (GObject *object)
{
  TestWWan *self = TEST_WWAN (object);

  g_clear_pointer (&self->access_tec, g_free);
  g_clear_pointer (&self->operator_name, g_free);

  G_OBJECT_CLASS (test_wwan_parent_class)->finalize (object);
}


static void
test_wwan_class_init (TestWWanClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);

  object_class->get_property = test_wwan_get_property;
  object_class->finalize = test_wwan_finalize;

  g_object_class_override_property (object_class, PROP_SIGNAL_QUALITY, "signal-quality");
  test_wwan_props[PROP_SIGNAL_QUALITY] =
    g_object_class_find_property (object_class, "signal-quality");

  g_object_class_override_property (object_class, PROP_ACCESS_TEC, "access-tec");
  test_wwan_props[PROP_ACCESS_TEC] =
    g_object_class_find_property (object_class, "access-tec");

  g_object_class_override_property (object_class, PROP_UNLOCKED, "unlocked");
  test_wwan_props[PROP_UNLOCKED] =
    g_object_class_find_property (object_class, "unlocked");

  g_object_class_override_property (object_class, PROP_SIM, "sim");
  test_wwan_props[PROP_SIM] =
    g_object_class_find_property (object_class, "sim");

  g_object_class_override_property (object_class, PROP_PRESENT, "present");
  test_wwan_props[PROP_PRESENT] =
    g_object_class_find_property (object_class, "present");

  g_object_class_override_property (object_class, PROP_ENABLED, "enabled");
  test_wwan_props[PROP_ENABLED] =
    g_object_class_find_property (object_class, "enabled");

  g_object_class_override_property (object_class, PROP_OPERATOR, "operator");
  test_wwan_props[PROP_OPERATOR] =
    g_object_class_find_property (object_class, "operator");

  g_object_class_override_property (object_class, PROP_REG_STATE, "registration-state");
  test_wwan_props[PROP_REG_STATE] =
    g_object_class_find_property (object_class, "registration-state");
}


static guint
test_wwan_get_signal_quality (PhoshWWan *wwan)
{
  return TEST_WWAN (wwan)->signal_quality;
}


static const char *
test_wwan_get_access_tec (PhoshWWan *wwan)
{
  return TEST_WWAN (wwan)->access_tec;
}


static gboolean
test_wwan_is_unlocked (PhoshWWan *wwan)
{
  return TEST_WWAN (wwan)->unlocked;
}


static gboolean
test_wwan_has_sim (PhoshWWan *wwan)
{
  return TEST_WWAN (wwan)->sim;
}


static gboolean
test_wwan_is_present (PhoshWWan *wwan)
{
  return TEST_WWAN (wwan)->present;
}


static gboolean
test_wwan_is_enabled (PhoshWWan *wwan)
{
  return TEST_WWAN (wwan)->enabled;
}


static const char *
test_wwan_get_operator (PhoshWWan *wwan)
{
  return TEST_WWAN (wwan)->operator_name;
}


static PhoshWWanRegState
test_wwan_get_reg_state (PhoshWWan *wwan)
{
  return TEST_WWAN (wwan)->reg_state;
}


static void
test_wwan_iface_init (PhoshWWanInterface *iface)
{
  iface->get_signal_quality = test_wwan_get_signal_quality;
  iface->get_access_tec = test_wwan_get_access_tec;
  iface->is_unlocked = test_wwan_is_unlocked;
  iface->has_sim = test_wwan_has_sim;
  iface->is_present = test_wwan_is_present;
  iface->is_enabled = test_wwan_is_enabled;
  iface->get_operator = test_wwan_get_operator;
  iface->get_reg_state = test_wwan_get_reg_state;
}


static void
test_wwan_init (TestWWan *self)
{
}


static void
test_wwan_set_state (TestWWan          *self,
                     gboolean           present,
                     gboolean           sim,
                     gboolean           unlocked,
                     gboolean           enabled,
                     PhoshWWanRegState  reg_state,
                     guint              signal_quality,
                     const char        *access_tec,
                     const char        *operator_name)
{
  self->present = present;
  self->sim = sim;
  self->unlocked = unlocked;
  self->enabled = enabled;
  self->reg_state = reg_state;
  self->signal_quality = signal_quality;

  g_free (self->access_tec);
  self->access_tec = g_strdup (access_tec);

  g_free (self->operator_name);
  self->operator_name = g_strdup (operator_name);

  g_object_notify_by_pspec (G_OBJECT (self), test_wwan_props[PROP_SIGNAL_QUALITY]);
  g_object_notify_by_pspec (G_OBJECT (self), test_wwan_props[PROP_ACCESS_TEC]);
  g_object_notify_by_pspec (G_OBJECT (self), test_wwan_props[PROP_UNLOCKED]);
  g_object_notify_by_pspec (G_OBJECT (self), test_wwan_props[PROP_SIM]);
  g_object_notify_by_pspec (G_OBJECT (self), test_wwan_props[PROP_ENABLED]);
  g_object_notify_by_pspec (G_OBJECT (self), test_wwan_props[PROP_REG_STATE]);
  g_object_notify_by_pspec (G_OBJECT (self), test_wwan_props[PROP_OPERATOR]);
  g_object_notify_by_pspec (G_OBJECT (self), test_wwan_props[PROP_PRESENT]);
}


static void
flush_idle (void)
{
  while (g_main_context_pending (NULL))
    g_main_context_iteration (NULL, FALSE);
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
test_wwan_info_states (void)
{
  GTestDBus *bus;
  GtkWidget *indicator;
  GtkWidget *qs_icon;
  PhoshQuickSetting *qs;
  GtkWidget *extra;
  GtkLabel *qs_label;
  g_autofree char *icon_name = NULL;
  gboolean present = TRUE;
  gboolean enabled = TRUE;
  g_autofree char *tooltip = NULL;

  bus = phosh_test_dbus_setup ();
  stub_wwan = g_object_new (TEST_TYPE_WWAN, NULL);

  indicator = phosh_wwan_info_new ();
  phosh_wwan_info_set_show_detail (PHOSH_WWAN_INFO (indicator), TRUE);
  extra = phosh_status_icon_get_extra_widget (PHOSH_STATUS_ICON (indicator));

  qs_icon = phosh_wwan_info_new ();
  qs = PHOSH_QUICK_SETTING (phosh_quick_setting_new (NULL));
  phosh_quick_setting_set_status_icon (qs, PHOSH_STATUS_ICON (qs_icon));
  g_object_bind_property (qs_icon, "present", qs, "sensitive", G_BINDING_SYNC_CREATE);
  qs_label = get_quick_setting_label (qs);

  flush_idle ();

  /* 1. No modem present */
  g_object_get (indicator, "present", &present, "enabled", &enabled, NULL);
  g_assert_false (present);
  g_assert_false (enabled);

  icon_name = phosh_status_icon_get_icon_name (PHOSH_STATUS_ICON (indicator));
  g_assert_cmpstr (icon_name, ==, "network-cellular-disabled-symbolic");
  g_clear_pointer (&icon_name, g_free);
  g_assert_cmpstr (phosh_status_icon_get_info (PHOSH_STATUS_ICON (indicator)), ==, "No modem");
  g_assert_true (gtk_widget_get_visible (extra));
  g_assert_cmpstr (gtk_label_get_text (GTK_LABEL (extra)), ==, "No modem");
  tooltip = gtk_widget_get_tooltip_text (indicator);
  g_assert_cmpstr (tooltip, ==, "No modem");
  g_clear_pointer (&tooltip, g_free);

  g_assert_false (gtk_widget_get_sensitive (GTK_WIDGET (qs)));
  g_assert_false (phosh_quick_setting_get_active (qs));
  g_assert_cmpstr (gtk_label_get_text (qs_label), ==, "No modem");
  icon_name = phosh_status_icon_get_icon_name (PHOSH_STATUS_ICON (qs_icon));
  g_assert_cmpstr (icon_name, ==, "network-cellular-disabled-symbolic");
  g_clear_pointer (&icon_name, g_free);

  /* 2. Modem appears with no SIM (matches mb007) */
  test_wwan_set_state (stub_wwan, TRUE, FALSE, FALSE, FALSE, PHOSH_WWAN_REG_STATE_UNKNOWN, 0, NULL, NULL);
  g_object_get (indicator, "present", &present, "enabled", &enabled, NULL);
  g_assert_true (present);
  g_assert_false (enabled);

  icon_name = phosh_status_icon_get_icon_name (PHOSH_STATUS_ICON (indicator));
  g_assert_cmpstr (icon_name, ==, "auth-sim-missing-symbolic");
  g_clear_pointer (&icon_name, g_free);
  g_assert_cmpstr (phosh_status_icon_get_info (PHOSH_STATUS_ICON (indicator)), ==, "No SIM");
  g_assert_true (gtk_widget_get_visible (extra));
  g_assert_cmpstr (gtk_label_get_text (GTK_LABEL (extra)), ==, "No SIM");
  tooltip = gtk_widget_get_tooltip_text (indicator);
  g_assert_cmpstr (tooltip, ==, "No SIM");
  g_clear_pointer (&tooltip, g_free);

  g_assert_true (gtk_widget_get_sensitive (GTK_WIDGET (qs)));
  g_assert_false (phosh_quick_setting_get_active (qs));
  g_assert_cmpstr (gtk_label_get_text (qs_label), ==, "No SIM");
  icon_name = phosh_status_icon_get_icon_name (PHOSH_STATUS_ICON (qs_icon));
  g_assert_cmpstr (icon_name, ==, "auth-sim-missing-symbolic");
  g_clear_pointer (&icon_name, g_free);

  /* 3. Modem present, SIM inserted but locked */
  test_wwan_set_state (stub_wwan, TRUE, TRUE, FALSE, FALSE, PHOSH_WWAN_REG_STATE_UNKNOWN, 0, NULL, NULL);
  icon_name = phosh_status_icon_get_icon_name (PHOSH_STATUS_ICON (indicator));
  g_assert_cmpstr (icon_name, ==, "auth-sim-locked-symbolic");
  g_clear_pointer (&icon_name, g_free);
  g_assert_true (gtk_widget_get_visible (extra));
  g_assert_cmpstr (gtk_label_get_text (GTK_LABEL (extra)), ==, "SIM locked");
  g_assert_cmpstr (gtk_label_get_text (qs_label), ==, "SIM locked");

  /* 4. Modem present, SIM unlocked, disabled */
  test_wwan_set_state (stub_wwan, TRUE, TRUE, TRUE, FALSE, PHOSH_WWAN_REG_STATE_IDLE, 0, NULL, NULL);
  icon_name = phosh_status_icon_get_icon_name (PHOSH_STATUS_ICON (indicator));
  g_assert_cmpstr (icon_name, ==, "network-cellular-disabled-symbolic");
  g_clear_pointer (&icon_name, g_free);
  g_assert_false (gtk_widget_get_visible (extra));
  g_assert_cmpstr (gtk_label_get_text (GTK_LABEL (extra)), ==, "");
  tooltip = gtk_widget_get_tooltip_text (indicator);
  g_assert_cmpstr (tooltip, ==, "Cellular off");
  g_clear_pointer (&tooltip, g_free);
  g_assert_true (gtk_widget_get_sensitive (GTK_WIDGET (qs)));
  g_assert_false (phosh_quick_setting_get_active (qs));
  g_assert_cmpstr (gtk_label_get_text (qs_label), ==, "Cellular");

  /* 5. Modem enabled, registration idle / no service */
  test_wwan_set_state (stub_wwan, TRUE, TRUE, TRUE, TRUE, PHOSH_WWAN_REG_STATE_IDLE, 0, NULL, NULL);
  icon_name = phosh_status_icon_get_icon_name (PHOSH_STATUS_ICON (indicator));
  g_assert_cmpstr (icon_name, ==, "network-cellular-offline-symbolic");
  g_clear_pointer (&icon_name, g_free);
  g_assert_true (gtk_widget_get_visible (extra));
  g_assert_cmpstr (gtk_label_get_text (GTK_LABEL (extra)), ==, "No service");
  g_assert_cmpstr (phosh_status_icon_get_info (PHOSH_STATUS_ICON (indicator)), ==, "No service");
  tooltip = gtk_widget_get_tooltip_text (indicator);
  g_assert_cmpstr (tooltip, ==, "No cellular service");
  g_clear_pointer (&tooltip, g_free);
  g_assert_true (phosh_quick_setting_get_active (qs));
  g_assert_cmpstr (gtk_label_get_text (qs_label), ==, "No service");

  /* 6. Modem enabled, searching */
  test_wwan_set_state (stub_wwan, TRUE, TRUE, TRUE, TRUE, PHOSH_WWAN_REG_STATE_SEARCHING, 0, NULL, NULL);
  icon_name = phosh_status_icon_get_icon_name (PHOSH_STATUS_ICON (indicator));
  g_assert_cmpstr (icon_name, ==, "network-cellular-acquiring-symbolic");
  g_clear_pointer (&icon_name, g_free);
  g_assert_true (gtk_widget_get_visible (extra));
  g_assert_cmpstr (gtk_label_get_text (GTK_LABEL (extra)), ==, "Searching");
  g_assert_cmpstr (phosh_status_icon_get_info (PHOSH_STATUS_ICON (indicator)), ==, "Searching…");
  tooltip = gtk_widget_get_tooltip_text (indicator);
  g_assert_cmpstr (tooltip, ==, "Searching for network");
  g_clear_pointer (&tooltip, g_free);
  g_assert_cmpstr (gtk_label_get_text (qs_label), ==, "Searching…");

  /* 7. Modem enabled, registration denied (matches mb007 MM Reject #2) */
  test_wwan_set_state (stub_wwan, TRUE, TRUE, TRUE, TRUE, PHOSH_WWAN_REG_STATE_DENIED, 0, NULL, NULL);
  icon_name = phosh_status_icon_get_icon_name (PHOSH_STATUS_ICON (indicator));
  g_assert_cmpstr (icon_name, ==, "network-cellular-no-route-symbolic");
  g_clear_pointer (&icon_name, g_free);
  g_assert_true (gtk_widget_get_visible (extra));
  g_assert_cmpstr (gtk_label_get_text (GTK_LABEL (extra)), ==, "Denied");
  g_assert_cmpstr (phosh_status_icon_get_info (PHOSH_STATUS_ICON (indicator)), ==, "Reg. denied");
  tooltip = gtk_widget_get_tooltip_text (indicator);
  g_assert_cmpstr (tooltip, ==, "Registration denied");
  g_clear_pointer (&tooltip, g_free);
  g_assert_true (phosh_quick_setting_get_active (qs));
  g_assert_cmpstr (gtk_label_get_text (qs_label), ==, "Reg. denied");

  /* 8. Modem enabled, emergency calls only without operator */
  test_wwan_set_state (stub_wwan, TRUE, TRUE, TRUE, TRUE, PHOSH_WWAN_REG_STATE_EMERGENCY_ONLY, 50, "4G", NULL);
  icon_name = phosh_status_icon_get_icon_name (PHOSH_STATUS_ICON (indicator));
  g_assert_cmpstr (icon_name, ==, "network-cellular-no-data-signal-ok-symbolic");
  g_clear_pointer (&icon_name, g_free);
  g_assert_cmpstr (phosh_status_icon_get_info (PHOSH_STATUS_ICON (indicator)), ==, "Emergency only");
  g_assert_cmpstr (gtk_label_get_text (qs_label), ==, "Emergency only");

  /* 9. Modem present, SIM ready, registered and enabled */
  test_wwan_set_state (stub_wwan, TRUE, TRUE, TRUE, TRUE, PHOSH_WWAN_REG_STATE_REGISTERED, 75, "4G", "TestNet");
  g_object_get (indicator, "present", &present, "enabled", &enabled, NULL);
  g_assert_true (present);
  g_assert_true (enabled);

  icon_name = phosh_status_icon_get_icon_name (PHOSH_STATUS_ICON (indicator));
  g_assert_cmpstr (icon_name, ==, "network-cellular-no-data-signal-good-symbolic");
  g_clear_pointer (&icon_name, g_free);
  g_assert_true (gtk_widget_get_visible (extra));
  g_assert_cmpstr (gtk_label_get_text (GTK_LABEL (extra)), ==, "4G");
  g_assert_cmpstr (phosh_status_icon_get_info (PHOSH_STATUS_ICON (indicator)), ==, "TestNet");

  g_assert_true (gtk_widget_get_sensitive (GTK_WIDGET (qs)));
  g_assert_true (phosh_quick_setting_get_active (qs));
  g_assert_cmpstr (gtk_label_get_text (qs_label), ==, "TestNet");

  /* 10. Modem disappears again (e.g. ModemManager stopped) */
  test_wwan_set_state (stub_wwan, FALSE, FALSE, FALSE, FALSE, PHOSH_WWAN_REG_STATE_UNKNOWN, 0, NULL, NULL);
  g_object_get (indicator, "present", &present, "enabled", &enabled, NULL);
  g_assert_false (present);
  g_assert_false (enabled);

  icon_name = phosh_status_icon_get_icon_name (PHOSH_STATUS_ICON (indicator));
  g_assert_cmpstr (icon_name, ==, "network-cellular-disabled-symbolic");
  g_clear_pointer (&icon_name, g_free);
  g_assert_true (gtk_widget_get_visible (extra));
  g_assert_cmpstr (gtk_label_get_text (GTK_LABEL (extra)), ==, "No modem");
  g_assert_false (gtk_widget_get_sensitive (GTK_WIDGET (qs)));
  g_assert_false (phosh_quick_setting_get_active (qs));
  g_assert_cmpstr (gtk_label_get_text (qs_label), ==, "No modem");

  /* Safe no-op without NetworkManager client */
  g_assert_false (phosh_wwan_manager_get_enabled (PHOSH_WWAN_MANAGER (stub_wwan)));
  phosh_wwan_manager_set_enabled (PHOSH_WWAN_MANAGER (stub_wwan), TRUE);

  gtk_widget_destroy (indicator);
  gtk_widget_destroy (GTK_WIDGET (qs));
  g_clear_object (&stub_wwan);
  phosh_test_dbus_teardown (bus);
}


int
main (int argc, char *argv[])
{
  gtk_test_init (&argc, &argv, NULL);

  g_test_add_func ("/phosh/wwan-info/states", test_wwan_info_states);

  return g_test_run ();
}
