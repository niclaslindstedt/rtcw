/*
agent_game.c -- agent tooling inside the game module (not id code; a debug aid)

Built into qagame (Makefile.sdl: GAME_SRC) against the game's own g_local.h, so it can
read the entities the unmodified game holds. The engine finds these functions with
Sys_GameSymbol (sdl/sys_sdl.c) and calls them for agent_ents and agent_at (sdl/agent.c).
Read-only: nothing here changes the game's state.
*/

#include "../game/g_local.h"
#include <stdio.h>

// seconds since the map started (level.time - level.startTime, both in ms)
double Agent_Module_LevelTime( void ) {
	return ( level.time - level.startTime ) / 1000.0;
}

static void Agent_JsonString( FILE *f, const char *key, const char *s ) {
	fprintf( f, "\"%s\": \"", key );
	if ( s ) {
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
	}
	fprintf( f, "\", " );
}

static void Agent_JsonFloat( FILE *f, float v ) {
	if ( v != v || v > 3.4e38f || v < -3.4e38f ) {
		fprintf( f, "null" );
	} else {
		fprintf( f, "%.9g", v );
	}
}

static void Agent_JsonVec( FILE *f, const char *key, const vec3_t v ) {
	fprintf( f, "\"%s\": [", key );
	Agent_JsonFloat( f, v[0] );
	fprintf( f, ", " );
	Agent_JsonFloat( f, v[1] );
	fprintf( f, ", " );
	Agent_JsonFloat( f, v[2] );
	fprintf( f, "], " );
}

static int Agent_EntNum( const gentity_t *e ) {
	return e ? (int)( e - g_entities ) : -1;
}

// writes every in-use entity (only those whose classname starts with prefix, when it is
// not empty) as JSON; returns the number written, or -1 if the file cannot be opened
int Agent_Module_WriteEnts( const char *path, const char *prefix, const char *map ) {
	FILE		*f;
	int			i, n = 0;
	size_t		plen = prefix ? strlen( prefix ) : 0;

	f = fopen( path, "w" );
	if ( !f ) {
		return -1;
	}
	fprintf( f, "{" );
	Agent_JsonString( f, "map", map );
	fprintf( f, "\"skill\": %d, \"gametype\": %d, \"time\": %.17g, \"level_time_ms\": %d, \"source\": \"game\", ",
			 g_gameskill.integer, g_gametype.integer, Agent_Module_LevelTime(), level.time );
	Agent_JsonString( f, "filter", prefix );
	fprintf( f, "\"entities\": [" );

	for ( i = 0; i < level.num_entities; i++ ) {
		gentity_t	*e = &g_entities[i];
		const float	*vel;
		int			ground;

		if ( !e->inuse ) {
			continue;
		}
		if ( plen && ( !e->classname || Q_strncmp( e->classname, prefix, plen ) ) ) {
			continue;
		}
		vel = e->client ? e->client->ps.velocity : e->s.pos.trDelta;
		ground = e->client ? e->client->ps.groundEntityNum : e->s.groundEntityNum;

		fprintf( f, "%s\n {\"num\": %d, ", n ? "," : "", i );
		Agent_JsonString( f, "classname", e->classname );
		Agent_JsonString( f, "targetname", e->targetname );
		Agent_JsonString( f, "target", e->target );
		Agent_JsonString( f, "model", e->model );
		Agent_JsonString( f, "model2", e->model2 );
		Agent_JsonString( f, "aiName", e->aiName );
		Agent_JsonVec( f, "origin", e->r.currentOrigin );
		Agent_JsonVec( f, "angles", e->client ? e->client->ps.viewangles : e->r.currentAngles );
		Agent_JsonVec( f, "mins", e->r.mins );
		Agent_JsonVec( f, "maxs", e->r.maxs );
		Agent_JsonVec( f, "velocity", vel );
		fprintf( f, "\"health\": %d, \"takedamage\": %d, \"eType\": %d, \"trType\": %d, "
				 "\"contents\": %d, \"flags\": %d, \"onground\": %s, \"groundentity\": %d, "
				 "\"waterlevel\": %d, \"frame\": %d, \"nextthink\": ",
				 e->health, e->takedamage ? 1 : 0, e->s.eType, e->s.pos.trType,
				 e->r.contents, e->flags, ground != ENTITYNUM_NONE ? "true" : "false",
				 ground != ENTITYNUM_NONE ? ground : -1, e->waterlevel, e->s.frame );
		if ( e->nextthink ) {
			fprintf( f, "%.9g", ( e->nextthink - level.startTime ) / 1000.0 );
		} else {
			fprintf( f, "0" );
		}
		fprintf( f, ", \"enemy\": %d, \"spawnflags\": %d, \"aiCharacter\": %d, \"aiInactive\": %d, ",
				 Agent_EntNum( e->enemy ), e->spawnflags, e->aiCharacter, e->aiInactive ? 1 : 0 );
		if ( e->client ) {
			fprintf( f, "\"pm_type\": %d, \"weapon\": %d, \"team\": %d}",
					 e->client->ps.pm_type, e->client->ps.weapon, e->client->sess.sessionTeam );
		} else {
			fprintf( f, "\"pm_type\": -1, \"weapon\": %d, \"team\": -1}", e->s.weapon );
		}
		n++;
	}
	fprintf( f, "\n]}\n" );
	fclose( f );
	return n;
}
