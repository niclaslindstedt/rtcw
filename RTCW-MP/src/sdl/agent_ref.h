/*
** agent_ref.h -- interface between the client half (agent.c, client.h) and the
** renderer half (agent_ref.c, tr_local.h) of the agent tooling.
** NOT part of id's Return to Castle Wolfenstein.  The two headers can't be mixed in one file.
*/

#ifndef __AGENT_REF_H__
#define __AGENT_REF_H__

#define AGENT_MAX_RSTATS	32

typedef struct {
	int			count;
	const char	*names[AGENT_MAX_RSTATS];
	double		values[AGENT_MAX_RSTATS];
} agentRStats_t;

typedef struct {
	int		frames;				// frames that reached GLimp_EndFrame
	double	frameEndTime;		// seconds, right before the swap
	double	swapMs;				// SDL_GL_SwapWindow
	agentRStats_t	stats;		// counters of the last frame (agent_stats 1 only)
	char	glRenderer[256];
	char	glVersion[128];
} agentRefState_t;

extern agentRefState_t	agentRef;

double	Agent_Now( void );
void	AgentRef_Init( void );
void	AgentRef_FrontEndSnapshot( void );	// before RE_EndFrame resets tr.pc
void	AgentRef_RequestCapture( const char *path );
qboolean AgentRef_CapturePending( void );
void	AgentRef_CancelCapture( void );
void	AgentRef_SetStats( qboolean on );

#endif
