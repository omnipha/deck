/*
 * Copyright (C) 2019 Purism SPC
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Author: Guido Günther <agx@sigxcpu.org>
 */

#include "media-player.h"

static void
test_phosh_media_player_new (void)
{
  PhoshMediaPlayer *player;

  player = PHOSH_MEDIA_PLAYER (g_object_ref_sink (phosh_media_player_new ()));
  g_assert_true (PHOSH_IS_MEDIA_PLAYER (player));

  g_assert_false (phosh_media_player_get_is_playable (player));
  g_assert_cmpint (phosh_media_player_get_status (player), ==, PHOSH_MEDIA_PLAYER_STATUS_STOPPED);

  g_assert_finalize_object (player);
}


static void
test_phosh_media_player_disconnect_error (void)
{
  const int disconnect_codes[] = {
    G_DBUS_ERROR_NO_REPLY,
    G_DBUS_ERROR_SERVICE_UNKNOWN,
    G_DBUS_ERROR_NAME_HAS_NO_OWNER,
    G_DBUS_ERROR_UNKNOWN_METHOD,
    G_DBUS_ERROR_UNKNOWN_OBJECT,
  };
  g_autoptr (GError) other_dbus = g_error_new_literal (G_DBUS_ERROR, G_DBUS_ERROR_FAILED, "fail");
  g_autoptr (GError) other_io = g_error_new_literal (G_IO_ERROR, G_IO_ERROR_FAILED, "io");

  g_assert_false (phosh_media_player_is_disconnect_error (NULL));
  g_assert_false (phosh_media_player_is_disconnect_error (other_dbus));
  g_assert_false (phosh_media_player_is_disconnect_error (other_io));

  for (size_t i = 0; i < G_N_ELEMENTS (disconnect_codes); i++) {
    g_autoptr (GError) err = g_error_new_literal (G_DBUS_ERROR, disconnect_codes[i], "gone");
    g_assert_true (phosh_media_player_is_disconnect_error (err));
  }
}


int
main (int argc, char *argv[])
{
  gtk_test_init (&argc, &argv, NULL);

  g_test_add_func ("/phosh/media-player/new", test_phosh_media_player_new);
  g_test_add_func ("/phosh/media-player/disconnect-error", test_phosh_media_player_disconnect_error);

  return g_test_run ();
}
