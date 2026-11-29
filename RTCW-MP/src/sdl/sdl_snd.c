/*
** sdl_snd.c -- SNDDMA_* for the SDL2 port (macOS and Linux).
**
** NOT part of id's Return to Castle Wolfenstein.  Replaces unix/linux_snd.c (OSS mmap).
** client/snd_dma.c mixes into a circular "DMA" buffer and asks for the
** hardware read position; an SDL audio callback consumes the ring buffer and
** advances that position.  Same cvars as linux_snd.c: sndbits, sndspeed
** (0 = from s_khz, default 22 kHz), sndchannels.
**
** This program is free software; you can redistribute it and/or modify it
** under the terms of the GNU General Public License version 3 or later.
*/

#include <SDL.h>

#include "../client/snd_local.h"

static SDL_AudioDeviceID	audio_dev;
static qboolean				snd_inited;
static int					dma_pos;		// read position in bytes
static int					dma_size;		// in bytes

static void SNDDMA_Callback( void *userdata, Uint8 *stream, int len ) {
	int chunk;

	if ( !snd_inited || !dma.buffer ) {
		memset( stream, 0, len );
		return;
	}
	while ( len > 0 ) {
		chunk = dma_size - dma_pos;
		if ( chunk > len ) {
			chunk = len;
		}
		memcpy( stream, dma.buffer + dma_pos, chunk );
		dma_pos += chunk;
		if ( dma_pos >= dma_size ) {
			dma_pos = 0;
		}
		stream += chunk;
		len -= chunk;
	}
}

qboolean SNDDMA_Init( void ) {
	SDL_AudioSpec	desired, obtained;
	cvar_t			*sndbits, *sndspeed, *sndchannels, *s_khz;
	int				speed, samples;

	if ( snd_inited ) {
		return qtrue;
	}

	sndbits = Cvar_Get( "sndbits", "16", CVAR_ARCHIVE );
	sndspeed = Cvar_Get( "sndspeed", "0", CVAR_ARCHIVE );
	sndchannels = Cvar_Get( "sndchannels", "2", CVAR_ARCHIVE );
	s_khz = Cvar_Get( "s_khz", "22", CVAR_ARCHIVE );

	if ( !SDL_WasInit( SDL_INIT_AUDIO ) && SDL_InitSubSystem( SDL_INIT_AUDIO ) < 0 ) {
		Com_Printf( "SDL audio init failed: %s\n", SDL_GetError() );
		return qfalse;
	}

	speed = sndspeed->integer;
	if ( !speed ) {
		if ( s_khz->integer >= 44 ) {
			speed = 44100;
		} else if ( s_khz->integer >= 22 ) {
			speed = 22050;
		} else {
			speed = 11025;
		}
	}

	memset( &desired, 0, sizeof( desired ) );
	desired.freq = speed;
	desired.format = ( sndbits->integer == 8 ) ? AUDIO_U8 : AUDIO_S16SYS;
	desired.channels = ( sndchannels->integer == 1 ) ? 1 : 2;
	desired.samples = ( speed >= 44100 ) ? 1024 : ( speed >= 22050 ? 512 : 256 );
	desired.callback = SNDDMA_Callback;

	audio_dev = SDL_OpenAudioDevice( NULL, 0, &desired, &obtained, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE );
	if ( !audio_dev ) {
		Com_Printf( "SDL_OpenAudioDevice failed: %s\n", SDL_GetError() );
		return qfalse;
	}
	if ( obtained.format != AUDIO_U8 && obtained.format != AUDIO_S16SYS ) {
		Com_Printf( "SDL audio: unsupported sample format 0x%x\n", obtained.format );
		SDL_CloseAudioDevice( audio_dev );
		audio_dev = 0;
		return qfalse;
	}

	dma.samplebits = ( obtained.format == AUDIO_U8 ) ? 8 : 16;
	dma.speed = obtained.freq;
	dma.channels = obtained.channels;

	// ring buffer of about half a second, a power of two (mono samples)
	samples = 1;
	while ( samples < ( dma.speed * dma.channels ) / 2 ) {
		samples <<= 1;
	}
	dma.samples = samples;
	dma.submission_chunk = 1;

	dma_size = dma.samples * ( dma.samplebits / 8 );
	dma.buffer = calloc( 1, dma_size );
	if ( !dma.buffer ) {
		SDL_CloseAudioDevice( audio_dev );
		audio_dev = 0;
		return qfalse;
	}
	if ( dma.samplebits == 8 ) {
		memset( dma.buffer, 0x80, dma_size );
	}
	dma_pos = 0;

	snd_inited = qtrue;
	SDL_PauseAudioDevice( audio_dev, 0 );

	Com_Printf( "SDL audio: %d Hz, %d bit, %d channel(s), %s\n", dma.speed, dma.samplebits,
		dma.channels, SDL_GetCurrentAudioDriver() );
	return qtrue;
}

int SNDDMA_GetDMAPos( void ) {
	int pos;

	if ( !snd_inited ) {
		return 0;
	}
	SDL_LockAudioDevice( audio_dev );
	pos = dma_pos / ( dma.samplebits / 8 );
	SDL_UnlockAudioDevice( audio_dev );
	return pos;
}

void SNDDMA_Shutdown( void ) {
	if ( !snd_inited ) {
		return;
	}
	snd_inited = qfalse;
	SDL_CloseAudioDevice( audio_dev );
	audio_dev = 0;
	free( dma.buffer );
	dma.buffer = NULL;
	dma_pos = dma_size = 0;
}

/*
** The mixer writes into dma.buffer between these two; hold the device lock so
** the callback never reads a half-written region.
*/
void SNDDMA_BeginPainting( void ) {
	if ( snd_inited ) {
		SDL_LockAudioDevice( audio_dev );
	}
}

void SNDDMA_Submit( void ) {
	if ( snd_inited ) {
		SDL_UnlockAudioDevice( audio_dev );
	}
}

#ifdef __linux__
// game/q_shared.h declares Snd_Memset on Linux (an old glibc workaround in
// unix/linux_snd.c); a plain memset is fine here
void Snd_Memset( void *dest, const int val, const size_t count ) {
	memset( dest, val, count );
}
#endif
