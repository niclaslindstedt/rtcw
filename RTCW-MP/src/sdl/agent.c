/*
** agent.c -- automation / debug commands for driving the game from scripts
** (SDL port addition, NOT part of id's Return to Castle Wolfenstein).  Same interface
** as the Quake 1-3 ports (../quake, ../quake2, ../quake3) and tools/agentshot.py.
**
** Commands
**   setpos x y z [pitch yaw roll]   move the local player (needs a local server)
**   getpos                          print "setpos ..." for the current position
**   agent_when_ready <cmds>         run <cmds> once in the game (first snapshot,
**                                   3D view drawn, no menu or console) + agent_settle frames
**   agent_sleep <frames> <cmds>     run <cmds> after <frames> rendered frames
**   agent_capture <file.png>        save the next finished frame (PNG; .bmp also works)
**   agent_bench <frames> <file>     measure frames, write JSON stats (+ state)
**   agent_info [file]               print / write JSON with the current state
**   agent_pause [0|1]               freeze the world: cl_paused, what the single
**                                   player menu does (server/sv_main.c:SV_CheckPaused)
**   agent_quit                      exit immediately (no wolfconfig.cfg write)
**   agent_key <key>                 press and release a key (e.g. MOUSE1, ESCAPE, SPACE)
**   +set agent_team "<args>"        multiplayer: when the limbo menu shows for a spectator,
**                                   run "team <args>" (e.g. "r 0 3 4 0": axis soldier, MP40;
**                                   game/g_cmds.c:Cmd_Team_f) and close the menu

**
** Quote multi-command text: agent_sleep 10 "give railgun; weapon 7"
**
** Pieces elsewhere (all in src/sdl/):
**   agent_sv.c     server half of setpos/getpos (server.h and client.h can't be mixed)
**   agent_ref.c    renderer half: captures and renderer counters at GLimp_EndFrame
**   sys_sdl.c      calls Agent_Init in Sys_Init and Agent_Frame after every Com_Frame
**   sdl_glimp.c    calls the agent_ref.c hooks around the buffer swap, +set vid_hidden 1
** This file wraps re.BeginFrame / re.RenderScene / re.EndFrame (the renderer's
** export table, client/cl_main.c:CL_InitRef) to time frames; no id file is
** changed for the tooling.
**
** This program is free software; you can redistribute it and/or modify it
** under the terms of the GNU General Public License version 3 or later.
*/

#include "../client/client.h"
#include "sdl_local.h"
#include "agent_ref.h"

#include <unistd.h>

int Agent_SV_WriteSharedEnts( const char *path, const char *prefix );	// agent_sv.c
double Agent_SV_LevelTime( void );
void Agent_SV_GameStarted( void );
qboolean Agent_SV_SetPos( const vec3_t origin, const vec3_t angles );	// agent_sv.c
qboolean Agent_SV_GetPos( vec3_t origin, vec3_t angles );
int Key_StringToKeynum( char *str );	// client/cl_keys.c (not in keys.h)

#define MAX_PENDING		64
#define AGENT_PATH		1024

typedef struct {
	int		frames;			// frames left; -1 = waiting for "ready"
	int		settle;			// frames counted while ready
	char	text[1024];
} pending_t;

static pending_t	pending[MAX_PENDING];
static int			numpending;

static cvar_t		*agent_settle;
static cvar_t		*agent_team;
static int			team_sent_frame;

static int			last_frames;
static int			capture_wait;

/* renderer wrappers */
static void	( *orig_BeginFrame )( stereoFrame_t stereoFrame );
static void	( *orig_RenderScene )( const refdef_t *fd );
static void	( *orig_EndFrame )( int *frontEndMsec, int *backEndMsec );

static double	t_begin, t_end;
static qboolean	frame_3d;			// a world scene was rendered this frame
static qboolean	have_view;
static refdef_t	last_view;			// the last world scene (cgame's main view)

typedef struct {
	int		frames_left, frames_total;
	char	path[AGENT_PATH];
	double	last_time;
	double	frame_ms_sum, frame_ms_min, frame_ms_max;
	double	render_ms_sum, render_ms_min, render_ms_max;
	double	backend_ms_sum, present_ms_sum;
	int		samples, frame_samples, frames_3d;
	int		nkeys;
	const char	*keys[AGENT_MAX_RSTATS];
	double	sums[AGENT_MAX_RSTATS];
	double	maxs[AGENT_MAX_RSTATS];
} bench_t;

static bench_t	bench;
static double	frame_render_ms, frame_backend_ms;

// game/bg_public.h:weapon_t
static const char *weapon_names[] = {
	"none", "knife", "luger", "mp40", "mauser", "fg42", "grenade", "panzerfaust", "venom",
	"flamethrower", "tesla", "speargun", "knife2", "colt", "thompson", "garand", "bar",
	"pineapple", "rocket_launcher", "sniperrifle", "snooperscope", "venom_full", "speargun_co2",
	"fg42scope", "bar2", "sten", "medic_syringe", "ammo", "arty", "silencer", "akimbo", "cross",
	"dynamite", "dynamite2", "prox", "monster_attack1", "monster_attack2", "monster_attack3",
	"smoketrail", "gauntlet", "sniper", "mortar", "medkit", "pliers", "smoke_grenade", "binoculars"
};

/*
=============================================================================
renderer wrappers
=============================================================================
*/

static void Agent_BeginFrame( stereoFrame_t stereoFrame ) {
	t_begin = Agent_Now();
	frame_3d = qfalse;
	orig_BeginFrame( stereoFrame );
}

static void Agent_RenderScene( const refdef_t *fd ) {
	if ( !( fd->rdflags & RDF_NOWORLDMODEL ) ) {
		frame_3d = qtrue;
		last_view = *fd;
		have_view = qtrue;
	}
	orig_RenderScene( fd );
}

static void Agent_EndFrame( int *frontEndMsec, int *backEndMsec ) {
	t_end = Agent_Now();
	AgentRef_FrontEndSnapshot();
	orig_EndFrame( frontEndMsec, backEndMsec );
}

// CL_InitRef fills "re" again on every vid_restart
static void Agent_HookRenderer( void ) {
	if ( re.BeginFrame && re.BeginFrame != Agent_BeginFrame ) {
		orig_BeginFrame = re.BeginFrame;
		re.BeginFrame = Agent_BeginFrame;
	}
	if ( re.RenderScene && re.RenderScene != Agent_RenderScene ) {
		orig_RenderScene = re.RenderScene;
		re.RenderScene = Agent_RenderScene;
	}
	if ( re.EndFrame && re.EndFrame != Agent_EndFrame ) {
		orig_EndFrame = re.EndFrame;
		re.EndFrame = Agent_EndFrame;
	}
}

/*
=============================================================================
helpers
=============================================================================
*/

// text after the first <skip> tokens of the command line, unquoted if it is
// a single quoted string
// (Wolf's cmd.c keeps no copy of the raw command line, unlike Quake III's
// Cmd_Cmd, so the tokens are joined again; a single remaining token (a quoted
// string) is returned as it is, other tokens with spaces are quoted)
static char *Agent_ArgsAfter( int skip ) {
	static char	buf[1024];
	int			i, argc = Cmd_Argc();

	buf[0] = 0;
	if ( argc == skip + 2 ) {
		Q_strncpyz( buf, Cmd_Argv( skip + 1 ), sizeof( buf ) );
		return buf;
	}
	for ( i = skip + 1; i < argc; i++ ) {
		const char	*a = Cmd_Argv( i );
		qboolean	quote = strchr( a, ' ' ) != NULL;

		if ( buf[0] ) {
			Q_strcat( buf, sizeof( buf ), " " );
		}
		if ( quote ) {
			Q_strcat( buf, sizeof( buf ), "\"" );
		}
		Q_strcat( buf, sizeof( buf ), a );
		if ( quote ) {
			Q_strcat( buf, sizeof( buf ), "\"" );
		}
	}
	return buf;
}

static void Agent_Queue( int frames, const char *text ) {
	if ( numpending == MAX_PENDING ) {
		Com_Printf( "agent: too many pending commands\n" );
		return;
	}
	pending[numpending].frames = frames;
	pending[numpending].settle = 0;
	Q_strncpyz( pending[numpending].text, text, sizeof( pending[0].text ) );
	numpending++;
}

static qboolean Agent_InGame( void ) {
	return cls.state == CA_ACTIVE && cl.snap.valid && cls.cgameStarted;
}

// in the game, no menu, no console (unless it was opened by a command)
static qboolean Agent_Ready( void ) {
	return Agent_InGame() && !( cls.keyCatchers & ( KEYCATCH_UI | KEYCATCH_CONSOLE ) );
}

static void Agent_GetPosition( vec3_t origin, vec3_t angles ) {
	if ( !Agent_SV_GetPos( origin, angles ) ) {
		VectorCopy( cl.snap.ps.origin, origin );
		VectorCopy( cl.snap.ps.viewangles, angles );
	}
}

static const char *Agent_ServerInfo( const char *key ) {
	const char *info = cl.gameState.stringData + cl.gameState.stringOffsets[CS_SERVERINFO];
	return Info_ValueForKey( info, key );
}

static void Agent_WriteJSONString( FILE *f, const char *s ) {
	fputc( '"', f );
	for ( ; s && *s; s++ ) {
		unsigned char c = *s & 0x7f;
		if ( c == '"' || c == '\\' ) fprintf( f, "\\%c", c );
		else if ( c == '\n' ) fputs( "\\n", f );
		else if ( c < 32 ) fprintf( f, "\\u%04x", c );
		else fputc( c, f );
	}
	fputc( '"', f );
}

static void Agent_WriteState( FILE *f ) {
	playerState_t	*ps = &cl.snap.ps;
	vec3_t			origin, angles, eye;
	int				leaf = -1, cluster = -1, area = -1, contents = 0, i;
	const char		*message = "";
	qboolean		ingame = Agent_InGame();
	int				weapon = ps->weapon;

	Agent_GetPosition( origin, angles );
	if ( have_view ) {
		VectorCopy( last_view.vieworg, eye );
	} else {
		VectorCopy( origin, eye );
		eye[2] += ps->viewheight;
	}
	if ( ingame && cl.gameState.stringOffsets[CS_MESSAGE] ) {
		message = cl.gameState.stringData + cl.gameState.stringOffsets[CS_MESSAGE];
	}
	if ( ingame && CM_NumClusters() > 0 ) {
		leaf = CM_PointLeafnum( eye );
		cluster = CM_LeafCluster( leaf );
		area = CM_LeafArea( leaf );
		contents = CM_PointContents( eye, 0 );
	}

	fprintf( f, "  \"state\": {\n" );
	fprintf( f, "    \"game\": \"rtcw-mp\",\n" );
	fprintf( f, "    \"map\": " );
	Agent_WriteJSONString( f, ingame ? Agent_ServerInfo( "mapname" ) : "" );
	fprintf( f, ",\n    \"message\": " );
	Agent_WriteJSONString( f, message );
	fprintf( f, ",\n    \"gametype\": %d,\n", ingame ? atoi( Agent_ServerInfo( "g_gametype" ) ) : 0 );
	fprintf( f, "    \"in_game\": %s,\n", ingame ? "true" : "false" );
	fprintf( f, "    \"cls_state\": %d,\n", cls.state );
	fprintf( f, "    \"key_catchers\": %d,\n", cls.keyCatchers );
	fprintf( f, "    \"ui_menu\": %d,\n", uivm ? (int) VM_Call( uivm, UI_GET_ACTIVE_MENU ) : -1 );
	fprintf( f, "    \"origin\": [%.3f, %.3f, %.3f],\n", origin[0], origin[1], origin[2] );
	fprintf( f, "    \"eye\": [%.3f, %.3f, %.3f],\n", eye[0], eye[1], eye[2] );
	fprintf( f, "    \"angles\": [%.3f, %.3f, %.3f],\n", angles[0], angles[1], angles[2] );
	fprintf( f, "    \"setpos\": \"setpos %.1f %.1f %.1f %.1f %.1f %.1f\",\n",
		origin[0], origin[1], origin[2], angles[0], angles[1], angles[2] );
	fprintf( f, "    \"velocity\": [%.1f, %.1f, %.1f],\n", ps->velocity[0], ps->velocity[1], ps->velocity[2] );
	fprintf( f, "    \"viewheight\": %d,\n", ps->viewheight );
	fprintf( f, "    \"pm_type\": %d,\n", ps->pm_type );
	fprintf( f, "    \"weapon\": " );
	Agent_WriteJSONString( f, weapon >= 0 && weapon < (int)( sizeof( weapon_names ) / sizeof( weapon_names[0] ) )
		? weapon_names[weapon] : "unknown" );
	fprintf( f, ",\n    \"weapon_num\": %d,\n", weapon );
	fprintf( f, "    \"health\": %d,\n", ps->stats[STAT_HEALTH] );
	fprintf( f, "    \"armor\": %d,\n", ps->stats[STAT_ARMOR] );
	// ammo[] (reserve) and ammoclip[] are indexed by the ammo / clip index of a weapon
	// (bg_misc.c:BG_FindAmmoForWeapon, BG_FindClipForWeapon); for most weapons that is
	// the weapon number itself
	fprintf( f, "    \"ammo\": [" );
	for ( i = 0; i < WP_NUM_WEAPONS; i++ ) {
		fprintf( f, "%s%d", i ? ", " : "", ps->ammo[i] );
	}
	fprintf( f, "],\n    \"ammoclip\": [" );
	for ( i = 0; i < WP_NUM_WEAPONS; i++ ) {
		fprintf( f, "%s%d", i ? ", " : "", ps->ammoclip[i] );
	}
	fprintf( f, "],\n    \"weapons_owned\": [" );
	{
		int n = 0;
		for ( i = 1; i < WP_NUM_WEAPONS && i < (int)( sizeof( weapon_names ) / sizeof( weapon_names[0] ) ); i++ ) {
			if ( COM_BitCheck( ps->weapons, i ) ) {
				fprintf( f, "%s\"%s\"", n++ ? ", " : "", weapon_names[i] );
			}
		}
	}
	fprintf( f, "],\n" );
	fprintf( f, "    \"score\": %d,\n", ps->persistant[PERS_SCORE] );
	fprintf( f, "    \"team\": %d,\n", ps->persistant[PERS_TEAM] );
	fprintf( f, "    \"class\": %d,\n", ps->stats[STAT_PLAYER_CLASS] );
	fprintf( f, "    \"time\": %.3f,\n", cl.serverTime / 1000.0 );
	fprintf( f, "    \"paused\": %s,\n", cl_paused->integer ? "true" : "false" );
	fprintf( f, "    \"view_leaf\": %d,\n", leaf );
	fprintf( f, "    \"view_cluster\": %d,\n", cluster );
	fprintf( f, "    \"view_area\": %d,\n", area );
	fprintf( f, "    \"view_contents\": %d,\n", contents );
	fprintf( f, "    \"resolution\": [%d, %d],\n", cls.glconfig.vidWidth, cls.glconfig.vidHeight );
	if ( have_view ) {
		fprintf( f, "    \"refdef\": [%d, %d, %d, %d],\n", last_view.x, last_view.y, last_view.width, last_view.height );
		fprintf( f, "    \"fov\": [%.2f, %.2f],\n", last_view.fov_x, last_view.fov_y );
	}
	fprintf( f, "    \"cg_fov\": %g,\n", Cvar_VariableValue( "cg_fov" ) );
	fprintf( f, "    \"hud\": %s,\n", Cvar_VariableIntegerValue( "cg_draw2D" ) ? "true" : "false" );
	fprintf( f, "    \"gl_renderer\": " );
	Agent_WriteJSONString( f, agentRef.glRenderer );
	fprintf( f, ",\n    \"gl_version\": " );
	Agent_WriteJSONString( f, agentRef.glVersion );
	fprintf( f, "\n  }" );
}

/*
=============================================================================
commands
=============================================================================
*/

static void Agent_SetPos_f( void ) {
	vec3_t	origin, angles, cur;
	int		i;

	if ( Cmd_Argc() != 4 && Cmd_Argc() != 7 ) {
		Com_Printf( "usage: setpos x y z [pitch yaw roll]\n" );
		return;
	}
	for ( i = 0; i < 3; i++ ) {
		origin[i] = atof( Cmd_Argv( 1 + i ) );
	}
	if ( Cmd_Argc() == 7 ) {
		for ( i = 0; i < 3; i++ ) {
			angles[i] = atof( Cmd_Argv( 4 + i ) );
		}
	} else {
		Agent_GetPosition( cur, angles );
	}
	if ( !Agent_SV_SetPos( origin, angles ) ) {
		return;
	}
	Com_Printf( "setpos %.1f %.1f %.1f %.1f %.1f %.1f\n",
		origin[0], origin[1], origin[2], angles[0], angles[1], angles[2] );
}

static void Agent_GetPos_f( void ) {
	vec3_t origin, angles;

	Agent_GetPosition( origin, angles );
	Com_Printf( "setpos %.1f %.1f %.1f %.1f %.1f %.1f\n",
		origin[0], origin[1], origin[2], angles[0], angles[1], angles[2] );
}

static void Agent_WhenReady_f( void ) {
	if ( Cmd_Argc() < 2 ) {
		Com_Printf( "usage: agent_when_ready <commands>\n" );
		return;
	}
	Agent_Queue( -1, Agent_ArgsAfter( 0 ) );
}

static void Agent_Sleep_f( void ) {
	if ( Cmd_Argc() < 3 ) {
		Com_Printf( "usage: agent_sleep <frames> <commands>\n" );
		return;
	}
	Agent_Queue( atoi( Cmd_Argv( 1 ) ), Agent_ArgsAfter( 1 ) );
}

// agent_capture <file.png> [state.json]: with a second path, the state JSON of the same frame
static char capture_state[MAX_OSPATH];

static void Agent_Capture_f( void ) {
	if ( Cmd_Argc() < 2 ) {
		Com_Printf( "usage: agent_capture <file.png> [state.json]\n" );
		return;
	}
	if ( Cmd_Argc() == 3 ) {
		AgentRef_RequestCapture( Cmd_Argv( 1 ) );	// written at the end of the next frame
		Q_strncpyz( capture_state, Cmd_Argv( 2 ), sizeof( capture_state ) );
	} else {
		AgentRef_RequestCapture( Agent_ArgsAfter( 0 ) );
		capture_state[0] = 0;
	}
	capture_wait = 0;
}

static void Agent_Bench_f( void ) {
	if ( Cmd_Argc() < 3 ) {
		Com_Printf( "usage: agent_bench <frames> <file.json>\n" );
		return;
	}
	Com_Memset( &bench, 0, sizeof( bench ) );
	bench.frames_total = bench.frames_left = atoi( Cmd_Argv( 1 ) );
	if ( bench.frames_total <= 0 ) {
		bench.frames_total = bench.frames_left = 60;
	}
	Q_strncpyz( bench.path, Agent_ArgsAfter( 1 ), sizeof( bench.path ) );
	bench.frame_ms_min = bench.render_ms_min = 1e9;
	AgentRef_SetStats( qtrue );
}

static void Agent_Info_f( void ) {
	FILE *f;

	if ( Cmd_Argc() >= 2 ) {
		f = fopen( Agent_ArgsAfter( 0 ), "w" );
		if ( !f ) {
			Com_Printf( "agent_info: can't write %s\n", Agent_ArgsAfter( 0 ) );
			return;
		}
	} else {
		f = stdout;
	}
	fprintf( f, "{\n" );
	Agent_WriteState( f );
	fprintf( f, "\n}\n" );
	if ( f != stdout ) {
		fclose( f );
	} else {
		fflush( stdout );
	}
	Agent_GetPos_f();
}

static void Agent_Pause_f( void ) {
	int on = Cmd_Argc() < 2 ? !cl_paused->integer : atoi( Cmd_Argv( 1 ) );

	// cl_paused is CVAR_ROM for the console; the UI sets it the same way
	Cvar_Set( "cl_paused", on ? "1" : "0" );
}

static void Agent_Key_f( void ) {
	int key;

	if ( Cmd_Argc() != 2 ) {
		Com_Printf( "usage: agent_key <key>\n" );
		return;
	}
	key = Key_StringToKeynum( Cmd_Argv( 1 ) );
	if ( key < 0 ) {
		Com_Printf( "agent_key: unknown key %s\n", Cmd_Argv( 1 ) );
		return;
	}
	Sys_QueEvent( 0, SE_KEY, key, qtrue, 0, NULL );
	Sys_QueEvent( 0, SE_KEY, key, qfalse, 0, NULL );
}

static void Agent_Quit_f( void ) {
	fflush( stdout );
	fflush( stderr );
	_exit( 0 );		// skip CL_Shutdown: no wolfconfig.cfg write
}

/*
=============================================================================
frame hook (sys_sdl.c, after every Com_Frame)
=============================================================================
*/

static void Agent_BenchFinish( void ) {
	FILE	*f;
	int		n = bench.samples ? bench.samples : 1;
	int		n3 = bench.frames_3d ? bench.frames_3d : 1;
	int		fn = bench.frame_samples ? bench.frame_samples : 1;
	double	avg_frame = bench.frame_ms_sum / fn;
	double	avg_render = bench.render_ms_sum / n;
	double	avg_backend = bench.backend_ms_sum / n;
	double	avg_present = bench.present_ms_sum / n;
	int		k;

	AgentRef_SetStats( qfalse );

	f = fopen( bench.path, "w" );
	if ( !f ) {
		Com_Printf( "agent_bench: can't write %s\n", bench.path );
		return;
	}
	fprintf( f, "{\n" );
	fprintf( f, "  \"bench\": {\n" );
	fprintf( f, "    \"frames\": %d,\n", bench.samples );
	fprintf( f, "    \"frames_3d\": %d,\n", bench.frames_3d );
	fprintf( f, "    \"fps\": %.2f,\n", avg_frame > 0 ? 1000.0 / avg_frame : 0 );
	fprintf( f, "    \"fps_note\": \"fps is capped by com_maxfps (%d; vanilla default 85) in qcommon/common.c:Com_Frame, which waits for whole milliseconds (1000/%d = %d ms frames)%s; fps_uncapped = 1000/(render_ms+present_ms)\",\n",
		Cvar_VariableIntegerValue( "com_maxfps" ), Cvar_VariableIntegerValue( "com_maxfps" ),
		Cvar_VariableIntegerValue( "com_maxfps" ) > 0 ? 1000 / Cvar_VariableIntegerValue( "com_maxfps" ) : 0,
		Cvar_VariableIntegerValue( "r_swapInterval" ) ? " and by vsync (r_swapInterval 1)" : "" );
	fprintf( f, "    \"fps_uncapped\": %.2f,\n", ( avg_render + avg_present ) > 0 ? 1000.0 / ( avg_render + avg_present ) : 0 );
	fprintf( f, "    \"frame_ms\": {\"avg\": %.3f, \"min\": %.3f, \"max\": %.3f},\n", avg_frame,
		bench.frame_ms_min < 1e9 ? bench.frame_ms_min : 0, bench.frame_ms_max );
	fprintf( f, "    \"render_ms\": {\"avg\": %.3f, \"min\": %.3f, \"max\": %.3f, \"note\": \"re.BeginFrame to the buffer swap: the cgame module building the scene and 2D (native code), the renderer front end and back end; CPU time to issue GL commands\"},\n",
		avg_render, bench.render_ms_min < 1e9 ? bench.render_ms_min : 0, bench.render_ms_max );
	fprintf( f, "    \"backend_ms\": {\"avg\": %.3f, \"note\": \"re.EndFrame to the buffer swap: the render back end executing the command list (tr_backend.c)\"},\n", avg_backend );
	fprintf( f, "    \"present_ms\": {\"avg\": %.3f, \"note\": \"SDL_GL_SwapWindow (waits for the GPU)\"},\n", avg_present );
	fprintf( f, "    \"per_frame_avg\": {" );
	for ( k = 0; k < bench.nkeys; k++ ) {
		fprintf( f, "%s\n      \"%s\": %.2f", k ? "," : "", bench.keys[k], bench.sums[k] / n3 );
	}
	fprintf( f, "%s},\n", bench.nkeys ? "\n    " : "" );
	fprintf( f, "    \"per_frame_max\": {" );
	for ( k = 0; k < bench.nkeys; k++ ) {
		fprintf( f, "%s\n      \"%s\": %.2f", k ? "," : "", bench.keys[k], bench.maxs[k] );
	}
	fprintf( f, "%s},\n", bench.nkeys ? "\n    " : "" );
	fprintf( f, "    \"counters_note\": \"the renderer's own counters (r_speeds 1, 2, 4, 6: tr_cmds.c:R_PerformanceCounters), averaged over frames_3d\",\n" );
	fprintf( f, "    \"com_maxfps\": %d,\n", Cvar_VariableIntegerValue( "com_maxfps" ) );
	fprintf( f, "    \"r_swapInterval\": %d\n", Cvar_VariableIntegerValue( "r_swapInterval" ) );
	fprintf( f, "  },\n" );
	Agent_WriteState( f );
	fprintf( f, "\n}\n" );
	fclose( f );

	Com_Printf( "agent_bench: %d frames, %.1f fps (uncapped %.1f), render %.2f ms -> %s\n",
		bench.samples, avg_frame > 0 ? 1000.0 / avg_frame : 0,
		( avg_render + avg_present ) > 0 ? 1000.0 / ( avg_render + avg_present ) : 0,
		avg_render, bench.path );
}

static void Agent_AccumulateRStats( void ) {
	const agentRStats_t	*s = &agentRef.stats;
	int					i, k;

	for ( i = 0; i < s->count; i++ ) {
		for ( k = 0; k < bench.nkeys; k++ ) {
			if ( !strcmp( bench.keys[k], s->names[i] ) ) {
				break;
			}
		}
		if ( k == bench.nkeys ) {
			if ( bench.nkeys == AGENT_MAX_RSTATS ) {
				continue;
			}
			bench.keys[k] = s->names[i];
			bench.nkeys++;
		}
		bench.sums[k] += s->values[i];
		if ( s->values[i] > bench.maxs[k] ) {
			bench.maxs[k] = s->values[i];
		}
	}
}

static void Agent_BenchFrame( void ) {
	double now = agentRef.frameEndTime;

	if ( bench.last_time > 0 ) {
		double frame_ms = ( now - bench.last_time ) * 1000.0;
		bench.frame_ms_sum += frame_ms;
		if ( frame_ms < bench.frame_ms_min ) bench.frame_ms_min = frame_ms;
		if ( frame_ms > bench.frame_ms_max ) bench.frame_ms_max = frame_ms;
		bench.frame_samples++;
	}
	bench.last_time = now;

	bench.render_ms_sum += frame_render_ms;
	if ( frame_render_ms < bench.render_ms_min ) bench.render_ms_min = frame_render_ms;
	if ( frame_render_ms > bench.render_ms_max ) bench.render_ms_max = frame_render_ms;
	bench.backend_ms_sum += frame_backend_ms;
	bench.present_ms_sum += agentRef.swapMs;
	if ( frame_3d ) {
		bench.frames_3d++;
		Agent_AccumulateRStats();
	}
	bench.samples++;

	if ( --bench.frames_left == 0 ) {
		Agent_BenchFinish();
	}
}

/*
=============================================================================
GE timing addition: a map's load by stage (agent_loadtimes)
=============================================================================
*/

static cvar_t	*agent_loadtimes;

#define MAX_LOADSTAGES	32
static struct { char name[32]; double ms; int count; } loadstages[MAX_LOADSTAGES];
static int		numloadstages;
static qboolean	loading;
static double	load_start, load_last;

static void Agent_LoadAdd( const char *stage, double now ) {
	int i;

	for ( i = 0; i < numloadstages; i++ ) {
		if ( !strcmp( loadstages[i].name, stage ) ) {
			break;
		}
	}
	if ( i == numloadstages ) {
		if ( numloadstages == MAX_LOADSTAGES ) {
			return;
		}
		Q_strncpyz( loadstages[i].name, stage, sizeof( loadstages[i].name ) );
		loadstages[i].ms = 0;
		loadstages[i].count = 0;
		numloadstages++;
	}
	loadstages[i].ms += ( now - load_last ) * 1000.0;
	loadstages[i].count++;
	load_last = now;
}

// GE timing addition: called at the end of each load stage; reads the clock only
void Agent_LoadStage( const char *stage ) {
	double now;

	if ( !strcmp( stage, "sv.game" ) ) {
		Agent_SV_GameStarted();	// the engine's clock for agent_at under a mod's own library
	}
	if ( !agent_loadtimes || !agent_loadtimes->integer ) {
		return;
	}
	now = Agent_Now();
	// the server's start begins a load; the gamestate begins one when none runs (a demo)
	if ( !strcmp( stage, "sv.start" ) || ( !loading && !strcmp( stage, "cl.gamestate" ) ) ) {
		loading = qtrue;
		numloadstages = 0;
		load_start = load_last = now;
	}
	if ( !loading ) {
		return;
	}
	Agent_LoadAdd( stage, now );
}

static void Agent_LoadFinish( void ) {
	int		i;
	double	now = Agent_Now();

	Agent_LoadAdd( "frame.first", now );
	for ( i = 0; i < numloadstages; i++ ) {
		Com_Printf( "load: %s %.1f ms %ix\n", loadstages[i].name, loadstages[i].ms, loadstages[i].count );
	}
	Com_Printf( "load: total %.1f ms\n", ( now - load_start ) * 1000.0 );
	loading = qfalse;
}

/*
=============================================================================
Entities at a game time (agent_ents, agent_at): read-only, through sdl/agent_game.c
inside the game module (Sys_GameSymbol)
=============================================================================
*/

void *Sys_GameSymbol( const char *name );

typedef int ( *agentWriteEnts_t )( const char *path, const char *prefix, const char *map );
typedef double ( *agentLevelTime_t )( void );

#define MAX_AT		32
static struct { double time; char text[1024]; } at_queue[MAX_AT];
static int		num_at;

// seconds since the map started, or -1 when no local game runs
static double Agent_LevelTime( void ) {
	agentLevelTime_t	fn;

	if ( !com_sv_running || !com_sv_running->integer ) {
		return -1;
	}
	fn = (agentLevelTime_t)Sys_GameSymbol( "Agent_Module_LevelTime" );
	return fn ? fn() : Agent_SV_LevelTime();	// a mod's own library: the engine's clock
}

static void Agent_Ents_f( void ) {
	agentWriteEnts_t	fn;
	int					n;

	if ( Cmd_Argc() < 2 ) {
		Com_Printf( "usage: agent_ents <file.json> [classname-prefix]\n" );
		return;
	}
	if ( !com_sv_running || !com_sv_running->integer ) {
		Com_Printf( "agent_ents: no local server is running (start a map first)\n" );
		return;
	}
	fn = (agentWriteEnts_t)Sys_GameSymbol( "Agent_Module_WriteEnts" );
	if ( fn ) {
		n = fn( Cmd_Argv( 1 ), Cmd_Argc() > 2 ? Cmd_Argv( 2 ) : "", Cvar_VariableString( "mapname" ) );
	} else {
		// a mod's own library (fs_game), built without sdl/agent_game.c
		Com_Printf( "agent_ents: the game module has no agent code (only the one built from this source has it); writing the fields the engine shares with any game\n" );
		n = Agent_SV_WriteSharedEnts( Cmd_Argv( 1 ), Cmd_Argc() > 2 ? Cmd_Argv( 2 ) : "" );
		if ( n == -1 ) {
			Com_Printf( "agent_ents: no local game is running\n" );
			return;
		}
	}
	if ( n < 0 ) {
		Com_Printf( "agent_ents: cannot write %s\n", Cmd_Argv( 1 ) );
		return;
	}
	Com_Printf( "agent_ents: %i entities -> %s\n", n, Cmd_Argv( 1 ) );
}

static void Agent_At_f( void ) {
	if ( Cmd_Argc() < 3 ) {
		Com_Printf( "usage: agent_at <seconds> <commands>\n" );
		return;
	}
	if ( num_at == MAX_AT ) {
		Com_Printf( "agent_at: too many pending (%i)\n", MAX_AT );
		return;
	}
	at_queue[num_at].time = atof( Cmd_Argv( 1 ) );
	Q_strncpyz( at_queue[num_at].text, Cmd_ArgsFrom( 2 ), sizeof( at_queue[num_at].text ) );
	num_at++;
}

// runs the queued commands whose time has come, in the order they were queued
static void Agent_AtFrame( void ) {
	double	now;
	int		i, j;

	if ( !num_at ) {
		return;
	}
	now = Agent_LevelTime();
	if ( now < 0 ) {
		return;
	}
	for ( i = 0; i < num_at; ) {
		if ( now >= at_queue[i].time ) {
			Cbuf_AddText( at_queue[i].text );
			Cbuf_AddText( "\n" );
			for ( j = i + 1; j < num_at; j++ ) {
				at_queue[j - 1] = at_queue[j];
			}
			num_at--;
			continue;
		}
		i++;
	}
}

void Agent_Frame( void ) {
	int i;

	Agent_HookRenderer();
	Agent_AtFrame();

	if ( agentRef.frames == last_frames ) {
		return;		// no frame was rendered this time around
	}
	last_frames = agentRef.frames;
	if ( loading && frame_3d && Agent_InGame() ) {
		Agent_LoadFinish();		// GE timing addition
	}
	frame_render_ms = t_begin > 0 ? ( agentRef.frameEndTime - t_begin ) * 1000.0 : 0;
	frame_backend_ms = t_end > 0 ? ( agentRef.frameEndTime - t_end ) * 1000.0 : 0;

	if ( bench.frames_left > 0 ) {
		Agent_BenchFrame();
	}

	// multiplayer: the limbo menu (team / class / weapon) opens on connecting; join
	// the team the way the menu's buttons do and close it (cg_consolecmds.c:CloseLimboMenu)
	if ( agent_team->string[0] && cls.state == CA_ACTIVE && uivm && ( cls.keyCatchers & KEYCATCH_UI )
		 && VM_Call( uivm, UI_GET_ACTIVE_MENU ) == UIMENU_WM_LIMBO ) {
		if ( cl.snap.ps.persistant[PERS_TEAM] == TEAM_SPECTATOR ) {
			if ( !team_sent_frame || agentRef.frames - team_sent_frame > 60 ) {
				Cbuf_AddText( va( "team %s\n", agent_team->string ) );
				team_sent_frame = agentRef.frames;
			}
		} else {
			Cbuf_AddText( "CloseLimboMenu\n" );
			VM_Call( uivm, UI_SET_ACTIVE_MENU, UIMENU_NONE );
		}
	}

	if ( capture_state[0] && !AgentRef_CapturePending() ) {
		FILE *f = fopen( capture_state, "w" );	// the frame just captured
		if ( f ) {
			fprintf( f, "{\n" );
			Agent_WriteState( f );
			fprintf( f, "\n}\n" );
			fclose( f );
		} else {
			Com_Printf( "agent_capture: can't write %s\n", capture_state );
		}
		capture_state[0] = 0;
	}
	if ( AgentRef_CapturePending() && ++capture_wait > 100 ) {
		Com_Printf( "agent_capture: the capture was not written (no frame reached the renderer)\n" );
		AgentRef_CancelCapture();
		capture_state[0] = 0;
	}

	// delayed commands
	for ( i = 0; i < numpending; ) {
		pending_t	*p = &pending[i];
		qboolean	fire = qfalse;

		if ( p->frames < 0 ) {
			if ( Agent_Ready() && frame_3d ) {
				fire = ( ++p->settle >= agent_settle->integer );
			}
		} else if ( --p->frames <= 0 ) {
			fire = qtrue;
		}
		if ( fire ) {
			char text[1024];
			Q_strncpyz( text, p->text, sizeof( text ) );
			pending[i] = pending[--numpending];
			Cbuf_AddText( text );
			Cbuf_AddText( "\n" );
			continue;
		}
		i++;
	}
}

void Agent_Init( void ) {
	agent_settle = Cvar_Get( "agent_settle", "10", 0 );
	agent_loadtimes = Cvar_Get( "agent_loadtimes", "0", 0 );	// GE timing addition
	agent_team = Cvar_Get( "agent_team", "", 0 );

	AgentRef_Init();

	Cmd_AddCommand( "setpos", Agent_SetPos_f );
	Cmd_AddCommand( "agent_ents", Agent_Ents_f );
	Cmd_AddCommand( "agent_at", Agent_At_f );
	Cmd_AddCommand( "getpos", Agent_GetPos_f );
	Cmd_AddCommand( "agent_when_ready", Agent_WhenReady_f );
	Cmd_AddCommand( "agent_sleep", Agent_Sleep_f );
	Cmd_AddCommand( "agent_capture", Agent_Capture_f );
	Cmd_AddCommand( "agent_bench", Agent_Bench_f );
	Cmd_AddCommand( "agent_info", Agent_Info_f );
	Cmd_AddCommand( "agent_pause", Agent_Pause_f );
	Cmd_AddCommand( "agent_quit", Agent_Quit_f );
	Cmd_AddCommand( "agent_key", Agent_Key_f );
}
