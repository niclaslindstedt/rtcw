/*
** sdl_qgl.c -- QGL for the SDL2 port (macOS and Linux).
**
** NOT part of id's Return to Castle Wolfenstein.  With USE_SDL, renderer/qgl.h maps every
** qgl* call straight to gl* (qgl_linked.h, the variant id used for platforms
** without a loadable GL driver), and the executable links OpenGL.framework
** (macOS) or libGL (Linux).  Only the extension pointers remain; they are set
** by sdl_glimp.c:GLW_InitExtensions.  r_glDriver is ignored and r_logFile
** (QGL call logging) is not available.
**
** This program is free software; you can redistribute it and/or modify it
** under the terms of the GNU General Public License version 3 or later.
*/

#include "../renderer/tr_local.h"

// the extension pointers are defined in renderer/tr_init.c

qboolean QGL_Init( const char *dllname ) {
	return qtrue;
}

void QGL_Shutdown( void ) {
	qglMultiTexCoord2fARB = NULL;
	qglActiveTextureARB = NULL;
	qglClientActiveTextureARB = NULL;
	qglLockArraysEXT = NULL;
	qglUnlockArraysEXT = NULL;
	qglPNTrianglesiATI = NULL;
	qglPNTrianglesfATI = NULL;
}

void QGL_EnableLogging( qboolean enable ) {
}
