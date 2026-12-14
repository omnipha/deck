/*
 * Copyright (C) 2026 Phosh.mobi e.V.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "audio-settings.h"
#include "gvc-mixer-stream.h"

G_BEGIN_DECLS

void phosh_audio_settings_handle_output_stream_port_changed (PhoshAudioSettings *self,
                                                             GvcMixerStream     *stream);

G_END_DECLS
