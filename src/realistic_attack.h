/* Local REALISTIC only. No attack state lives in a sprite or a replay. */
#ifndef SWOS_REALISTIC_ATTACK_H
#define SWOS_REALISTIC_ATTACK_H
#include "realistic.h"

enum { DRILL_LEFT = 166, DRILL_RIGHT = 506, DRILL_TOP = 339, DRILL_BOTTOM = 559 };
enum AttackRole {
    ATK_FORMATION, ATK_SHORT, ATK_RETURN, ATK_DEPTH, ATK_OVERLAP, ATK_WIDTH,
    ATK_NEAR_POST, ATK_FAR_POST, ATK_EDGE, ATK_FOLLOW
};

void Attack_Reset(void);
void Attack_Drill(int on);
int Attack_InDrill(void);
void Attack_Touch(TeamGeneralInfo *team, Sprite *player);
void Attack_Input(int held, int pressed, int passing, int shot);
void Attack_CancelInput(void);
void Attack_Pass(TeamGeneralInfo *team, Sprite *passer);
void Attack_Prepare(TeamGeneralInfo *team, Sprite *owner, int charging);
void Attack_Position(TeamGeneralInfo *team, Sprite *p);
enum AttackRole Attack_Destination(TeamGeneralInfo *team, Sprite *p, int *x, int *y);
const char *Attack_Feedback(Sprite **target);

#endif
