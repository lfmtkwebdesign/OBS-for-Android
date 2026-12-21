/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Captura só do áudio interno do celular (AudioPlaybackCapture) como fonte
 * independente da captura de tela. Compartilha o mesmo receptor global de PCM
 * do screen-audio.c: no máximo uma fonte (tela ou áudio) captura por vez.
 */

#include "screen-audio.h"
#include "screen-jni.h"

#include <obs-android.h>
#include <obs-module.h>
#include <util/bmem.h>
#include <util/platform.h>
#include <util/threading.h>

#define RETRY_INTERVAL_NS 3000000000ULL

static volatile long live_audio_sources = 0;

struct system_audio_source {
	obs_source_t *source;
	volatile long manual_consent_requested;
	bool activated;
	bool audio_started;
	bool consent_asked;
	uint64_t next_try_ns;
};

static const char *system_audio_getname(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("SystemAudio");
}

static void *system_audio_create(obs_data_t *settings, obs_source_t *source)
{
	UNUSED_PARAMETER(settings);
	struct system_audio_source *c = bzalloc(sizeof(*c));
	c->source = source;
	os_atomic_inc_long(&live_audio_sources);
	return c;
}

static void system_audio_destroy(void *data)
{
	struct system_audio_source *c = data;

	if (c->audio_started) {
		screen_audio_release(c->source);
		c->audio_started = false;
	}

	if (os_atomic_dec_long(&live_audio_sources) == 0 && screen_video_sources_alive() == 0)
		screen_jni_release_consent();

	bfree(c);
}

int screen_audio_sources_alive(void)
{
	return (int)os_atomic_load_long(&live_audio_sources);
}

static void system_audio_activate(void *data)
{
	struct system_audio_source *c = data;
	c->activated = true;
	c->consent_asked = false;
	c->next_try_ns = 0;
}

static void system_audio_deactivate(void *data)
{
	struct system_audio_source *c = data;
	c->activated = false;
	if (c->audio_started) {
		screen_audio_release(c->source);
		c->audio_started = false;
	}
}

static void system_audio_tick(void *data, float seconds)
{
	UNUSED_PARAMETER(seconds);
	struct system_audio_source *c = data;

	if (!c->activated)
		return;

	if (os_atomic_exchange_long(&c->manual_consent_requested, 0)) {
		c->consent_asked = false;
		c->next_try_ns = 0;
	}

	const uint64_t now = os_gettime_ns();
	if (now < c->next_try_ns)
		return;
	c->next_try_ns = now + RETRY_INTERVAL_NS;

	if (!screen_jni_has_consent()) {
		if (c->audio_started) {
			screen_audio_release(c->source);
			c->audio_started = false;
		}
		if (!obs_android_screen_ready())
			return;
		if (!c->consent_asked) {
			c->consent_asked = true;
			if (obs_android_screen_request_consent() < 0)
				c->consent_asked = false;
		}
		return;
	}

	if (c->audio_started && !screen_jni_audio_is_running()) {
		screen_audio_release(c->source);
		c->audio_started = false;
	}

	if (!c->audio_started && !screen_jni_audio_is_running())
		c->audio_started = screen_audio_acquire(c->source);
}

static bool on_request_consent(obs_properties_t *props, obs_property_t *property, void *data)
{
	UNUSED_PARAMETER(props);
	UNUSED_PARAMETER(property);
	struct system_audio_source *c = data;

	if (!c)
		return false;

	os_atomic_set_long(&c->manual_consent_requested, 1);
	return false;
}

static obs_properties_t *system_audio_properties(void *data)
{
	obs_properties_t *props = obs_properties_create();
	obs_property_t *device = obs_properties_add_list(props, "device_id", obs_module_text("SystemAudio.Device"),
							 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(device, obs_module_text("SystemAudio.Device"), "default");
	obs_properties_add_text(props, "info", obs_module_text("SystemAudio.Info"), OBS_TEXT_INFO);
	obs_properties_add_button2(props, "request_consent", obs_module_text("RequestConsentAudio"),
				   on_request_consent, data);
	return props;
}

struct obs_source_info android_system_audio_info = {
	.id = "android_system_audio",
	.type = OBS_SOURCE_TYPE_INPUT,
	.output_flags = OBS_SOURCE_AUDIO,
	.get_name = system_audio_getname,
	.create = system_audio_create,
	.destroy = system_audio_destroy,
	.activate = system_audio_activate,
	.deactivate = system_audio_deactivate,
	.video_tick = system_audio_tick,
	.get_properties = system_audio_properties,
	.icon_type = OBS_ICON_TYPE_AUDIO_OUTPUT,
};
