/*
** agent_ref.c -- renderer side of the agent tooling (sdl/agent.c).
**
** NOT part of id's Return to Castle Wolfenstein.  sdl_glimp.c:GLimp_EndFrame calls
** Agent_RendererFrameEnd() right before the buffer swap: it writes a requested
** capture (the back buffer as PNG/BMP, gamma corrected like RB_TakeScreenshot)
** and, while agent_stats is set, copies the renderer's own counters
** (tr.pc, backEnd.pc: what r_speeds prints).  Nothing here changes rendering.
**
** This program is free software; you can redistribute it and/or modify it
** under the terms of the GNU General Public License version 3 or later.
*/

#include <SDL.h>
#include <zlib.h>

#include "../renderer/tr_local.h"
#include "sdl_local.h"
#include "agent_ref.h"

extern int		r_numentities, r_numdlights, r_numpolys, r_numpolyverts;	// tr_scene.c

agentRefState_t	agentRef;

static char		capture_path[MAX_OSPATH];
static qboolean	stats_on;

static frontEndCounters_t	fe_pc;
static int					fe_entities, fe_dlights, fe_polys, fe_polyverts, fe_viewcluster;

double Agent_Now( void ) {
	return (double) SDL_GetPerformanceCounter() / (double) SDL_GetPerformanceFrequency();
}

void AgentRef_Init( void ) {
}

void AgentRef_RequestCapture( const char *path ) {
	Q_strncpyz( capture_path, path, sizeof( capture_path ) );
}

qboolean AgentRef_CapturePending( void ) {
	return capture_path[0] != 0;
}

void AgentRef_CancelCapture( void ) {
	capture_path[0] = 0;
}

void AgentRef_SetStats( qboolean on ) {
	stats_on = on;
	agentRef.stats.count = 0;
}

/*
** RE_EndFrame -> R_IssueRenderCommands -> R_PerformanceCounters clears the
** front end counters before the back end runs, so they are copied here
** (called by agent.c's re.EndFrame wrapper).
*/
void AgentRef_FrontEndSnapshot( void ) {
	fe_pc = tr.pc;
	fe_entities = r_numentities;
	fe_dlights = r_numdlights;
	fe_polys = r_numpolys;
	fe_polyverts = r_numpolyverts;
	fe_viewcluster = tr.viewCluster;
}

static void AddStat( const char *name, double v ) {
	agentRStats_t *s = &agentRef.stats;

	if ( s->count < AGENT_MAX_RSTATS ) {
		s->names[s->count] = name;
		s->values[s->count] = v;
		s->count++;
	}
}

static void CollectStats( void ) {
	agentRef.stats.count = 0;
	// what r_speeds 1 prints (tr_cmds.c:R_PerformanceCounters)
	AddStat( "shaders", backEnd.pc.c_shaders );
	AddStat( "surfaces", backEnd.pc.c_surfaces );
	AddStat( "leafs", fe_pc.c_leafs );
	AddStat( "vertexes", backEnd.pc.c_vertexes );
	AddStat( "triangles", backEnd.pc.c_indexes / 3 );
	AddStat( "triangles_total", backEnd.pc.c_totalIndexes / 3 );	// incl. extra passes
	AddStat( "texture_mb", R_SumOfUsedImages() / 1000000.0 );
	AddStat( "overdraw", ( glConfig.vidWidth * glConfig.vidHeight ) > 0 ?
		backEnd.pc.c_overDraw / (double)( glConfig.vidWidth * glConfig.vidHeight ) : 0 );
	// r_speeds 2: culling of patches and md3 models
	AddStat( "cull_patch_sphere_in", fe_pc.c_sphere_cull_patch_in );
	AddStat( "cull_patch_sphere_clip", fe_pc.c_sphere_cull_patch_clip );
	AddStat( "cull_patch_sphere_out", fe_pc.c_sphere_cull_patch_out );
	AddStat( "cull_patch_box_in", fe_pc.c_box_cull_patch_in );
	AddStat( "cull_patch_box_clip", fe_pc.c_box_cull_patch_clip );
	AddStat( "cull_patch_box_out", fe_pc.c_box_cull_patch_out );
	AddStat( "cull_md3_sphere_in", fe_pc.c_sphere_cull_md3_in );
	AddStat( "cull_md3_sphere_clip", fe_pc.c_sphere_cull_md3_clip );
	AddStat( "cull_md3_sphere_out", fe_pc.c_sphere_cull_md3_out );
	AddStat( "cull_md3_box_in", fe_pc.c_box_cull_md3_in );
	AddStat( "cull_md3_box_clip", fe_pc.c_box_cull_md3_clip );
	AddStat( "cull_md3_box_out", fe_pc.c_box_cull_md3_out );
	// r_speeds 4 and 6: dynamic lights and flares
	AddStat( "dlight_surfaces", fe_pc.c_dlightSurfaces );
	AddStat( "dlight_surfaces_culled", fe_pc.c_dlightSurfacesCulled );
	AddStat( "dlight_vertexes", backEnd.pc.c_dlightVertexes );
	AddStat( "dlight_triangles", backEnd.pc.c_dlightIndexes / 3 );
	AddStat( "flare_adds", backEnd.pc.c_flareAdds );
	AddStat( "flare_tests", backEnd.pc.c_flareTests );
	AddStat( "flare_renders", backEnd.pc.c_flareRenders );
	// scene contents added by cgame this frame (tr_scene.c)
	AddStat( "refentities", fe_entities );
	AddStat( "dlights", fe_dlights );
	AddStat( "polys", fe_polys );	// marks, particles, sprites
	AddStat( "polyverts", fe_polyverts );
	AddStat( "view_cluster", fe_viewcluster );
}

/* ---------------------------------------------------------------------- */

static void put32be( FILE *f, unsigned v ) {
	fputc( v >> 24, f ); fputc( v >> 16, f ); fputc( v >> 8, f ); fputc( v, f );
}

static void png_chunk( FILE *f, const char *type, const byte *data, unsigned len ) {
	uLong crc = crc32( 0, (const Bytef *) type, 4 );

	if ( len ) {
		crc = crc32( crc, data, len );
	}
	put32be( f, len );
	fwrite( type, 1, 4, f );
	if ( len ) {
		fwrite( data, 1, len, f );
	}
	put32be( f, (unsigned) crc );
}

static qboolean WritePNG( const char *path, const byte *rgb, int w, int h ) {
	static const byte sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
	byte	ihdr[13];
	byte	*raw, *z;
	uLongf	zlen;
	size_t	rawlen = (size_t)( w * 3 + 1 ) * h;
	int		y;
	FILE	*f;

	raw = malloc( rawlen );
	zlen = compressBound( rawlen );
	z = malloc( zlen );
	if ( !raw || !z ) {
		free( raw ); free( z );
		return qfalse;
	}
	for ( y = 0; y < h; y++ ) {
		raw[y * ( w * 3 + 1 )] = 0;	// filter: none
		memcpy( raw + y * ( w * 3 + 1 ) + 1, rgb + (size_t) y * w * 3, w * 3 );
	}
	if ( compress2( z, &zlen, raw, rawlen, 6 ) != Z_OK ) {
		free( raw ); free( z );
		return qfalse;
	}
	f = fopen( path, "wb" );
	if ( !f ) {
		free( raw ); free( z );
		return qfalse;
	}
	ihdr[0] = w >> 24; ihdr[1] = w >> 16; ihdr[2] = w >> 8; ihdr[3] = w;
	ihdr[4] = h >> 24; ihdr[5] = h >> 16; ihdr[6] = h >> 8; ihdr[7] = h;
	ihdr[8] = 8;	// bit depth
	ihdr[9] = 2;	// RGB
	ihdr[10] = ihdr[11] = ihdr[12] = 0;
	fwrite( sig, 1, 8, f );
	png_chunk( f, "IHDR", ihdr, 13 );
	png_chunk( f, "IDAT", z, (unsigned) zlen );
	png_chunk( f, "IEND", NULL, 0 );
	fclose( f );
	free( raw ); free( z );
	return qtrue;
}

static void put32le( FILE *f, unsigned v ) {
	fputc( v, f ); fputc( v >> 8, f ); fputc( v >> 16, f ); fputc( v >> 24, f );
}

static qboolean WriteBMP( const char *path, const byte *rgb, int w, int h ) {
	int		pad = ( 4 - ( w * 3 ) % 4 ) % 4;
	int		x, y;
	FILE	*f = fopen( path, "wb" );

	if ( !f ) {
		return qfalse;
	}
	fputc( 'B', f ); fputc( 'M', f );
	put32le( f, 54 + ( w * 3 + pad ) * h );
	put32le( f, 0 );
	put32le( f, 54 );
	put32le( f, 40 );
	put32le( f, w );
	put32le( f, h );
	fputc( 1, f ); fputc( 0, f );		// planes
	fputc( 24, f ); fputc( 0, f );		// bpp
	put32le( f, 0 );
	put32le( f, ( w * 3 + pad ) * h );
	put32le( f, 2835 ); put32le( f, 2835 );
	put32le( f, 0 ); put32le( f, 0 );
	for ( y = h - 1; y >= 0; y-- ) {	// bottom-up
		const byte *row = rgb + (size_t) y * w * 3;
		for ( x = 0; x < w; x++ ) {
			fputc( row[x * 3 + 2], f ); fputc( row[x * 3 + 1], f ); fputc( row[x * 3 + 0], f );
		}
		for ( x = 0; x < pad; x++ ) {
			fputc( 0, f );
		}
	}
	fclose( f );
	return qtrue;
}

static void WriteCapture( void ) {
	int			w = glConfig.vidWidth, h = glConfig.vidHeight;
	size_t		rowlen = (size_t) w * 3;
	byte		*buf, *flipped;
	const char	*ext;
	qboolean	ok;
	int			y;

	buf = malloc( rowlen * h );
	flipped = malloc( rowlen * h );
	if ( !buf || !flipped ) {
		free( buf ); free( flipped );
		ri.Printf( PRINT_ALL, "agent: out of memory for a capture\n" );
		capture_path[0] = 0;
		return;
	}
	qglPixelStorei( GL_PACK_ALIGNMENT, 1 );
	qglReadBuffer( GL_BACK );
	qglReadPixels( 0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, buf );
	qglPixelStorei( GL_PACK_ALIGNMENT, 4 );
	for ( y = 0; y < h; y++ ) {
		memcpy( flipped + (size_t) y * rowlen, buf + (size_t)( h - 1 - y ) * rowlen, rowlen );
	}
	// the same gamma correction as tr_init.c:RB_TakeScreenshot (the display
	// shows the frame through the hardware gamma ramp)
	if ( ( tr.overbrightBits > 0 ) && glConfig.deviceSupportsGamma ) {
		R_GammaCorrect( flipped, (int)( rowlen * h ) );
	}

	ext = strrchr( capture_path, '.' );
	if ( ext && !Q_stricmp( ext, ".bmp" ) ) {
		ok = WriteBMP( capture_path, flipped, w, h );
	} else {
		ok = WritePNG( capture_path, flipped, w, h );
	}
	if ( ok ) {
		ri.Printf( PRINT_ALL, "agent: captured %dx%d frame to %s\n", w, h, capture_path );
	} else {
		ri.Printf( PRINT_ALL, "agent: failed to write %s\n", capture_path );
	}
	free( buf );
	free( flipped );
	capture_path[0] = 0;
}

/*
** GLimp_EndFrame, right before the swap: the frame is complete in the back buffer
*/
void Agent_RendererFrameEnd( void ) {
	agentRef.frames++;
	agentRef.frameEndTime = Agent_Now();
	if ( !agentRef.glRenderer[0] ) {
		Q_strncpyz( agentRef.glRenderer, glConfig.renderer_string, sizeof( agentRef.glRenderer ) );
		Q_strncpyz( agentRef.glVersion, glConfig.version_string, sizeof( agentRef.glVersion ) );
	}
	if ( stats_on ) {
		CollectStats();
	}
	if ( capture_path[0] ) {
		WriteCapture();
	}
}

void Agent_RendererSwapDone( double swapMs ) {
	agentRef.swapMs = swapMs;
}
