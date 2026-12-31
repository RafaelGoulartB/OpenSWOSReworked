/* Local to an offline match. A pass can put several players in an offside
 * position, but only the one who actually plays the ball can be penalised. */
#if defined(SWOS_SDL_BUILD) && !defined(SWOS_DET_PROBE)
#include "realistic_offside.h"
#include "realistic_v2.h"
#include "ball_physics.h"
#include "match_setup.h"
#include "mod_api.h"
#include "sfx_crowd.h"

extern TeamGeneralInfo _topTeamData;
extern Sprite _ballSprite, *_lastPlayerPlayed;
extern uint16_t _gameState, _trainingGame, _normalReplayRunning;
extern void GameTimers_ModRestart(int32_t kind, int32_t teamNumber, int32_t wing, int16_t x, int16_t y);

static TeamGeneralInfo *attacking;
static unsigned flagged;
static int indirectPending;
static Sprite *indirectTaker;

void Offside_Reset(void)
{
    attacking = NULL;
    flagged = 0;
    indirectPending = 0;
    indirectTaker = NULL;
}

static int live(void)
{
    return Realistic_Live() && realOptions.offside && !_normalReplayRunning;
}

void Offside_Kick(TeamGeneralInfo *team, Sprite *p)
{
    int takingIndirect = indirectPending && _gameState == ST_FOUL;
    Offside_Reset();
    if (!live() || _gameState == ST_GOAL_OUT_LEFT || _gameState == ST_GOAL_OUT_RIGHT ||
        _gameState == ST_CORNER_LEFT || _gameState == ST_CORNER_RIGHT ||
        (_gameState >= ST_THROW_IN_FORWARD_RIGHT && _gameState <= ST_THROW_IN_BACK_LEFT))
        return;

    TeamGeneralInfo *opp = team->opponentsTeam;
    /* The asset-free diamond has no keepers or dead-ball simulation. */
    if (_trainingGame && team->spritesTable[0]->sentAway && opp->spritesTable[0]->sentAway) return;
    if (takingIndirect) indirectTaker = p;

    /* Count everyone still on the pitch, including a diving keeper, a
     * grounded defender or one outside the camera. Keep the full 16.16 Y. */
    int dir = team == &_topTeamData ? 1 : -1;
    int32_t last = INT32_MIN, second = INT32_MIN;
    for (int i = 0; i < 11; i++) {
        Sprite *q = opp->spritesTable[i];
        if (q->sentAway) continue;
        int32_t y = dir * q->y.raw;
        if (y > last) {
            second = last;
            last = y;
        } else if (y > second) {
            second = y;
        }
    }
    if (second == INT32_MIN) return; /* keeper-only practice has no free-kick taker */

    int32_t line = dir * (449 * 65536);
    if (second > line) line = second;
    if (dir * _ballSprite.y.raw > line) line = dir * _ballSprite.y.raw;
    attacking = team;
    for (int i = 0; i < 11; i++) {
        Sprite *q = team->spritesTable[i];
        if (q != p && !q->sentAway && dir * q->y.raw > line)
            flagged |= 1u << i;
    }
}

int Offside_Touch(TeamGeneralInfo *team, Sprite *p)
{
    if ((!attacking && !indirectTaker) || p->sentAway) return 0;
    unsigned slot = p->playerOrdinal - 1;
    int offence = team == attacking && slot < 11 && (flagged & (1u << slot));
    Offside_Reset();
    if (!offence || !live()) return 0;

    /* Restart where he became involved, even if he ran back across halfway.
     * A player can reach a ball in play with his feet outside the lines. */
    int x = p->x.s.i, y = p->y.s.i;
    x = x < 81 ? 81 : x > 590 ? 590 : x;
    y = y < 129 ? 129 : y > 769 ? 769 : y;
    if (!_trainingGame) PlayFoulWhistleSample();
    GameTimers_ModRestart(MODRESTART_FREE_KICK, team->opponentsTeam->teamNumber, 0, x, y);
    /* Use the ordinary restart even if the receiver ran back into a zone
     * where a tackle would set up a wall. StopAllPlayers has reset us. */
    _gameState = ST_FOUL;
    indirectPending = 1;
    team->passInProgress = team->opponentsTeam->passInProgress = 0;
    ResetBothTeamSpinTimers();
    SetBallPosition(x, y);
    /* Ground contact happens inside UpdateBall, before it applies this step. */
    _ballSprite.deltaX.raw = _ballSprite.deltaY.raw = 0;
    return 1;
}

/* Skip the goal branch only. The normal end-line check then awards a goal
 * kick or, for an untouched kick into the taker's own net, a corner. */
int Offside_DirectGoal(void)
{
    return indirectTaker && _lastPlayerPlayed == indirectTaker && live();
}
#endif
