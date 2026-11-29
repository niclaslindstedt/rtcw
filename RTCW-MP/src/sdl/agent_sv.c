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
