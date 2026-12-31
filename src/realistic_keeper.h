#ifndef SWOS_REALISTIC_KEEPER_H
#define SWOS_REALISTIC_KEEPER_H

#include "realistic.h"

#if defined(SWOS_SDL_BUILD) && !defined(SWOS_DET_PROBE)
/* A true result hands a close ball back to the engine's catch/back-pass
 * transition. Otherwise the keeper has moved, dived or parried it. */
int RealKeeper_Play(TeamGeneralInfo *team, Sprite *keeper);
void RealKeeper_Distribute(TeamGeneralInfo *team);
#else
#define RealKeeper_Play(team, keeper) 0
#define RealKeeper_Distribute(team) ((void)0)
#endif

#endif
