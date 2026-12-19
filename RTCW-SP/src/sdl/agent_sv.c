/*
** agent_sv.c -- server half of setpos / getpos (sdl/agent.c).
**
** NOT part of id's Return to Castle Wolfenstein.  server.h and client.h can't be mixed in
** one file.  The game module (a native library) owns the player, but its playerState_t is
** shared with the engine (SV_GameClientNum, set up by trap_LocateGameData), so
** the engine can move the player between two game frames.  The vanilla cheat
** "setviewpos" (game/g_cmds.c) goes through TeleportPlayer, which spawns
** teleport effects, kills what is at the destination and pushes the player
** forward at 400 ups; setpos does none of that.
**
** This program is free software; you can redistribute it and/or modify it
** under the terms of the GNU General Public License version 3 or later.
*/

#include "../server/server.h"

static int Agent_SV_LocalClient( void ) {
	int i;

	if ( !com_sv_running || !com_sv_running->integer || sv.state != SS_GAME || !svs.clients ) {
		return -1;
	}
	for ( i = 0; i < sv_maxclients->integer; i++ ) {
		if ( svs.clients[i].state == CS_ACTIVE && svs.clients[i].netchan.remoteAddress.type == NA_LOOPBACK ) {
			return i;
		}
	}
	return -1;
}

qboolean Agent_SV_SetPos( const vec3_t origin, const vec3_t angles ) {
	int				num = Agent_SV_LocalClient(), i;
	client_t		*cl;
	playerState_t	*ps;
	sharedEntity_t	*ent;

	if ( num < 0 ) {
		Com_Printf( "setpos: needs a local server with the player in the game\n" );
		return qfalse;
	}
	cl = &svs.clients[num];
	ps = SV_GameClientNum( num );
	ent = SV_GentityNum( num );

	VectorCopy( origin, ps->origin );
	VectorClear( ps->velocity );
	ps->pm_time = 0;
	ps->pm_flags &= ~( PMF_TIME_KNOCKBACK | PMF_TIME_WATERJUMP | PMF_TIME_LAND );
	ps->eFlags ^= EF_TELEPORT_BIT;	// don't interpolate from the old position
	// view angles = command angles + delta_angles (bg_pmove.c:PM_UpdateViewAngles),
	// set as in g_client.c:SetClientViewAngle
	for ( i = 0; i < 3; i++ ) {
		ps->delta_angles[i] = ANGLE2SHORT( angles[i] ) - cl->lastUsercmd.angles[i];
	}
	VectorCopy( angles, ps->viewangles );

	VectorCopy( origin, ent->s.pos.trBase );
	VectorCopy( origin, ent->r.currentOrigin );
	VectorCopy( angles, ent->s.apos.trBase );
	SV_LinkEntity( ent );
	return qtrue;
}

qboolean Agent_SV_GetPos( vec3_t origin, vec3_t angles ) {
	int				num = Agent_SV_LocalClient();
	playerState_t	*ps;

	if ( num < 0 ) {
		return qfalse;
	}
	ps = SV_GameClientNum( num );
	VectorCopy( ps->origin, origin );
	VectorCopy( ps->viewangles, angles );
	return qtrue;
}

/*
=============================================================================
agent_ents and agent_at for a game module without sdl/agent_game.c (a mod's own library, built
from another tree): the engine's own clock and only what it shares with any game (sharedEntity_t:
entityState_t + entityShared_t, SV_LocateGameData; a client's playerState_t; the client slots; a brush model's
"*N"). Fields that live only in the mod's gentity_t are null: classname (except the player:
"player"; the AI casts and bots are null), other models, targetname, target, aiName, health of other
entities, takedamage, flags, waterlevel, nextthink, enemy, spawnflags, aiCharacter, aiInactive;
and level_time_ms. "source" is "engine" (the full dump says "game"). A prefix filter can only
match "player". An entity is in use when its s.number is its own number (g_utils.c:G_InitGentity
sets it, G_FreeEntity clears the whole entity).
=============================================================================
*/

#define AGENT_STAT_HEALTH	0	// game/bg_public.h statIndex_t
#define AGENT_PERS_TEAM		3	// game/bg_public.h persEnum_t

static int game_start_time = -1;	// svs.time when the game was initialized (level.startTime)

// sdl/agent.c's Agent_LoadStage calls this after the game's init in SV_SpawnServer ("sv.game")
void Agent_SV_GameStarted( void ) {
	game_start_time = svs.time;
}

// seconds since the map started, or -1 when no local game runs
double Agent_SV_LevelTime( void ) {
	if ( !com_sv_running || !com_sv_running->integer || sv.state != SS_GAME || game_start_time < 0 ) {
		return -1;
	}
	return ( svs.time - game_start_time ) / 1000.0;
}

static void Agent_SV_JsonString( FILE *f, const char *s ) {
	fputc( '"', f );
	for ( ; *s; s++ ) {
		unsigned char c = (unsigned char)*s;
		if ( c == '"' || c == '\\' ) {
			fprintf( f, "\\%c", c );
		} else if ( c < 0x20 ) {
			fprintf( f, "\\u%04x", c );
		} else {
			fputc( c, f );
		}
	}
	fputc( '"', f );
}

static void Agent_SV_JsonVec( FILE *f, const char *name, const vec3_t v ) {
	int i;

	fprintf( f, ", \"%s\": [", name );
	for ( i = 0; i < 3; i++ ) {
		if ( v[i] - v[i] != 0.0f ) {	// NaN or inf
			fprintf( f, "%snull", i ? ", " : "" );
		} else {
			fprintf( f, "%s%.9g", i ? ", " : "", v[i] );
		}
	}
	fputc( ']', f );
}

// a brush model's "*N" (trap_SetBrushModel) is the game's own model key; every other model string
// is the game's to map to an index (an item's index is even its item number), so it is null
static void Agent_SV_JsonModel( FILE *f, const char *name, const sharedEntity_t *ent ) {
	fprintf( f, ", \"%s\": ", name );
	if ( ent->r.bmodel && ent->s.modelindex > 0 ) {
		Agent_SV_JsonString( f, va( "*%i", ent->s.modelindex ) );
	} else {
		fputs( "null", f );
	}
}

// returns the number of entities written, -1 when no game runs, -2 when the file can't be written
int Agent_SV_WriteSharedEnts( const char *path, const char *prefix ) {
	FILE	*f;
	int		i, n = 0, plen = strlen( prefix );

	if ( !com_sv_running || !com_sv_running->integer || sv.state != SS_GAME || !gvm ) {
		return -1;
	}
	f = fopen( path, "w" );
	if ( !f ) {
		return -2;
	}
	fprintf( f, "{\"map\": " );
	Agent_SV_JsonString( f, sv_mapname->string );
	fprintf( f, ", \"skill\": %d, \"gametype\": %d, \"time\": %.17g, \"level_time_ms\": null, \"source\": \"engine\", \"filter\": ",
			 Cvar_VariableIntegerValue( "g_gameskill" ), Cvar_VariableIntegerValue( "g_gametype" ), Agent_SV_LevelTime() );
	Agent_SV_JsonString( f, prefix );
	fprintf( f, ", \"entities\": [" );
	for ( i = 0; i < sv.num_entities; i++ ) {
		sharedEntity_t	*ent = SV_GentityNum( i );
		client_t		*cl = NULL;
		playerState_t	*ps = NULL;
		qboolean		player;
		int				ground;

		if ( i < sv_maxclients->integer && svs.clients[i].state >= CS_CONNECTED ) {
			cl = &svs.clients[i];
			if ( cl->state == CS_ACTIVE ) {
				ps = SV_GameClientNum( i );
			}
		}
		if ( ent->s.number != i || ( i == 0 && !cl ) ) {
			continue;
		}
		player = cl && cl->netchan.remoteAddress.type != NA_BOT;
		if ( plen && ( !player || Q_strncmp( "player", prefix, plen ) ) ) {
			continue;	// only the player's classname is known here
		}
		fprintf( f, "%s\n {\"num\": %d, \"classname\": %s, \"targetname\": null, \"target\": null",
				 n ? "," : "", i, player ? "\"player\"" : "null" );
		Agent_SV_JsonModel( f, "model", ent );
		fputs( ", \"model2\": null", f );
		fprintf( f, ", \"aiName\": null" );
		Agent_SV_JsonVec( f, "origin", ent->r.currentOrigin );
		Agent_SV_JsonVec( f, "angles", ps ? ps->viewangles : ent->r.currentAngles );
		Agent_SV_JsonVec( f, "mins", ent->r.mins );
		Agent_SV_JsonVec( f, "maxs", ent->r.maxs );
		Agent_SV_JsonVec( f, "velocity", ps ? ps->velocity : ent->s.pos.trDelta );
		if ( ps ) {
			fprintf( f, ", \"health\": %d", ps->stats[AGENT_STAT_HEALTH] );
		} else {
			fprintf( f, ", \"health\": null" );
		}
		ground = ps ? ps->groundEntityNum : ent->s.groundEntityNum;
		fprintf( f, ", \"takedamage\": null, \"eType\": %d, \"trType\": %d, \"contents\": %d, \"flags\": null"
				 ", \"onground\": %s, \"groundentity\": %d, \"waterlevel\": null, \"frame\": %d"
				 ", \"nextthink\": null, \"enemy\": null, \"spawnflags\": null, \"aiCharacter\": null, \"aiInactive\": null",
				 ent->s.eType, ent->s.pos.trType, ent->r.contents, ground != ENTITYNUM_NONE ? "true" : "false",
				 ground != ENTITYNUM_NONE ? ground : -1, ent->s.frame );
		fprintf( f, ", \"pm_type\": %d, \"weapon\": %d, \"team\": %d}", ps ? ps->pm_type : -1,
				 ps ? ps->weapon : ent->s.weapon, ps ? ps->persistant[AGENT_PERS_TEAM] : -1 );
		n++;
	}
	fprintf( f, "\n]}\n" );
	fclose( f );
	return n;
}
