#ifndef SWOS_REALISTIC_OFFSIDE_H
#define SWOS_REALISTIC_OFFSIDE_H

#include "realistic.h"

#if defined(SWOS_SDL_BUILD) && !defined(SWOS_DET_PROBE)
void Offside_Reset(void);
/* At release, once play is live and before _gameState loses the restart type. */
void Offside_Kick(TeamGeneralInfo *team, Sprite *p);
/* Only for actual contact. Abort the touch if the referee stopped play. */
int Offside_Touch(TeamGeneralInfo *team, Sprite *p);
int Offside_DirectGoal(void);
#else
#define Offside_Reset() ((void)0)
#define Offside_Kick(team, p) ((void)0)
#define Offside_Touch(team, p) 0
#define Offside_DirectGoal() 0
#endif

#endif
