/* REALISTIC, local play only. Keeper decisions run at 25 Hz, trajectories
 * and arrival times use the engine's 50 Hz movement steps. */
#if defined(SWOS_SDL_BUILD) && !defined(SWOS_DET_PROBE)
#include "realistic_keeper.h"
#include "realistic_v2.h"
#include "ball_physics.h"
#include "ball_possession.h"
#include "goalkeeper.h"
#include "player_anim.h"
#include "sfx_crowd.h"
#include "tackle_foul.h"
#include <math.h>
#include <stdlib.h>

extern TeamGeneralInfo _topTeamData, *_lastTeamPlayed;
extern Sprite _ballSprite, *_lastPlayerPlayed, *_lastKeeperPlayed;
extern int16_t _ballInUpperPenaltyArea, _ballInLowerPenaltyArea, _ballInGoalkeeperArea, _playerHadBall;
extern int16_t _kBallGroundConstant, _pitchBallSpeedFactor, _kBallAirConstant;
extern int32_t _kGravityConstant;
extern uint16_t _currentGameTick;
extern uint8_t _playerTurnFlags;
extern AnimTable _playerNormalStandingAnimTable;

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* Minimum clearance along the segment, including the receiving end. */
static double clearance(TeamGeneralInfo *team, int x, int y)
{
    double dx = x - _ballSprite.x.s.i, dy = y - _ballSprite.y.s.i;
    double length2 = dx * dx + dy * dy;
    double space = 100;
    if (!length2) return 0;
    for (int i = 1; i <= 10; i++) {
        Sprite *q = team->spritesTable[i];
        if (q->sentAway || q->playerState != PL_NORMAL) continue;
        double rx = q->x.s.i - _ballSprite.x.s.i, ry = q->y.s.i - _ballSprite.y.s.i;
        double t = (rx * dx + ry * dy) / length2;
        if (t < 0) continue;
        t = fmin(t, 1);
        space = fmin(space, hypot(rx - t * dx, ry - t * dy));
    }
    return space;
}

/* Look up exactly the receiver DoPass would pick in each legal direction.
 * Keep the regular CPU restart, including its timers, pass and punt paths. */
void RealKeeper_Distribute(TeamGeneralInfo *team)
{
    if (!Realistic_Enabled()) return;
    int forward = team == &_topTeamData ? 4 : 0;
    int best = -1;
    double score = -1000;
    for (int turn = -1; turn <= 1; turn++) {
        int dir = (forward + turn) & 7;
        if (!(_playerTurnFlags & (1 << dir))) continue;
        Sprite *p = GetClosestNonControlledPlayerInDirection(dir, team);
        if (p == (Sprite *)0xFFFFFFFF || p->playerOrdinal == 1) continue;
        int x = p->x.s.i, y = p->y.s.i;
        if (forward ? y <= _ballSprite.y.s.i : y >= _ballSprite.y.s.i) continue;
        double distance = hypot(x - _ballSprite.x.s.i, y - _ballSprite.y.s.i);
        if (distance < 25 || distance > 145) continue;
        double space = clearance(team->opponentsTeam, x, y);
        if (space < 10 + distance * .14) continue;
        double value = fmin(space, 50) - distance * .26 + (turn ? 6 : 0);
        if (value > score) {
            score = value;
            best = dir;
        }
    }
    team->currentAllowedDirection = best < 0 ? forward : best;
    team->normalFire = best < 0;
    team->quickFire = best >= 0;
}

/* Bias a controlled parry away from the middle. Poor hands can instead
 * spill the ball a short distance straight back into the danger area. */
static void parry(TeamGeneralInfo *team, Sprite *k, int sign, int skill, int roll)
{
    Sprite *b = &_ballSprite;
    int left = b->x.s.i < 336 || (b->x.s.i == 336 && b->deltaX.raw < 0);
    int spill = roll < (7 - skill) * 18;
    b->destX = b->x.s.i + (left ? -1 : 1) * (spill ? 90 : 880);
    b->destY = b->y.s.i + sign * (spill ? 500 : 390);
    b->speed = spill ? 680 : clamp(b->speed / 2 + 45 * skill, 940, 1670);
    b->deltaZ.raw = spill ? 0x5000 : 0xe000;
    _lastKeeperPlayed = _lastPlayerPlayed;
    _lastTeamPlayed = team;
    _lastPlayerPlayed = k;
    _playerHadBall = 0;
    TeamGeneralInfo *opp = team->opponentsTeam;
    opp->playerHasBall = opp->passingBall = opp->passingToPlayer = opp->passInProgress = 0;
    opp->passingKickingPlayer = opp->passToPlayerPtr = NULL;
    ResetBothTeamSpinTimers();
    PlayMissGoalSample();
}

/* At contact the engine still handles back-passes at the feet, possession,
 * the keeper's hold animation and the transition to a restart. */
static int save(TeamGeneralInfo *team, Sprite *k, int sign, int skill, int diving)
{
    Sprite *b = &_ballSprite;
    int stretch = abs(b->x.s.i - k->x.s.i);
    int load = b->speed + 55 * clamp(stretch - 3, 0, 10) + 35 * clamp(b->z.s.i - 7, 0, 16);
    /* Sample once per impact, without advancing the match RNG. */
    int roll = (_currentGameTick * 109 + b->x.s.i * 23 + b->z.s.i * 17) & 255;
    if (diving) {
        team->field_46 = 0x0100;
        if (!_ballInGoalkeeperArea) team->opponentsTeam->teamStatsPtr->goalAttempts++;
        load += 210;
    }
    if (load + 2 * roll > 1850 + 150 * skill) {
        parry(team, k, sign, skill, roll);
        return 0;
    }
    /* An off-screen animation may never have advanced past frame -1.
     * DoGoalkeeperSprites needs a valid frame to attach the ball. */
    if (diving && k->frameIndex < 0) {
        k->playerState = PL_NORMAL;
        SetPlayerAnimationTable(&_playerNormalStandingAnimTable, k);
    } else if (diving) {
        team->goalkeeperDivingRight = 1;
        PlayMissGoalSample();
    } else if (b->z.s.i > 12 && k->onScreen) {
        GoalkeeperCaughtTheBall(k, team);
        team->goalkeeperDivingLeft = 1;
    }
    k->speed = 0;
    return 1;
}

/* Lead a cross or through ball to the first reachable point in the box.
 * A teammate arriving earlier or a forward with a clear head start keeps
 * the keeper home. Re-evaluate after each bounce or deflection. */
static int intercept(TeamGeneralInfo *team, Sprite *k, int sign, int line, int skill)
{
    Sprite *b = &_ballSprite;
    double x = b->x.raw / 65536., y = b->y.raw / 65536., z = b->z.raw / 65536.;
    double vx = b->deltaX.raw / 65536., vy = b->deltaY.raw / 65536., vz = b->deltaZ.raw / 65536.;
    double speed = hypot(vx, vy);
    if (!speed || !b->speed || (sign * vy >= 0 && (x - 336) * vx >= 0)) return 0;
    int pace = 780 + 35 * skill;
    double scale = b->speed / (512. * speed);
    for (int frame = 1; frame <= 32 + 3 * skill; frame++) {
        x += vx * scale;
        y += vy * scale;
        scale -= (z > 0 ? _kBallAirConstant : _kBallGroundConstant + _pitchBallSpeedFactor) / (512. * speed);
        if (vz) {
            vz -= _kGravityConstant / 65536.;
            z += vz;
        }
        double depth = (y - line) * sign;
        if (depth < 0 || scale <= 0 || z < 0) break;
        if (depth > 54 + 3 * skill || fabs(x - 336) > 64 + 3 * skill || z > 16 + skill / 2) continue;
        if (vz > .6 && z > 5) continue;
        double distance = hypot(x - k->x.s.i, y - k->y.s.i);
        if (distance > 5 + frame * pace / 512.) continue;
        for (int i = 1; i <= 10; i++) {
            Sprite *q = team->opponentsTeam->spritesTable[i];
            if (!q->sentAway && q != _lastPlayerPlayed && hypot(q->x.s.i - x, q->y.s.i - y) + 3 < frame)
                return 0;
            q = team->spritesTable[i];
            if (!q->sentAway && hypot(q->x.s.i - x, q->y.s.i - y) + 6 < frame) return 0;
        }
        k->speed = pace;
        k->destX = (int)round(x);
        k->destY = (int)round(y);
        return 1;
    }
    return 0;
}

/* Read the actual incoming line. A late dive commits to one side and
 * height. The existing kick timer counts down once per attacking poll. */
static int shot(TeamGeneralInfo *team, Sprite *k, int sign, int line, int skill)
{
    Sprite *b = &_ballSprite;
    TeamGeneralInfo *opp = team->opponentsTeam;
    double vx = b->deltaX.raw / 65536., vy = b->deltaY.raw / 65536.;
    if (vy * sign >= -.5 || b->speed < 940 || (opp->passInProgress && !opp->shooting)) return 0;
    double goalX = b->x.s.i + vx * (line - b->y.s.i) / vy;
    if (fabs(goalX - 336) > 39) return 0;
    double t = (k->y.s.i - b->y.s.i) / vy;
    if (t < 0) return 0;
    if (t > 22) return 1; /* keep the angle, don't charge a long shot */
    double target = b->x.s.i + t * vx;
    double height = (b->z.raw + t * (b->deltaZ.raw - (t + 1) * _kGravityConstant / 2.)) / 65536.;
    k->destX = k->x.s.i;
    k->destY = k->y.s.i;
    /* Three to six polls to read the strike. A keeper already in the
     * path can block with his body while his feet are still planted. */
    int reaction = 6 - skill / 2;
    if (opp->passingKickingPlayer && opp->passingKickingPlayer == _lastPlayerPlayed &&
        25 - opp->passKickTimer < reaction) return 1;
    if (height > 17 + skill / 2) {
        k->destX = (int)round(goalX);
        k->destY = line + sign * 4;
        k->speed = 900;
        return 1;
    }
    double gap = fabs(target - k->x.s.i);
    if (t <= 7 && gap > 6 + t && gap < 16 + 4 * t) {
        int dir = target < k->x.s.i ? 6 : 2;
        k->direction = dir;
        GoalkeeperJumping(dir, 0, dir, k, b, team);
        GoalkeeperForceDiveAnim(k, team, height <= 5);
        k->speed = 1340 + 90 * skill;
    } else {
        k->speed = 600 + 48 * skill;
    }
    k->destX = clamp((int)round(target), 232, 440);
    return 1;
}

int RealKeeper_Play(TeamGeneralInfo *team, Sprite *k)
{
    Sprite *b = &_ballSprite;
    int sign = team == &_topTeamData ? 1 : -1;
    int line = sign > 0 ? 129 : 769;
    int inside = sign > 0 ? _ballInUpperPenaltyArea : _ballInLowerPenaltyArea;
    int skill = GetPlayerPointerFromShirtNumber(k, team)->goalieSkill & 7;
    int diving = k->playerState == PL_GOALIE_DIVING_LOW || k->playerState == PL_GOALIE_DIVING_HIGH;
    int ourBall = _lastTeamPlayed == team;
    int carrier = Realistic_Owner() != NULL || team->opponentsTeam->playerHasBall;
    int dx = b->x.s.i - 336, depth = (b->y.s.i - line) * sign;

    if (inside && k != _lastPlayerPlayed) {
        UpdateBallVariables(k, b, team); /* also supplies the shot statistics */
        if (ourBall && !_playerHadBall) {
            if (!diving && k->ballDistance <= 72 && b->z.s.i <= 12) return 1;
        } else {
            int reach = 9 + skill / 3;
            int lift = clamp(b->z.s.i - 12, 0, 8);
            int height = k->playerState == PL_GOALIE_DIVING_LOW ? 9 : 17 + skill / 2;
            if (b->z.s.i <= height && k->ballDistance + lift * lift <= (diving ? reach * reach : 72))
                return save(team, k, sign, skill, diving);
        }
    }
    if (diving) return 0;

    /* The angle bisector meets the goal line in the ratio of the distances
     * to the posts. Step up along it to narrow an unmarked striker's view. */
    double left = hypot(dx + 32, depth), right = hypot(dx - 32, depth);
    double base = 32 * (left - right) / (left + right);
    int close = !ourBall && carrier && depth > 0 && depth < 108 && abs(dx) < 72 &&
                clearance(team, 336, line) > 15;
    int step = clamp(5 + depth / 10 - abs(dx) / 14, 4, 22);
    if (close) {
        step = clamp(12 + (108 - depth) / 2, 10, 29 + 2 * skill);
        if (step > 8 + depth / 2) step = 8 + depth / 2;
    }
    step = clamp(step, 1, depth > 0 ? depth : 1);
    double offset = base + (dx - base) * step / fmax(depth, 1);
    int span = close ? 58 : 30;
    k->destX = 336 + clamp((int)round(offset), -span, span);
    k->destY = line + sign * step;
    k->speed = (close ? 780 : 500) + 36 * skill;
    if (!ourBall && !carrier && depth < 220) {
        if (shot(team, k, sign, line, skill) || intercept(team, k, sign, line, skill)) return 0;
        if (inside && b->speed < 650 && b->z.s.i <= 12 && k->ballDistance < 45 * 45) {
            k->destX = b->x.s.i;
            k->destY = b->y.s.i;
            k->speed = 820 + 28 * skill;
        }
    }
    return 0;
}
#endif
