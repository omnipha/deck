/*
 * Copyright (C) 2026 Phosh.mobi e.V.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <gtk/gtk.h>
#include <pulse/pulseaudio.h>

#include "settings/audio-settings.h"
#include "settings/audio-settings-priv.h"
#include "gvc-channel-map.h"
#include "gvc-channel-map-private.h"
#include "gvc-mixer-sink.h"


static GvcMixerStreamPort *
make_port (const char *name, const char *human_name, guint priority)
{
  GvcMixerStreamPort port = {
    .port = (char *) name,
    .human_port = (char *) human_name,
    .priority = priority,
    .available = TRUE,
  };

  return g_boxed_copy (gvc_mixer_stream_port_get_type (), &port);
}


static void
test_phosh_audio_settings_portless_and_headphones (void)
{
  PhoshAudioSettings *settings = phosh_audio_settings_new ();
  pa_channel_map pa_map;
  GvcChannelMap *map;
  GvcMixerStream *stream;
  GList *ports = NULL;

  pa_channel_map_init_stereo (&pa_map);
  map = gvc_channel_map_new_from_pa_channel_map (&pa_map);
  stream = gvc_mixer_sink_new (NULL, 1, map);

  g_assert_true (PHOSH_IS_AUDIO_SETTINGS (settings));
  g_assert_null (gvc_mixer_stream_get_ports (stream));

  /* Must not trigger gvc_mixer_stream_get_port() criticals when ports == NULL. */
  phosh_audio_settings_handle_output_stream_port_changed (settings, stream);
  g_assert_false (phosh_audio_settings_get_output_is_headphone (settings));

  ports = g_list_append (ports, make_port ("mb007-s10-speaker", "Speakers", 100));
  ports = g_list_append (ports, make_port ("mb007-s10-headphones", "Headphones", 200));
  g_assert_true (gvc_mixer_stream_set_ports (stream, ports));

  g_assert_true (gvc_mixer_stream_set_port (stream, "mb007-s10-headphones"));
  phosh_audio_settings_handle_output_stream_port_changed (settings, stream);
  g_assert_true (phosh_audio_settings_get_output_is_headphone (settings));

  g_assert_true (gvc_mixer_stream_set_port (stream, "mb007-s10-speaker"));
  phosh_audio_settings_handle_output_stream_port_changed (settings, stream);
  g_assert_false (phosh_audio_settings_get_output_is_headphone (settings));

  gvc_mixer_stream_set_form_factor (stream, "headset");
  phosh_audio_settings_handle_output_stream_port_changed (settings, stream);
  g_assert_true (phosh_audio_settings_get_output_is_headphone (settings));

  g_object_unref (stream);
  g_object_unref (map);
  gtk_widget_destroy (GTK_WIDGET (settings));
}


int
main (int argc, char *argv[])
{
  gtk_test_init (&argc, &argv, NULL);

  g_test_add_func ("/phosh/audio-settings/portless-and-headphones",
                   test_phosh_audio_settings_portless_and_headphones);

  return g_test_run ();
}
