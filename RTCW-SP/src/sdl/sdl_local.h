/*
** sdl_local.h -- shared declarations of the SDL2 platform layer (macOS and Linux).
**
** NOT part of id's Return to Castle Wolfenstein.  Replaces unix/linux_local.h for the files
** in src/sdl/.  id's unix_shared.c and unix_net.c are compiled unchanged.
**
** This program is free software; you can redistribute it and/or modify it
** under the terms of the GNU General Public License version 3 or later.
*/

#ifndef __SDL_LOCAL_H__
#define __SDL_LOCAL_H__

// sys_sdl.c
void		Sys_QueEvent( int time, sysEventType_t type, int value, int value2, int ptrLength, void *ptr );
qboolean	Sys_GetPacket( netadr_t *net_from, msg_t *net_message );
void		Sys_SendKeyEvents( void );
void		Sys_SetDefaultHomePath( const char *path );	// unix_shared.c
void		Sys_SetDefaultInstallPath( const char *path );	// unix_shared.c
char		*strlwr( char *s );								// unix_shared.c

// sdl_input.c
void		IN_Init( void );
void		IN_Frame( void );
void		IN_Shutdown( void );
void		IN_HandleEvents( void );

// sdl_glimp.c
qboolean	GLimp_WindowFocused( void );
qboolean	GLimp_WindowHidden( void );
void		GLimp_ToggleFullscreen( void );
void		*GLimp_GetWindow( void );

// agent.c (automation commands, not part of vanilla Return to Castle Wolfenstein)
void		Agent_Init( void );
void		Agent_Frame( void );
void		Agent_RendererFrameEnd( void );	// sdl_glimp.c, right before the buffer swap
void		Agent_RendererSwapDone( double swapMs );

#endif
