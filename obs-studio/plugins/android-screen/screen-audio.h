/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include <stdbool.h>

#include <obs-module.h>

bool screen_audio_acquire(obs_source_t *source);
void screen_audio_release(obs_source_t *source);
int screen_audio_sources_alive(void);
int screen_video_sources_alive(void);
