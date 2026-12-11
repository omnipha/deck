/*
 * Copyright (C) 2026 Omnipha Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "backlight-sysfs.h"
#include "udev-manager.h"


static void
test_udev_manager_find_backlight (void)
{
  g_autoptr (PhoshUdevManager) udev = phosh_udev_manager_get_default ();
  g_autoptr (GUdevDevice) dsi_dev = NULL;
  g_autoptr (GUdevDevice) unknown_dev = NULL;
  g_autoptr (GUdevDevice) hdmi_dev = NULL;
  g_autoptr (GUdevDevice) dp_dev = NULL;
  g_autoptr (GUdevDevice) wl_dev = NULL;

  g_assert_nonnull (udev);

  dsi_dev = phosh_udev_manager_find_backlight (udev, "DSI-1");
  unknown_dev = phosh_udev_manager_find_backlight (udev, "Unknown-1");
  hdmi_dev = phosh_udev_manager_find_backlight (udev, "HDMI-A-1");
  dp_dev = phosh_udev_manager_find_backlight (udev, "DP-1");
  wl_dev = phosh_udev_manager_find_backlight (udev, "WL-1");

  /* External and virtual outputs must not pick up unrelated backlights */
  g_assert_null (hdmi_dev);
  g_assert_null (dp_dev);
  g_assert_null (wl_dev);

  /* simpledrm/ofdrm Unknown-* outputs must match built-in DSI-* backlight discovery */
  if (dsi_dev) {
    g_autoptr (GError) err = NULL;
    g_autoptr (PhoshBacklightSysfs) bl = NULL;

    g_assert_nonnull (unknown_dev);
    g_assert_cmpstr (g_udev_device_get_sysfs_path (unknown_dev),
                     ==,
                     g_udev_device_get_sysfs_path (dsi_dev));

    bl = phosh_backlight_sysfs_new ("Unknown-1", &err);
    g_assert_no_error (err);
    g_assert_nonnull (bl);
  } else {
    g_assert_null (unknown_dev);
  }
}


int
main (int   argc,
      char *argv[])
{
  g_test_init (&argc, &argv, NULL);

  g_test_add_func ("/phosh/udev-manager/find_backlight",
                   test_udev_manager_find_backlight);

  return g_test_run ();
}
