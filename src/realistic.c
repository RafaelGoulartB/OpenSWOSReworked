/* REALISTIC uses the Amiga clock and free-ball physics. Team decisions run at
 * 25 Hz, integration at 50 Hz. All times below are team updates unless noted. */
#if defined(SWOS_SDL_BUILD) && !defined(SWOS_DET_PROBE)
#include "realistic.h"
#include "ball_physics.h"
#include "dos_mode.h"
#include "netplay_match.h"
#include "random.h"
#include "replay_test.h"
#include "rollback_rig.h"
#include "srp_resim.h"
#include "math68k.h"
#include "match_step.h"
#include "platform_sdl.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

extern int32_t CareerAutopilot_Active(void);
extern int16_t _gameStatePl, _playingPenalties, _penalty, _playerHadBall, _inSubstitutesMenu;
extern TeamGeneralInfo _topTeamData, _bottomTeamData, *_lastTeamPlayed;
extern Sprite _ballSprite, *_lastPlayerPlayed;
extern PlatformInitOptions *g_arcadeOpts;

typedef struct {
    int effort, sprint, recover;
} Runner;

typedef struct {
    int previousDir, tapDir, tapWindow, dash;
    int passWindow, charge;
    RealisticInput aim;
    Sprite *cover, *passReceiver;
} Side;

typedef struct {
    RealisticInput last, release;
    int down, pressed, released, shot;
} Buttons;

static Buttons buttons[2];
static struct {
    Sprite *passer;
    int destX, destY;
    double x, y;
} flight;

static int enabled;
static Runner runners[2][11];
static Side sides[2];
static struct {
    TeamGeneralInfo *team;
    Sprite *player;
    int age, settle, touchDir;
} possession;

static const int xdir[8] = {0, 1, 1, 1, 0, -1, -1, -1};
static const int ydir[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
static const double kPi = 3.141592653589793;

static Runner *runner(const Sprite *p) { return &runners[p->teamNumber - 1][p->playerOrdinal - 1]; }
static Side *side(const TeamGeneralInfo *t) { return &sides[t->teamNumber - 1]; }
static int sq(int n) { return n * n; }
static int distance2(const Sprite *a, const Sprite *b)
{
    return sq(a->x.s.i - b->x.s.i) + sq(a->y.s.i - b->y.s.i);
}
static int limit(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int outfielder(const Sprite *p)
{
    return p && p->playerOrdinal > 1 && !p->sentAway && p->playerState == PL_NORMAL;
}
static int canReceive(const Sprite *p)
{
    /* Allow for the distance a fast pass can travel between team updates. */
    return _ballSprite.z.s.i <= 4 && p->ballDistance <= (_ballSprite.speed >= 1150 ? 49 : 32);
}
static int toward(const Sprite *p, int x, int y)
{
    int32_t dx, dy;
    int16_t d = CalculateDeltaXAndY(x, y, p->x.s.i, p->y.s.i, 256, &dx, &dy);
    return d < 0 ? -1 : ((d + 16) & 255) / 32;
}

static void release(void)
{
    if (possession.team) possession.team->playerHasBall = 0;
    memset(&possession, 0, sizeof possession);
}

void Realistic_Stop(void)
{
    if (!enabled) return;
    release();
    flight.passer = NULL;
    memset(buttons, 0, sizeof buttons);
    memset(sides, 0, sizeof sides);
    for (int i = 0; i < 2; i++) {
        sides[i].previousDir = -1;
        for (int j = 0; j < 11; j++) {
            runners[i][j].sprint = runners[i][j].recover = 0;
            runners[i][j].effort /= 2;
        }
    }
}

void Realistic_Begin(void)
{
    /* Local preferences cannot change resimulation or a peer's game. */
    memset(&possession, 0, sizeof possession);
    enabled = _gameplayStyleOption == GAMEPLAY_REALISTIC && !NetplayMatch_Enabled() && !Rollback_Enabled() &&
              !ReplayTest_Running() && !SrpResim_Armed() && !CareerAutopilot_Active();
    if (enabled) {
        memset(runners, 0, sizeof runners);
        Realistic_Stop();
    }
}

int Realistic_Live(void) { return enabled && _gameStatePl == ST_GAME_IN_PROGRESS && !_playingPenalties; }

Sprite *Realistic_Owner(void) { return possession.player; }
int Realistic_Sprinting(const Sprite *p) { return runner(p)->sprint; }

static void clearTarget(TeamGeneralInfo *team)
{
    team->passingBall = team->passingToPlayer = 0;
    team->passToPlayerPtr = NULL;
}

/* Sample at the input rate. Each team only polls every other frame, so hold
 * onto a tap and the exact vector on release until that player's turn. */
void Realistic_Sample(int player, RealisticInput input, int controls)
{
    Buttons *b = &buttons[player - 1];
    int down = (controls & MATCH_FIRE) != 0;
    if (!input.x && !input.y) {
        input.x = !!(controls & MATCH_RIGHT) - !!(controls & MATCH_LEFT);
        input.y = !!(controls & MATCH_DOWN) - !!(controls & MATCH_UP);
    }
    if (input.shot && !b->last.shot) b->shot = 1;
    if (down && !b->down) b->pressed = 1;
    if (!down && b->down) {
        b->release = input.x || input.y ? input : b->last;
        b->released = 1;
    }
    b->down = down;
    b->last = input;
}

int Realistic_Fire(TeamGeneralInfo *team, int16_t *counter)
{
    Buttons *b = &buttons[team->playerNumber == 2];
    Side *s = side(team);
    int shot = b->shot, tap = b->pressed && b->released;
    RealisticInput aim = b->released ? b->release : b->last;
    b->pressed = b->released = b->shot = 0;
    if (!s->passWindow) s->charge = 0;
    if (team->resetControls || _inSubstitutesMenu || _ballSprite.z.s.i > 4 ||
        (possession.team && possession.team != team) ||
        (team->controlledPlayer && team->controlledPlayer->playerOrdinal == 1))
        return 0;

    team->quickFire = 0;
    team->normalFire = shot;
    if (shot || b->last.shot) {
        s->passWindow = 0;
        *counter = 0;
    } else if (*counter > 0 || tap) {
        s->charge = limit(*counter, 1, REAL_PASS_MAX_TICKS);
        s->aim = aim;
        team->quickFire = 1;
        *counter = 0;
    } else if (*counter < -REAL_PASS_MAX_TICKS) {
        *counter = -REAL_PASS_MAX_TICKS;
    }
    return 1;
}

/* Use the actual ball-to-player vector, including fractional positions.
 * atan2(|cross|, dot) works across north and rejects players behind us. */
static Sprite *alignedPlayer(TeamGeneralInfo *team, Sprite *passer, double x, double y)
{
    int degrees = g_arcadeOpts ? g_arcadeOpts->pass_assist : REAL_PASS_DEFAULT;
    if (!degrees) return NULL;
    double best = degrees * (kPi / 180.0), nearest = 0;
    Sprite *target = NULL;
    for (int i = 0; i < 11; i++) {
        Sprite *p = team->spritesTable[i];
        if (p == passer || p->sentAway || p->playerState != PL_NORMAL) continue;
        double dx = p->x.raw - _ballSprite.x.raw, dy = p->y.raw - _ballSprite.y.raw;
        double dot = x * dx + y * dy;
        if (dot <= 0) continue;
        double error = atan2(fabs(x * dy - y * dx), dot);
        double dist = dx * dx + dy * dy;
        if (error > best || (target && error == best && dist >= nearest)) continue;
        best = error;
        nearest = dist;
        target = p;
    }
    return target;
}

/* The guide and the kick resolve the same stick sample, facing and cone.
 * Looking ahead must not nominate a receiver or change the ball. */
typedef struct {
    double x, y;
    Sprite *target;
} PassDirection;

static PassDirection passDirection(TeamGeneralInfo *team, Sprite *player, RealisticInput aim)
{
    double x = aim.x, y = aim.y;
    if (!x && !y) {
        x = xdir[player->direction & 7];
        y = ydir[player->direction & 7];
    }
    Sprite *target = alignedPlayer(team, player, x, y);
    if (target) {
        x = target->x.raw - _ballSprite.x.raw;
        y = target->y.raw - _ballSprite.y.raw;
    }
    double length = sqrt(x * x + y * y);
    return (PassDirection){x / length, y / length, target};
}

/* One dot per pixel on the longer axis, even at shallow angles. */
static void arrowStroke(int x, int y, int dx, int dy, void (*dot)(int, int))
{
    int steps = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
    for (int i = 1; i <= steps; i++)
        dot(x + (int)round((double)i * dx / steps), y + (int)round((double)i * dy / steps));
}

void Realistic_DrawPassArrow(int bx, int by, void (*dot)(int, int))
{
    TeamGeneralInfo *team = possession.team;
    if (!Realistic_Live() || !team || !team->playerNumber || !outfielder(possession.player) ||
        team->resetControls || _inSubstitutesMenu || _ballSprite.z.s.i > 4) return;
    const Buttons *b = &buttons[team->playerNumber == 2];
    if (!b->down || b->shot || b->last.shot) return;

    PassDirection d = passDirection(team, possession.player, b->last);
    /* Leave a gap at the ball. If aiming through the carrier, slide the
     * arrow along the same ray until it clears the player and marker. */
    int px = possession.player->x.s.i - _ballSprite.x.s.i;
    int py = possession.player->y.s.i - _ballSprite.y.s.i + 2;
    int start = 6;
    for (int i = start; i <= start + 12; i++) {
        double y = i * d.y - py;
        if (fabs(i * d.x - px) <= 6 && y >= -25 && y <= 2) start = i + 1;
    }
    int tx = (int)round((start + 12) * d.x), ty = (int)round((start + 12) * d.y);
    dot(bx + tx, by + ty);
    arrowStroke(bx + tx, by + ty, (int)round(start * d.x) - tx, (int)round(start * d.y) - ty, dot);
    for (int wing = -1; wing <= 1; wing += 2)
        arrowStroke(bx + tx, by + ty, (int)round(-3.5 * d.x - wing * 2.5 * d.y),
                    (int)round(-3.5 * d.y + wing * 2.5 * d.x), dot);
}

int Realistic_Pass(TeamGeneralInfo *team, Sprite *player)
{
    if (!team->playerNumber || !outfielder(player)) return 0;
    Side *s = side(team);
    if (!s->charge) return 0;
    Sprite *ball = &_ballSprite;
    PassDirection d = passDirection(team, player, s->aim);
    clearTarget(team);
    if (d.target) {
        team->passingBall = team->passingToPlayer = 1;
        team->passToPlayerPtr = d.target;
    }
    flight.passer = player;
    flight.x = d.x;
    flight.y = d.y;
    /* Keep a normal, off-pitch destination for collisions and the AI.
     * Only the heading metadata is quantised to the engine's compass. */
    flight.destX = ball->destX = ball->x.s.i + (int)round(2048 * flight.x);
    flight.destY = ball->destY = ball->y.s.i + (int)round(2048 * flight.y);
    ball->fullDirection = (int)round(atan2(d.x, -d.y) * (128.0 / kPi)) & 255;
    /* 25 team polls/s. A tap rolls ~68 pitch units on neutral turf,
     * a full 0.6 s hold ~327. Assistance never changes this speed. */
    ball->speed = 1050 + 90 * (s->charge - 1);
    s->charge = 0;
    ball->z.raw = ball->deltaZ.raw = 0;
    team->leftSpin = team->rightSpin = team->longPass = team->longSpinPass = 0;
    return 1;
}

int Realistic_PassMotion(Sprite *ball, int32_t *dx, int32_t *dy)
{
    if (!flight.passer) return 0;
    /* A post, deflection, another touch or a stop hands physics back. */
    if (flight.passer != _lastPlayerPlayed || flight.destX != ball->destX ||
        flight.destY != ball->destY || !ball->speed || ball->deltaZ.raw) {
        flight.passer = NULL;
        return 0;
    }
    *dx = (int32_t)round(flight.x * ball->speed * 128);
    *dy = (int32_t)round(flight.y * ball->speed * 128);
    return 1;
}

/* The original also nominates a second ball chaser when no pass was made.
 * Keep explicit receivers, but give the owner and his marker sole control. */
void Realistic_Prepare(TeamGeneralInfo *team)
{
    Side *s = side(team);
    Sprite *p = possession.player;
    if (p && (!outfielder(p) || p != _lastPlayerPlayed || _ballSprite.z.s.i > 4 ||
              distance2(p, &_ballSprite) > sq(11))) {
        release();
        p = NULL;
    }
    if (possession.team == team) team->controlledPlayer = p;
    Sprite *target = team->passToPlayerPtr;
    /* While a pass is travelling, the designated receiver is deliberately
     * excluded from the normal selection. Buffer against him, not against
     * whichever teammate is controlled in the meantime. */
    if (s->passWindow) s->passWindow--;
    if (!p && team->playerNumber && team->quickFire && _lastTeamPlayed == team && team->passInProgress) {
        Sprite *receiver = team->passingToPlayer ? target : team->controlledPlayer;
        if (outfielder(receiver) && receiver->ballDistance <= sq(26)) {
            s->passReceiver = receiver;
            s->passWindow = 6;
        }
    }
    if (p || (!team->passingToPlayer && _ballSprite.z.s.i <= 4)) {
        if (!target || target->playerOrdinal != 1) clearTarget(team);
    } else if (outfielder(target) && canReceive(target)) {
        team->controlledPlayer = target;
        clearTarget(team);
    }

    s->cover = NULL;
    int best = sq(150);
    for (int i = 1; i < 11; i++) {
        Sprite *q = team->spritesTable[i];
        Runner *r = runner(q);
        if (r->recover) r->recover--;
        if (p && possession.team != team && q != team->controlledPlayer && outfielder(q) &&
            q->ballDistance < best) {
            best = q->ballDistance;
            s->cover = q;
        }
    }
    if (!team->playerNumber) return;
    int dir = team->currentAllowedDirection;
    if (s->tapWindow) s->tapWindow--;
    if (dir < 0)
        s->dash = 0;
    else if (s->previousDir < 0) {
        s->dash = s->tapWindow && dir == s->tapDir;
        s->tapWindow = s->dash ? 0 : 7;
        s->tapDir = dir;
    }
    if (dir >= 0 && s->previousDir >= 0 && abs(dir - s->previousDir) >= 2 && abs(dir - s->previousDir) <= 6)
        s->dash = 0;
    s->previousDir = dir;
}

/* From the carrier's point of view, is the challenger on the ball side?
 * A back tackle cannot go straight through the carrier, even on a slide. */
static int accessToBall(const Sprite *q)
{
    const Sprite *p = possession.player;
    int x = _ballSprite.x.s.i - p->x.s.i, y = _ballSprite.y.s.i - p->y.s.i;
    if (x == 0 && y == 0) {
        x = xdir[p->direction & 7];
        y = ydir[p->direction & 7];
    }
    return x * (q->x.s.i - p->x.s.i) + y * (q->y.s.i - p->y.s.i);
}

int Realistic_Slide(TeamGeneralInfo *team, Sprite *p)
{
    if (possession.player && (team == possession.team || accessToBall(p) <= 0)) return 0;
    if (possession.player) runner(possession.player)->recover = 6;
    release();
    return 1;
}

static int challenge(TeamGeneralInfo *team, Sprite *p)
{
    Sprite *owner = possession.player;
    int dot = accessToBall(p);
    if (dot <= 0 || p->ballDistance > 36 || runner(p)->recover) return 0;
    PlayerInfo *def = GetPlayerPointerFromShirtNumber(p, team);
    PlayerInfo *att = GetPlayerPointerFromShirtNumber(owner, possession.team);
    int exposed = distance2(owner, &_ballSprite) >= 25;
    int chance = (exposed ? 26 : dot >= 16 ? 16 : 8) + 2 * (def->tackling - att->ballControl);
    if ((Rand() & 31) >= limit(chance, 3, 31)) {
        runner(p)->recover = 8; /* missed step, never a whole-team lock */
        return 0;
    }
    runner(owner)->recover = 7;
    release();
    return 1;
}

/* Put the ball on a short path toward the receiving foot. Re-evaluate
 * after two physics frames, so neither turning nor stopping teleports it. */
static void carry(TeamGeneralInfo *team, Sprite *p)
{
    Sprite *b = &_ballSprite;
    int dir = team->currentAllowedDirection;
    int moving = dir >= 0;
    int settling = possession.age < possession.settle;
    if (!moving) dir = p->direction & 7;
    if (settling && possession.touchDir >= 0) dir = possession.touchDir;
    int reach = !moving ? 3 : runner(p)->sprint ? 7 : 4;
    if (dir & 1) reach = (reach * 3 + 2) / 4;
    int x = p->x.s.i + reach * xdir[dir] + p->deltaX.raw / 32768;
    int y = p->y.s.i + reach * ydir[dir] + p->deltaY.raw / 32768;
    int dx = x - b->x.s.i, dy = y - b->y.s.i;
    int span = abs(dx) > abs(dy) ? abs(dx) + abs(dy) / 2 : abs(dy) + abs(dx) / 2;
    b->destX = x;
    b->destY = y;
    b->speed = limit(span * 248, 0, settling ? 730 : 1270);
    if (possession.age < 1000) possession.age++;
    team->playerHasBall = 1;
    team->controlledPlDirection = dir;
    _lastTeamPlayed = team;
    _lastPlayerPlayed = p;
}

static int receive(TeamGeneralInfo *team, Sprite *p, int won)
{
    Sprite *b = &_ballSprite;
    PlayerInfo *pi = GetPlayerPointerFromShirtNumber(p, team);
    int dir = team->currentAllowedDirection;
    int incoming = b->direction >= 0 ? b->direction & 7 : p->direction & 7;
    int turn = dir < 0 ? 0 : abs(dir - incoming);
    if (turn > 4) turn = 8 - turn;
    int behind = abs(((incoming + 4) & 7) - (p->direction & 7));
    if (behind > 4) behind = 8 - behind;
    int difficulty = b->speed + (dir >= 0 ? turn * 120 : -180) + (b->speed > 900 ? behind * 45 : 0) +
                     (runner(p)->sprint ? 360 : 0) - 130 * pi->ballControl;
    _playerHadBall = won;
    _lastTeamPlayed = team;
    _lastPlayerPlayed = p;
    _penalty = 0;
    clearTarget(team);
    clearTarget(team->opponentsTeam);
    side(team->opponentsTeam)->passWindow = 0;
    team->passingKickingPlayer = team->opponentsTeam->passingKickingPlayer = NULL;
    team->passKickTimer = team->playerSwitchTimer = team->passInProgress = 0;
    team->shooting = 0;
    ResetBothTeamSpinTimers();
    b->z.raw = b->deltaZ.raw = 0;
    if (!won && difficulty > 1850) {
        /* A hard ball against the run escapes along its incoming line. */
        b->speed = limit(difficulty / 2, 800, 1280);
        runner(p)->recover = 5;
        return 0;
    }
    possession.team = team;
    possession.player = p;
    possession.settle = limit(3 + difficulty / 450, 3, 7);
    possession.touchDir = dir;
    return 1;
}

/* The nearest defender contains, then closes on a bad touch, a turn away,
 * a receiver pinned to the line, or an immediate threat to goal. */
static int press(TeamGeneralInfo *team)
{
    Sprite *p = possession.player;
    int ownGoal = team == &_topTeamData ? 129 : 769;
    int back = ydir[p->direction & 7] * (ownGoal - p->y.s.i) < 0;
    return distance2(p, &_ballSprite) >= 36 || possession.age >= 43 || abs(p->y.s.i - ownGoal) < 125 ||
           p->x.s.i < 108 || p->x.s.i > 563 || (back && possession.age >= 12);
}

int Realistic_AI(TeamGeneralInfo *team, Sprite *p)
{
    if (!outfielder(p) || _inSubstitutesMenu || _ballSprite.z.s.i > 4 || team->spinTimer >= 0 || _penalty)
        return 0;
    if (possession.team == team && possession.age >= possession.settle)
        return 0; /* normal pass, shot and aftertouch decisions */
    team->firePressed = team->fireThisFrame = team->quickFire = team->normalFire = 0;
    /* The CPU can also cushion a pass before deciding where to go. */
    team->currentAllowedDirection = possession.team == team || (!possession.player && canReceive(p))
                                        ? -1
                                        : toward(p, _ballSprite.x.s.i, _ballSprite.y.s.i);
    return 1;
}

static void mark(TeamGeneralInfo *team, Sprite *p)
{
    Sprite *owner = possession.player;
    int goal = team == &_topTeamData ? -1 : 1;
    int x = _ballSprite.x.s.i, y = _ballSprite.y.s.i;
    if (!press(team)) {
        /* Screen the direct route to goal, instead of tackling immediately. */
        x += limit((336 - x) / 5, -12, 12);
        y += goal * 21;
    } else if (accessToBall(p) <= 0 && distance2(p, owner) < 225) {
        /* Work around the shielding shoulder. Keep the same side on a tie. */
        int d = owner->direction & 7;
        int cross = (p->x.s.i - owner->x.s.i) * ydir[d] - (p->y.s.i - owner->y.s.i) * xdir[d];
        int offset = cross < 0 ? -8 : 8;
        x += offset * ydir[d];
        y -= offset * xdir[d];
    }
    p->destX = limit(x, 81, 590);
    p->destY = limit(y, 129, 769);
}

void Realistic_OffBall(TeamGeneralInfo *team, Sprite *p)
{
    if (!possession.player || possession.team == team || !outfielder(p)) return;
    int bx = _ballSprite.x.s.i, by = _ballSprite.y.s.i;
    if (p == side(team)->cover) {
        int goal = team == &_topTeamData ? -1 : 1;
        /* Cover behind the marker, offset toward the centre. */
        p->destX = limit(bx + (bx < 336 ? 24 : -24), 81, 590);
        p->destY = limit(by + goal * 45, 129, 769);
        return;
    }
    /* Shift from the formation anchor toward a nearby passing lane. */
    int best = sq(58), x = p->destX, y = p->destY;
    for (int i = 1; i < 11; i++) {
        Sprite *q = possession.team->spritesTable[i];
        if (!outfielder(q) || q == possession.player) continue;
        int lx = (3 * q->x.s.i + bx) / 4, ly = (3 * q->y.s.i + by) / 4;
        int d = sq(lx - p->destX) + sq(ly - p->destY);
        if (d < best) {
            best = d;
            x = lx;
            y = ly;
        }
    }
    p->destX += (x - p->destX) * 2 / 3;
    p->destY += (y - p->destY) * 2 / 3;
}

/* Called once for the controlled outfielder. Leave aerial play, restarts
 * and the actual pass/shot (incl. spin and statistics) to UpdatePlayers. */
int Realistic_Control(TeamGeneralInfo *team, Sprite *p)
{
    if (!outfielder(p) || _ballSprite.z.s.i > 4) return REAL_ORIGINAL;
    Side *s = side(team);
    int dir = team->currentAllowedDirection;
    int cpu = !team->playerNumber;
    int won = 0;
    if (possession.player && possession.player != p) {
        if (team != possession.team && !runner(p)->recover && (cpu || dir >= 0)) won = challenge(team, p);
        if (!won) {
            s->passWindow = 0;
            if (cpu) {
                mark(team, p);
                return REAL_DESTINATION;
            }
            /* A slide still uses the normal foul and recovery rules. */
            if (team->fireThisFrame && team->plNotFarFromBall) return REAL_ORIGINAL;
            return REAL_MOVE;
        }
    }

    if (!possession.player) {
        if (!canReceive(p) || runner(p)->recover) {
            if (!cpu && team->fireThisFrame && _lastTeamPlayed != team && team->plNotFarFromBall)
                return REAL_ORIGINAL;
            return REAL_MOVE;
        }
        if (!won && !cpu && s->passWindow && s->passReceiver == p)
            team->quickFire = 1;
        s->passWindow = 0;
        if (!won && !cpu && (team->quickFire || team->normalFire)) {
            /* First-time release, before a difficult touch can spill. */
            _ballSprite.deltaZ.raw = 0;
        } else {
            if (!receive(team, p, won)) return REAL_MOVE;
            if (cpu || won) team->quickFire = team->normalFire = 0;
        }
    }
    if (team->quickFire || team->normalFire) {
        release();
        /* The animation uses eight directions. Take even that from the
         * buffered pass, so a later stick movement cannot turn a neutral pass. */
        if (!cpu && team->quickFire)
            dir = s->aim.x || s->aim.y ? (int)round(atan2(s->aim.x, -s->aim.y) * (4.0 / kPi)) & 7 : -1;
        if (dir < 0) dir = p->direction & 7;
        team->currentAllowedDirection = p->direction = dir;
        /* A sprint can put the ball just beyond the standard short-pass gate. */
        team->plVeryCloseToBall = 1;
        return REAL_RELEASE;
    }
    carry(team, p);
    return REAL_MOVE;
}

/* Approach the desired vector with bounded acceleration, faster braking,
 * and inertia on reversals. Deltas are 16.16 units per physics frame. */
void Realistic_Motion(TeamGeneralInfo *team, Sprite *p, int32_t *dx, int32_t *dy)
{
    if (!outfielder(p)) return;
    Runner *r = runner(p);
    int controlled = team->controlledPlayer == p;
    int carrying = possession.player == p;
    int closing = controlled && !team->playerNumber && possession.player && !carrying;
    int sprint = controlled && (team->playerNumber ? side(team)->dash
                                : closing          ? press(team)
                                                   : !carrying && p->ballDistance > sq(55));
    int pace = controlled ? 55 : p == team->passToPlayerPtr ? 58 : 35;
    if (p == side(team)->cover) pace = 46;
    if (carrying) pace = possession.age <= possession.settle ? 20 : 46;
    if (closing && !sprint) pace = 40;
    if (r->recover) pace = 20;
    r->sprint = sprint && (*dx || *dy) && !r->recover && (!carrying || possession.age > possession.settle);
    if (r->sprint) {
        /* A full burst fades after about two seconds. Walking recovers faster. */
        pace = (carrying ? 88 : 85) - limit((r->effort - 45) / 2, 0, 25);
        r->effort = limit(r->effort + 1, 0, 100);
    } else {
        r->effort = limit(r->effort - (!*dx && !*dy ? 3 : 1), 0, 100);
    }
    int vx = p->deltaX.raw, vy = p->deltaY.raw;
    int tx = *dx * pace / 100, ty = *dy * pace / 100;
    int braking = (!tx && !ty) || ((int64_t)vx * tx + (int64_t)vy * ty <= 0 && (vx || vy));
    int accel = braking ? 17500 : 6500;
    int changeX = tx - vx, changeY = ty - vy;
    int span = abs(changeX) > abs(changeY) ? abs(changeX) : abs(changeY);
    if (span > accel) {
        tx = vx + (int64_t)changeX * accel / span;
        ty = vy + (int64_t)changeY * accel / span;
    }
    /* clampAxis stops at the destination. Give residual velocity space to
     * brake before a stop or reversal instead of snapping across the turn. */
    if ((tx > 0 && p->destX <= p->x.s.i) || (tx < 0 && p->destX >= p->x.s.i))
        p->destX = p->x.s.i + (tx > 0 ? 8 : -8);
    if ((ty > 0 && p->destY <= p->y.s.i) || (ty < 0 && p->destY >= p->y.s.i))
        p->destY = p->y.s.i + (ty > 0 ? 8 : -8);
    *dx = tx;
    *dy = ty;
    p->speed = p->speed * pace / 100;
    p->frameDelay = limit(15 - p->speed / 110, 6, 14);
}

/* Separate opponents at the ball, preserving the planted carrier's position.
 * Re-evaluate every frame so a fast run cannot pass through a shield. */
void Realistic_Separate(void)
{
    Sprite *p = possession.player;
    if (!outfielder(p) || _lastPlayerPlayed != p) return;
    for (int i = 1; i < 11; i++) {
        Sprite *q = possession.team->opponentsTeam->spritesTable[i];
        if (!outfielder(q)) continue;
        int dx = q->x.s.i - p->x.s.i, dy = q->y.s.i - p->y.s.i;
        if (sq(dx) + sq(dy) >= 49) continue;
        if (!dx && !dy) dx = 1;
        int d = toward(p, p->x.s.i + dx, p->y.s.i + dy);
        int offset = d & 1 ? 5 : 7;
        q->x.s.i = p->x.s.i + xdir[d] * offset;
        q->y.s.i = p->y.s.i + ydir[d] * offset;
    }
}
#endif
