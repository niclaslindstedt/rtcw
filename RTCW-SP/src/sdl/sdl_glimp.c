/*
** sdl_glimp.c -- GLimp_* for the SDL2 port (macOS and Linux).
**
** NOT part of id's Return to Castle Wolfenstein.  Replaces unix/linux_glimp.c (X11/GLX):
** creates the window and an OpenGL 2.1 compatibility context through SDL,
** fills glConfig, binds the same extensions as id's GLW_InitExtensions and sets
** hardware gamma through SDL.  The GL 1.1 entry points are linked directly
** (renderer/qgl.h -> qgl_linked.h, see sdl_qgl.c).
**
** Additions for automation (not vanilla): +set vid_hidden 1 creates the window
** hidden (rendering and agent captures still work, hardware gamma is not
** touched; with r_fullscreen 1 glConfig.isFullscreen stays set so it renders
** like the fullscreen game), and GLimp_EndFrame calls the agent hooks around
** the buffer swap.
**
** This program is free software; you can redistribute it and/or modify it
** under the terms of the GNU General Public License version 3 or later.
*/

#include <SDL.h>

#include "../renderer/tr_local.h"
#include "../client/client.h"
#include "sdl_local.h"

#define WINDOW_TITLE	"Wolfenstein"	// as in win32/win_glimp.c (WINDOW_CLASS_NAME)

typedef enum {
	RSERR_OK,
	RSERR_INVALID_FULLSCREEN,
	RSERR_INVALID_MODE,
	RSERR_UNKNOWN
} rserr_t;

static SDL_Window		*sdl_window;
static SDL_GLContext	sdl_context;
static cvar_t			*vid_hidden;
static qboolean			gamma_set;

void *GLimp_GetWindow( void ) {
	return sdl_window;
}

qboolean GLimp_WindowHidden( void ) {
	return sdl_window && ( SDL_GetWindowFlags( sdl_window ) & SDL_WINDOW_HIDDEN );
}

qboolean GLimp_WindowFocused( void ) {
	return sdl_window && ( SDL_GetWindowFlags( sdl_window ) & SDL_WINDOW_INPUT_FOCUS );
}

/*
** Cmd/Alt+Enter (sdl_input.c): the vanilla way, r_fullscreen + vid_restart
** (what client/cl_keys.c does for Alt+Enter on Linux).
*/
void GLimp_ToggleFullscreen( void ) {
	Cvar_SetValue( "r_fullscreen", !Cvar_VariableIntegerValue( "r_fullscreen" ) );
	Cbuf_ExecuteText( EXEC_APPEND, "vid_restart\n" );
}

static const char *Q_stristr( const char *s, const char *find ) {
	char	c, sc;
	size_t	len;

	if ( ( c = *find++ ) != 0 ) {
		if ( c >= 'a' && c <= 'z' ) {
			c -= ( 'a' - 'A' );
		}
		len = strlen( find );
		do {
			do {
				if ( ( sc = *s++ ) == 0 ) {
					return NULL;
				}
				if ( sc >= 'a' && sc <= 'z' ) {
					sc -= ( 'a' - 'A' );
				}
			} while ( sc != c );
		} while ( Q_stricmpn( s, find, len ) != 0 );
		s--;
	}
	return s;
}

/*
** GLimp_SetGamma
**
** Hardware gamma, like the Windows and X11 versions (it changes the whole
** display while the game runs; SDL / the OS restore it on exit).  Skipped for
** a hidden window; captures apply the same table in software (agent_ref.c),
** like RB_TakeScreenshot.
*/
void GLimp_SetGamma( unsigned char red[256], unsigned char green[256], unsigned char blue[256] ) {
	Uint16	table[3][256];
	int		i;

	if ( !sdl_window || GLimp_WindowHidden() ) {
		return;
	}
	for ( i = 0; i < 256; i++ ) {
		table[0][i] = ( ( Uint16 ) red[i] << 8 ) | red[i];
		table[1][i] = ( ( Uint16 ) green[i] << 8 ) | green[i];
		table[2][i] = ( ( Uint16 ) blue[i] << 8 ) | blue[i];
	}
	if ( SDL_SetWindowGammaRamp( sdl_window, table[0], table[1], table[2] ) == 0 ) {
		gamma_set = qtrue;
	}
}

void GLimp_Shutdown( void ) {
	IN_Shutdown();

	if ( sdl_window && gamma_set ) {
		Uint16 ramp[256];
		SDL_CalculateGammaRamp( 1.0f, ramp );
		SDL_SetWindowGammaRamp( sdl_window, ramp, ramp, ramp );
		gamma_set = qfalse;
	}
	if ( sdl_context ) {
		SDL_GL_DeleteContext( sdl_context );
		sdl_context = NULL;
	}
	if ( sdl_window ) {
		SDL_DestroyWindow( sdl_window );
		sdl_window = NULL;
	}
	SDL_QuitSubSystem( SDL_INIT_VIDEO );

	Com_Memset( &glConfig, 0, sizeof( glConfig ) );
	Com_Memset( &glState, 0, sizeof( glState ) );
}

void GLimp_LogComment( char *comment ) {
	// r_logFile is not supported: GL is linked directly (no logging QGL layer)
}

/*
** GLW_SetMode
*/
static int GLW_SetMode( int mode, qboolean fullscreen ) {
	int			colorbits, depthbits, stencilbits;
	int			r, g, b, d, s, w, h;
	Uint32		flags;
	qboolean	hidden_fullscreen = qfalse;
	const char	*glstring;

	ri.Printf( PRINT_ALL, "Initializing OpenGL display\n" );
	ri.Printf( PRINT_ALL, "...setting mode %d:", mode );

	if ( !R_GetModeInfo( &glConfig.vidWidth, &glConfig.vidHeight, &glConfig.windowAspect, mode ) ) {
		ri.Printf( PRINT_ALL, " invalid mode\n" );
		return RSERR_INVALID_MODE;
	}
	ri.Printf( PRINT_ALL, " %d %d %s\n", glConfig.vidWidth, glConfig.vidHeight, fullscreen ? "FS" : "W" );

	colorbits = r_colorbits->integer;
	if ( colorbits != 16 && colorbits != 32 ) {
		colorbits = 32;
	}
	depthbits = r_depthbits->integer ? r_depthbits->integer : 24;
	stencilbits = r_stencilbits->integer;

	SDL_GL_SetAttribute( SDL_GL_CONTEXT_MAJOR_VERSION, 2 );
	SDL_GL_SetAttribute( SDL_GL_CONTEXT_MINOR_VERSION, 1 );
	SDL_GL_SetAttribute( SDL_GL_CONTEXT_PROFILE_MASK, 0 );	// legacy / compatibility: fixed function
	SDL_GL_SetAttribute( SDL_GL_RED_SIZE, colorbits == 16 ? 5 : 8 );
	SDL_GL_SetAttribute( SDL_GL_GREEN_SIZE, colorbits == 16 ? 6 : 8 );
	SDL_GL_SetAttribute( SDL_GL_BLUE_SIZE, colorbits == 16 ? 5 : 8 );
	SDL_GL_SetAttribute( SDL_GL_ALPHA_SIZE, 0 );
	SDL_GL_SetAttribute( SDL_GL_DEPTH_SIZE, depthbits );
	SDL_GL_SetAttribute( SDL_GL_STENCIL_SIZE, stencilbits );
	SDL_GL_SetAttribute( SDL_GL_DOUBLEBUFFER, 1 );
	SDL_GL_SetAttribute( SDL_GL_STEREO, 0 );

	flags = SDL_WINDOW_OPENGL;
	if ( vid_hidden->integer ) {
		// agent runs: a hidden window; with r_fullscreen 1 the renderer is told it
		// is fullscreen, so it renders like the fullscreen game (overbright bits:
		// tr_image.c:R_SetColorMappings never uses them in a window)
		flags |= SDL_WINDOW_HIDDEN;
		hidden_fullscreen = fullscreen;
		fullscreen = qfalse;
	}
	if ( fullscreen ) {
		flags |= SDL_WINDOW_FULLSCREEN;		// a real mode change, like the original
	}

	sdl_window = SDL_CreateWindow( WINDOW_TITLE, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
		glConfig.vidWidth, glConfig.vidHeight, flags );
	if ( !sdl_window && stencilbits ) {
		ri.Printf( PRINT_ALL, "...no stencil buffer, retrying without\n" );
		SDL_GL_SetAttribute( SDL_GL_STENCIL_SIZE, 0 );
		sdl_window = SDL_CreateWindow( WINDOW_TITLE, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
			glConfig.vidWidth, glConfig.vidHeight, flags );
	}
	if ( !sdl_window ) {
		ri.Printf( PRINT_ALL, "...SDL_CreateWindow failed: %s\n", SDL_GetError() );
		return fullscreen ? RSERR_INVALID_FULLSCREEN : RSERR_INVALID_MODE;
	}

	sdl_context = SDL_GL_CreateContext( sdl_window );
	if ( !sdl_context ) {
		ri.Printf( PRINT_ALL, "...SDL_GL_CreateContext failed: %s\n", SDL_GetError() );
		SDL_DestroyWindow( sdl_window );
		sdl_window = NULL;
		return RSERR_INVALID_MODE;
	}
	SDL_GL_MakeCurrent( sdl_window, sdl_context );
	if ( SDL_GL_SetSwapInterval( r_swapInterval->integer ) < 0 ) {
		ri.Printf( PRINT_ALL, "...SDL_GL_SetSwapInterval failed: %s\n", SDL_GetError() );
	}

	// the renderer draws at the drawable size (a fullscreen mode may not match
	// the request exactly)
	SDL_GL_GetDrawableSize( sdl_window, &w, &h );
	if ( w > 0 && h > 0 && ( w != glConfig.vidWidth || h != glConfig.vidHeight ) ) {
		ri.Printf( PRINT_ALL, "...drawable is %d x %d\n", w, h );
		glConfig.vidWidth = w;
		glConfig.vidHeight = h;
	}

	SDL_GL_GetAttribute( SDL_GL_RED_SIZE, &r );
	SDL_GL_GetAttribute( SDL_GL_GREEN_SIZE, &g );
	SDL_GL_GetAttribute( SDL_GL_BLUE_SIZE, &b );
	SDL_GL_GetAttribute( SDL_GL_DEPTH_SIZE, &d );
	SDL_GL_GetAttribute( SDL_GL_STENCIL_SIZE, &s );
	glConfig.colorBits = r + g + b;
	glConfig.depthBits = d;
	glConfig.stencilBits = s;
	glConfig.isFullscreen = fullscreen || hidden_fullscreen;
	glConfig.stereoEnabled = qfalse;
	{
		SDL_DisplayMode dm;
		glConfig.displayFrequency = SDL_GetWindowDisplayMode( sdl_window, &dm ) == 0 ? dm.refresh_rate : 0;
	}
	ri.Printf( PRINT_ALL, "Using %d/%d/%d Color bits, %d depth, %d stencil display.\n", r, g, b, d, s );

	glstring = (const char *) qglGetString( GL_RENDERER );
	ri.Printf( PRINT_ALL, "GL_RENDERER: %s\n", glstring ? glstring : "(null)" );

	return RSERR_OK;
}

/*
** GLW_InitExtensions -- same extensions and cvars as unix/linux_glimp.c
*/
static void GLW_InitExtensions( void ) {
	if ( !r_allowExtensions->integer ) {
		ri.Printf( PRINT_ALL, "*** IGNORING OPENGL EXTENSIONS ***\n" );
		return;
	}

	ri.Printf( PRINT_ALL, "Initializing OpenGL extensions\n" );

	// GL_S3_s3tc
	if ( Q_stristr( glConfig.extensions_string, "GL_S3_s3tc" ) ) {
		if ( r_ext_compressed_textures->value ) {
			glConfig.textureCompression = TC_S3TC;
			ri.Printf( PRINT_ALL, "...using GL_S3_s3tc\n" );
		} else {
			glConfig.textureCompression = TC_NONE;
			ri.Printf( PRINT_ALL, "...ignoring GL_S3_s3tc\n" );
		}
	} else {
		glConfig.textureCompression = TC_NONE;
		ri.Printf( PRINT_ALL, "...GL_S3_s3tc not found\n" );
	}

	// GL_EXT_texture_env_add
	glConfig.textureEnvAddAvailable = qfalse;
	if ( Q_stristr( glConfig.extensions_string, "EXT_texture_env_add" ) ) {
		if ( r_ext_texture_env_add->integer ) {
			glConfig.textureEnvAddAvailable = qtrue;
			ri.Printf( PRINT_ALL, "...using GL_EXT_texture_env_add\n" );
		} else {
			glConfig.textureEnvAddAvailable = qfalse;
			ri.Printf( PRINT_ALL, "...ignoring GL_EXT_texture_env_add\n" );
		}
	} else {
		ri.Printf( PRINT_ALL, "...GL_EXT_texture_env_add not found\n" );
	}

	// GL_ARB_multitexture
	qglMultiTexCoord2fARB = NULL;
	qglActiveTextureARB = NULL;
	qglClientActiveTextureARB = NULL;
	if ( Q_stristr( glConfig.extensions_string, "GL_ARB_multitexture" ) ) {
		if ( r_ext_multitexture->value ) {
			qglMultiTexCoord2fARB = SDL_GL_GetProcAddress( "glMultiTexCoord2fARB" );
			qglActiveTextureARB = SDL_GL_GetProcAddress( "glActiveTextureARB" );
			qglClientActiveTextureARB = SDL_GL_GetProcAddress( "glClientActiveTextureARB" );

			if ( qglActiveTextureARB ) {
				qglGetIntegerv( GL_MAX_ACTIVE_TEXTURES_ARB, &glConfig.maxActiveTextures );

				if ( glConfig.maxActiveTextures > 1 ) {
					ri.Printf( PRINT_ALL, "...using GL_ARB_multitexture\n" );
				} else {
					qglMultiTexCoord2fARB = NULL;
					qglActiveTextureARB = NULL;
					qglClientActiveTextureARB = NULL;
					ri.Printf( PRINT_ALL, "...not using GL_ARB_multitexture, < 2 texture units\n" );
				}
			}
		} else {
			ri.Printf( PRINT_ALL, "...ignoring GL_ARB_multitexture\n" );
		}
	} else {
		ri.Printf( PRINT_ALL, "...GL_ARB_multitexture not found\n" );
	}

	// GL_EXT_compiled_vertex_array
	qglLockArraysEXT = NULL;
	qglUnlockArraysEXT = NULL;
	if ( Q_stristr( glConfig.extensions_string, "GL_EXT_compiled_vertex_array" ) ) {
		if ( r_ext_compiled_vertex_array->value ) {
			ri.Printf( PRINT_ALL, "...using GL_EXT_compiled_vertex_array\n" );
			qglLockArraysEXT = SDL_GL_GetProcAddress( "glLockArraysEXT" );
			qglUnlockArraysEXT = SDL_GL_GetProcAddress( "glUnlockArraysEXT" );
			if ( !qglLockArraysEXT || !qglUnlockArraysEXT ) {
				ri.Error( ERR_FATAL, "bad getprocaddress" );
			}
		} else {
			ri.Printf( PRINT_ALL, "...ignoring GL_EXT_compiled_vertex_array\n" );
		}
	} else {
		ri.Printf( PRINT_ALL, "...GL_EXT_compiled_vertex_array not found\n" );
	}

	// GL_NV_fog_distance
	if ( Q_stristr( glConfig.extensions_string, "GL_NV_fog_distance" ) ) {
		if ( r_ext_NV_fog_dist->integer ) {
			glConfig.NVFogAvailable = qtrue;
			ri.Printf( PRINT_ALL, "...using GL_NV_fog_distance\n" );
		} else {
			ri.Printf( PRINT_ALL, "...ignoring GL_NV_fog_distance\n" );
			ri.Cvar_Set( "r_ext_NV_fog_dist", "0" );
		}
	} else {
		ri.Printf( PRINT_ALL, "...GL_NV_fog_distance not found\n" );
		ri.Cvar_Set( "r_ext_NV_fog_dist", "0" );
	}
}

static void GLW_InitGamma( void ) {
	Uint16 ramp[3][256];

	glConfig.deviceSupportsGamma = qfalse;
	if ( r_ignorehwgamma->integer ) {
		ri.Printf( PRINT_ALL, "...ignoring hardware gamma\n" );
		return;
	}
	if ( SDL_GetWindowGammaRamp( sdl_window, ramp[0], ramp[1], ramp[2] ) == 0 ) {
		glConfig.deviceSupportsGamma = qtrue;
		ri.Printf( PRINT_ALL, "...using hardware gamma%s\n",
			GLimp_WindowHidden() ? " (hidden window: not applied to the display)" : "" );
	} else {
		ri.Printf( PRINT_ALL, "...hardware gamma not available: %s\n", SDL_GetError() );
	}
}

/*
** GLimp_Init
*/
void GLimp_Init( void ) {
	char	buf[1024];
	cvar_t	*lastValidRenderer = ri.Cvar_Get( "r_lastValidRenderer", "(uninitialized)", CVAR_ARCHIVE );
	int		err;

	vid_hidden = ri.Cvar_Get( "vid_hidden", "0", 0 );

	if ( !SDL_WasInit( SDL_INIT_VIDEO ) && SDL_InitSubSystem( SDL_INIT_VIDEO ) < 0 ) {
		ri.Error( ERR_FATAL, "GLimp_Init() - SDL video init failed: %s\n", SDL_GetError() );
	}

	err = GLW_SetMode( r_mode->integer, r_fullscreen->integer );
	if ( err == RSERR_INVALID_FULLSCREEN ) {
		ri.Printf( PRINT_ALL, "...WARNING: fullscreen unavailable in this mode, trying a window\n" );
		ri.Cvar_Set( "r_fullscreen", "0" );
		r_fullscreen->modified = qfalse;
		err = GLW_SetMode( r_mode->integer, qfalse );
	}
	if ( err != RSERR_OK && r_mode->integer != 3 ) {
		ri.Printf( PRINT_ALL, "...WARNING: could not set mode %d, falling back to mode 3\n", r_mode->integer );
		ri.Cvar_Set( "r_mode", "3" );
		r_mode->modified = qfalse;
		err = GLW_SetMode( 3, qfalse );
	}
	if ( err != RSERR_OK ) {
		ri.Error( ERR_FATAL, "GLimp_Init() - could not load OpenGL subsystem\n" );
	}

	// This values force the UI to disable driver selection
	glConfig.driverType = GLDRV_ICD;
	glConfig.hardwareType = GLHW_GENERIC;

	// get our config strings
	Q_strncpyz( glConfig.vendor_string, (const char *) qglGetString( GL_VENDOR ), sizeof( glConfig.vendor_string ) );
	Q_strncpyz( glConfig.renderer_string, (const char *) qglGetString( GL_RENDERER ), sizeof( glConfig.renderer_string ) );
	if ( *glConfig.renderer_string && glConfig.renderer_string[strlen( glConfig.renderer_string ) - 1] == '\n' ) {
		glConfig.renderer_string[strlen( glConfig.renderer_string ) - 1] = 0;
	}
	Q_strncpyz( glConfig.version_string, (const char *) qglGetString( GL_VERSION ), sizeof( glConfig.version_string ) );
	Q_strncpyz( glConfig.extensions_string, (const char *) qglGetString( GL_EXTENSIONS ), sizeof( glConfig.extensions_string ) );

	// chipset specific configuration (as in linux_glimp.c, minus the 1999 chipsets)
	Q_strncpyz( buf, glConfig.renderer_string, sizeof( buf ) );
	strlwr( buf );
	if ( Q_stricmp( lastValidRenderer->string, glConfig.renderer_string ) ) {
		glConfig.hardwareType = GLHW_GENERIC;
		ri.Cvar_Set( "r_textureMode", "GL_LINEAR_MIPMAP_NEAREST" );
		ri.Cvar_Set( "r_picmip", "1" );
	}
	ri.Cvar_Set( "r_lastValidRenderer", glConfig.renderer_string );

	GLW_InitExtensions();
	GLW_InitGamma();

	IN_Init();	// the mouse grab needs the window
}

/*
** GLimp_EndFrame
*/
void GLimp_EndFrame( void ) {
	Uint64 t0;

	Agent_RendererFrameEnd();	// agent captures and counters (agent_ref.c)

	t0 = SDL_GetPerformanceCounter();
	// don't flip if drawing to front buffer
	if ( Q_stricmp( r_drawBuffer->string, "GL_FRONT" ) != 0 ) {
		SDL_GL_SwapWindow( sdl_window );
	}
	Agent_RendererSwapDone( ( SDL_GetPerformanceCounter() - t0 ) * 1000.0 / SDL_GetPerformanceFrequency() );

	if ( r_swapInterval->modified ) {
		r_swapInterval->modified = qfalse;
		SDL_GL_SetSwapInterval( r_swapInterval->integer );
	}
}

/*
** SMP: not built (no SMP define), like the default Linux build.
*/
qboolean GLimp_SpawnRenderThread( void (*function)( void ) ) {
	return qfalse;
}

void *GLimp_RendererSleep( void ) {
	return NULL;
}

void GLimp_FrontEndSleep( void ) {
}

void GLimp_WakeRenderer( void *data ) {
}
