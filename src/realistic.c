/* REALISTIC uses the Amiga clock and free-ball physics. Team decisions run at
 * 25 Hz, integration at 50 Hz. All times below are team updates unless noted. */
#if defined(SWOS_SDL_BUILD) && !defined(SWOS_DET_PROBE)
#include "realistic.h"
#include "realistic_attack.h"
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
#include "player_anim.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

extern int32_t CareerAutopilot_Active(void);
extern int16_t _kBallGroundConstant;
extern volatile uint16_t _paused;
extern uint16_t _normalReplayRunning;
extern int16_t _gameStatePl, _playingPenalties, _penalty, _playerHadBall, _inSubstitutesMenu;
extern TeamGeneralInfo _topTeamData, _bottomTeamData, *_lastTeamPlayed;
extern Sprite _ballSprite, *_lastPlayerPlayed;
extern PlatformInitOptions *g_arcadeOpts;

typedef struct {
    double effort, sprint;
    int recover;
} Runner;

typedef struct {
    int previousDir, tapDir, tapWindow, dash;
    int passWindow, charge, firstShot;
    RealisticInput aim;
    Sprite *cover, *passReceiver;
} Side;

typedef struct {
    RealisticInput last, release;
    int down, pressed, released, shot, cancel;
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
    int touchFrames, firstTime, destX, destY;
    double footX, footY;
    int roll;
    double rollX, rollY;
} possession;

static int lastTouch, touchTimer;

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
static int nearBall(const Sprite *p)
{
    /* Legacy low bounce and CPU approach only. Rolling contacts are
     * resolved for both teams together in Realistic_GroundMotion. */
    return _ballSprite.z.s.i <= 4 && p->ballDistance <= (_ballSprite.speed >= 1150 ? 49 : 32);
}
static int toward(const Sprite *p, int x, int y)
{
    int32_t dx, dy;
    int16_t d = CalculateDeltaXAndY(x, y, p->x.s.i, p->y.s.i, 256, &dx, &dy);
    return d < 0 ? -1 : ((d + 16) & 255) / 32;
}

/* A pass is the only release that can keep the attacking shape. */
static void release(int passing)
{
    if (!passing) Attack_Reset();
    if (possession.team) possession.team->playerHasBall = 0;
    touchTimer = 0;
    memset(&possession, 0, sizeof possession);
}

void Realistic_Stop(void)
{
    if (!enabled) return;
    release(0);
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
        Attack_Drill(0);
        memset(runners, 0, sizeof runners);
        Realistic_Stop();
    }
}

int Realistic_Live(void) { return enabled && _gameStatePl == ST_GAME_IN_PROGRESS && !_playingPenalties; }

Sprite *Realistic_Owner(void) { return possession.player; }
int Realistic_Sprinting(const Sprite *p) { return runner(p)->sprint > 0; }
int Realistic_LastTouch(void) { return touchTimer ? lastTouch : REAL_TOUCH_NONE; }

static void clearTarget(TeamGeneralInfo *team)
{
    team->passingBall = team->passingToPlayer = 0;
    team->passToPlayerPtr = NULL;
}

/* A lost device or focus is not a pass release. Drain the old fire
 * counter and wait for neutral before accepting another chord. */
void Realistic_CancelInput(int player)
{
    buttons[player - 1] = (Buttons){.cancel = 1};
    if (possession.team && possession.team->playerNumber == player) Attack_CancelInput();
}

/* Sample at the input rate. Each team only polls every other frame, so hold
 * onto a tap and the exact vector on release until that player's turn. */
void Realistic_Sample(int player, RealisticInput input, int controls)
{
    Buttons *b = &buttons[player - 1];
    int down = (controls & MATCH_FIRE) != 0;
    int disconnected = b->last.device && b->last.device != input.device;
    if (_paused || _normalReplayRunning || _inSubstitutesMenu || (disconnected && (b->down || b->last.shoulders)))
        Realistic_CancelInput(player);
    if (b->cancel) {
        b->last = input;
        b->down = down;
        return;
    }
    if (possession.team && possession.team->playerNumber == player && !possession.team->resetControls)
        Attack_Input(input.shoulders, input.shoulders & ~b->last.shoulders, down || b->down, input.shot);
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
    if (b->cancel) {
        s->charge = s->passWindow = 0;
        *counter = team->normalFire = team->quickFire = 0;
        b->cancel = b->down || b->last.shot || b->last.shoulders;
        return 1;
    }
    int shot = b->shot, tap = b->pressed && b->released;
    RealisticInput aim = b->released ? b->release : b->last;
    b->pressed = b->released = b->shot = 0;
    if (!s->passWindow) s->charge = 0;
    if (team->resetControls || _inSubstitutesMenu || _ballSprite.z.s.i > 4 ||
        (possession.team && possession.team != team) ||
        (team->controlledPlayer && team->controlledPlayer->playerOrdinal == 1))
        return 0;

    /* A press can be polled just before physical contact. Restore it
     * exactly once, on the receiver's next turn, even with B still held. */
    int buffered = s->passWindow && possession.firstTime && possession.team == team &&
                   s->passReceiver == possession.player;
    if (buffered) s->passWindow = 0;
    team->quickFire = buffered && !s->firstShot;
    team->normalFire = shot || (buffered && s->firstShot);
    if (team->normalFire || b->last.shot) {
        team->quickFire = 0;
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

void Realistic_DrawPassLine(int bx, int by, void (*dot)(int, int))
{
    if (g_arcadeOpts && !g_arcadeOpts->pass_line) return;
    TeamGeneralInfo *team = possession.team;
    if (!Realistic_Live() || !team || !team->playerNumber || !outfielder(possession.player) ||
        team->resetControls || _inSubstitutesMenu || _ballSprite.z.s.i > 4) return;
    const Buttons *b = &buttons[team->playerNumber == 2];
    if (!b->down || b->cancel || b->shot || b->last.shot) return;

    PassDirection d = passDirection(team, possession.player, b->last);
    /* Leave a gap at the ball. If aiming through the carrier, slide the
     * line along the same ray until it clears the player and marker. */
    int px = possession.player->x.s.i - _ballSprite.x.s.i;
    int py = possession.player->y.s.i - _ballSprite.y.s.i + 2;
    int start = 6;
    for (int i = start; i <= start + 12; i++) {
        double y = i * d.y - py;
        if (fabs(i * d.x - px) <= 6 && y >= -25 && y <= 2) start = i + 1;
    }

    /* A single white stroke, one pixel wide at every angle. */
    int x = (int)round(start * d.x), y = (int)round(start * d.y);
    int dx = (int)round((start + 12) * d.x) - x, dy = (int)round((start + 12) * d.y) - y;
    int steps = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
    for (int i = 0; i <= steps; i++)
        dot(bx + x + (int)round((double)i * dx / steps), by + y + (int)round((double)i * dy / steps));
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
    /* Scale the release speed, keeping the 0.6 s charge cap and free-ball
     * friction unchanged. 100% is the original REALISTIC charge curve. */
    int power = g_arcadeOpts ? g_arcadeOpts->pass_power : REAL_PASS_POWER_DEFAULT;
    int speed = 1050 + 90 * (s->charge - 1);
    ball->speed = (speed * power + 50) / 100;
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
        Attack_Reset();
        return 0;
    }
    *dx = (int32_t)round(flight.x * ball->speed * 128);
    *dy = (int32_t)round(flight.y * ball->speed * 128);
    return 1;
}

/* A deflection can change the destination without changing the last
 * player. Never resume a touch or dribble after that or a bounce. */
static int touchInterrupted(const Sprite *b)
{
    return (possession.touchFrames || possession.firstTime || possession.roll) &&
           (b->deltaZ.raw || b->destX != possession.destX || b->destY != possession.destY);
}

/* The original also nominates a second ball chaser when no pass was made.
 * Keep explicit receivers, but give the owner and his marker sole control. */
void Realistic_Prepare(TeamGeneralInfo *team)
{
    Side *s = side(team);
    Sprite *p = possession.player;
    if (p && (!outfielder(p) || p != _lastPlayerPlayed || _ballSprite.z.s.i > 4 ||
              distance2(p, &_ballSprite) > sq(11) || touchInterrupted(&_ballSprite))) {
        if (p == _lastPlayerPlayed && touchInterrupted(&_ballSprite))
            runner(p)->recover = 2; /* let the deflection leave this foot */
        side(possession.team)->passWindow = 0;
        release(0);
        p = NULL;
    }
    if (possession.team == team) team->controlledPlayer = p;
    Sprite *target = team->passToPlayerPtr;
    /* While a pass is travelling, the designated receiver is deliberately
     * excluded from the normal selection. Buffer against him, not against
     * whichever teammate is controlled in the meantime. */
    if (s->passWindow) s->passWindow--;
    if (!p && team->playerNumber && (team->quickFire || team->normalFire)) {
        Sprite *receiver = team->passingToPlayer ? target : team->controlledPlayer;
        int buffer = team->quickFire && _lastTeamPlayed == team && team->passInProgress;
        if (outfielder(receiver) && receiver->ballDistance <= (buffer ? sq(26) : sq(8))) {
            s->passReceiver = receiver;
            s->passWindow = buffer ? 6 : 1;
            s->firstShot = team->normalFire;
        }
    }
    if (p || (!team->passingToPlayer && _ballSprite.z.s.i <= 4)) {
        if (!target || target->playerOrdinal != 1) clearTarget(team);
    } else if (_ballSprite.deltaZ.raw && outfielder(target) && nearBall(target)) {
        team->controlledPlayer = target;
        clearTarget(team);
    }

    Attack_Prepare(team, p, team->playerNumber && buttons[team->playerNumber == 2].down);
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
    /* Crossing the dead zone twice during a slow dribble isn't a dash.
     * A stick flick has to reach the outer ring, with a return to neutral
     * between flicks. Digital directions still count immediately. */
    const RealisticInput *in = &buttons[team->playerNumber == 2].last;
    int strong = !in->travel || in->travel >= 0.8;
    if (in->trigger) {
        s->dash = s->tapWindow = 0;
    } else if (dir < 0) {
        s->dash = 0;
    } else if (s->previousDir < 0 && strong) {
        s->dash = s->tapWindow && dir == s->tapDir;
        s->tapWindow = s->dash ? 0 : 7;
        s->tapDir = dir;
    }
    if (in->travel && in->travel < 0.55) s->dash = 0;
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
    release(0);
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
    release(0);
    return 1;
}

/* CPU touches retain the original two-frame path. Human touches use
 * the actual player step, available later this frame in GroundMotion. */
static void carry(TeamGeneralInfo *team, Sprite *p)
{
    Sprite *b = &_ballSprite;
    int dir = team->currentAllowedDirection;
    int moving = dir >= 0;
    int settling = possession.age < possession.settle;
    if (!moving) dir = p->direction & 7;
    if (settling && possession.touchDir >= 0) dir = possession.touchDir;
    if (team->playerNumber) {
        if (!possession.touchFrames && !possession.roll) {
            possession.roll = 1;
            possession.destX = b->destX;
            possession.destY = b->destY;
        }
    } else if (!possession.touchFrames) {
        int reach = !moving ? 3 : runner(p)->sprint ? 7 : 4;
        if (dir & 1) reach = (reach * 3 + 2) / 4;
        int x = p->x.s.i + reach * xdir[dir] + p->deltaX.raw / 32768;
        int y = p->y.s.i + reach * ydir[dir] + p->deltaY.raw / 32768;
        int dx = x - b->x.s.i, dy = y - b->y.s.i;
        int span = abs(dx) > abs(dy) ? abs(dx) + abs(dy) / 2 : abs(dy) + abs(dx) / 2;
        b->destX = x;
        b->destY = y;
        b->speed = limit(span * 248, 0, settling ? 730 : 1270);
    }
    if (possession.age < 1000) possession.age++;
    team->playerHasBall = 1;
    team->controlledPlDirection = dir;
    _lastTeamPlayed = team;
    _lastPlayerPlayed = p;
}

static void registerTouch(TeamGeneralInfo *team, Sprite *p, int won)
{
    Sprite *b = &_ballSprite;
    flight.passer = NULL;
    touchTimer = 0;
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
}

/* Preserve the standing challenge and low-bounce handling. */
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
                     (int)(360 * runner(p)->sprint) - 130 * pi->ballControl;
    registerTouch(team, p, won);
    if (!won && difficulty > 1850) {
        Attack_Reset();
        /* A hard ball against the run escapes along its incoming line. */
        b->speed = limit(difficulty / 2, 800, 1280);
        runner(p)->recover = 5;
        return 0;
    }
    possession.team = team;
    possession.player = p;
    Attack_Touch(team, p);
    possession.settle = limit(3 + difficulty / 450, 3, 7);
    possession.touchDir = dir;
    return 1;
}

typedef struct {
    TeamGeneralInfo *team;
    Sprite *player;
    double time, distance2, x, y, vx, vy;
} Contact;

/* Sweep the relative segment against a circle shifted toward the toes.
 * A stretched leg reaches 8 in front, 6.32 sideways, 5 behind. No history
 * survives across a kick, bounce or restart. Coordinates are pitch units. */
static void tryContact(Contact *best, TeamGeneralInfo *team, Sprite *p, const Sprite *b)
{
    if (!outfielder(p) || p->z.s.i || !p->onScreen || runner(p)->recover ||
        p == team->passingKickingPlayer) return;

    double x = (b->x.raw - p->x.raw) / 65536., y = (b->y.raw - p->y.raw) / 65536.;
    int32_t dx, dy;
    PlayerStepDelta(p, &dx, &dy);
    double vx = dx / 65536., vy = dy / 65536.;
    double ux = b->deltaX.raw / 65536. - vx, uy = b->deltaY.raw / 65536. - vy;
    if (fabs(x) > 8 + fabs(ux) || fabs(y) > 8 + fabs(uy)) return;

    int dir = p->direction & 7;
    double forward = b->speed ? 1.5 : 1.;
    if (dir & 1) forward /= sqrt(2.);
    double cx = x - forward * xdir[dir], cy = y - forward * ydir[dir];
    double radius = b->speed ? 6.5 : 5.5;
    double c = cx * cx + cy * cy - radius * radius;
    double t = 0;
    if (c > 0) {
        double dot = cx * ux + cy * uy;
        if (dot >= 0) return;
        double a = ux * ux + uy * uy;
        double discriminant = dot * dot - a * c;
        if (discriminant < 0) return;
        t = c / (-dot + sqrt(discriminant));
        if (t > 1) return;
    }
    x += t * ux;
    y += t * uy;
    double d2 = x * x + y * y;
    /* Already overlapping: prefer the nearer body, then the interceptor.
     * The final tie is independent of polling order and ends of the pitch. */
    if (best->player) {
        if (t != best->time) {
            if (t > best->time) return;
        } else if (d2 != best->distance2) {
            if (d2 > best->distance2) return;
        } else if (team != best->team && _lastTeamPlayed) {
            if (team == _lastTeamPlayed) return;
        } else if (p->playerOrdinal > best->player->playerOrdinal ||
                   (p->playerOrdinal == best->player->playerOrdinal && team->teamNumber > best->team->teamNumber))
            return;
    }
    *best = (Contact){team, p, t, d2, x, y, vx, vy};
}

/* One deterministic scale, in launch-speed units. Running with the pass
 * is easier than crossing its path or cutting back at full stretch. */
static int touchQuality(const Contact *hit, double x, double y, double cut)
{
    Sprite *p = hit->player;
    int dir = p->direction & 7;
    double facing = (x * xdir[dir] + y * ydir[dir]) / (dir & 1 ? sqrt(2.) : 1.);
    double along = x * hit->vx + y * hit->vy;
    double across = fabs(x * hit->vy - y * hit->vx);
    double stretch = fmax(0, fabs(x * hit->y - y * hit->x) - 4);
    int skill = GetPlayerPointerFromShirtNumber(p, hit->team)->ballControl;
    double difficulty = _ballSprite.speed - 145 * skill + 180 * (1 + facing) + 65 * stretch +
                        120 * hypot(hit->vx, hit->vy) + 150 * across - 80 * along +
                        340 * runner(p)->sprint + cut;
    if (difficulty < 750) return REAL_TOUCH_CLOSE;
    if (difficulty < 1400) return REAL_TOUCH_GOOD;
    if (difficulty < 1850) return REAL_TOUCH_SECOND;
    if (difficulty < 2250) return REAL_TOUCH_LOOSE;
    return REAL_TOUCH_HEAVY;
}

static void firstTouch(Sprite *b, const Contact *hit)
{
    TeamGeneralInfo *team = hit->team;
    Sprite *p = hit->player;
    Side *s = side(team);
    const Buttons *input = team->playerNumber ? &buttons[team->playerNumber == 2] : NULL;
    double ax = input ? input->last.x : 0, ay = input ? input->last.y : 0;
    double stick = hypot(ax, ay);
    double dx = b->deltaX.raw, dy = b->deltaY.raw;
    int32_t stepX = (int32_t)round(dx * hit->time), stepY = (int32_t)round(dy * hit->time);
    int impactX = (b->x.raw + stepX) >> 16, impactY = (b->y.raw + stepY) >> 16;
    /* Leave an earlier crossing of the line to CheckIfBallOutOfPlay. */
    if (impactX < 81 || impactX > 590 || impactY < 129 || impactY > 769) return;
    double length = hypot(dx, dy);
    double x = length ? dx / length : 0, y = length ? dy / length : 0;
    double alignment = stick ? (ax * x + ay * y) / stick : 0;
    int moving = length > 0 && b->speed > 0;
    int grade = moving ? touchQuality(hit, x, y, stick ? 100 * (1 - alignment) : -180) : REAL_TOUCH_NONE;

    /* Finish only the part of this step before impact. The normal kick
     * path consumes a buffered release on the receiver's next team poll. */
    b->deltaX.raw = stepX;
    b->deltaY.raw = stepY;
    registerTouch(team, p, 0);
    team->controlledPlayer = p;
    team->opponentsTeam->playerHasBall = 0;
    team->opponentsTeam->passInProgress = 0;
    if (s->passReceiver != p) s->passWindow = 0;
    int firstTime = input && (s->passWindow || input->released || input->shot);
    if (!firstTime && moving) {
        lastTouch = grade;
        touchTimer = 32; /* physics frames, for the drill */
    }
    if (!firstTime && grade >= REAL_TOUCH_LOOSE) {
        Attack_Reset();
        /* A bobble stays recoverable. A heavy touch keeps more momentum.
         * Both are genuinely free balls, including for nearby defenders. */
        int heavy = grade == REAL_TOUCH_HEAVY;
        if (stick) {
            x += 0.45 * ax / stick;
            y += 0.45 * ay / stick;
        }
        b->destX = b->x.s.i + (int)round(2048 * x);
        b->destY = b->y.s.i + (int)round(2048 * y);
        b->speed = heavy ? limit(b->speed / 2, 780, 1200) : limit(b->speed / 4, 550, 620);
        runner(p)->recover = heavy ? 9 : 8;
        return;
    }

    possession.team = team;
    possession.player = p;
    Attack_Touch(team, p);
    possession.firstTime = firstTime;
    team->playerHasBall = 1;
    b->speed = 0;
    possession.destX = b->destX = impactX;
    possession.destY = b->destY = impactY;
    possession.touchDir = -1;
    possession.settle = 3;
    if (!moving || firstTime) return;

    /* Cushion on the near foot in neutral. A cut back brakes the ball,
     * a sideways touch opens the body, following the pass lets it run. */
    double reach = grade == REAL_TOUCH_CLOSE ? 2.25 : 3.25;
    if (stick) reach += 1.5 * (1 + alignment);
    if (grade == REAL_TOUCH_SECOND) reach = 5.75 + (stick ? 1 + alignment : 0);
    double dist = sqrt(hit->distance2);
    possession.footX = reach * (stick ? ax / stick : dist ? hit->x / dist : -x);
    possession.footY = reach * (stick ? ay / stick : dist ? hit->y / dist : -y);
    possession.touchFrames = grade == REAL_TOUCH_SECOND ? 16 : 12;
    possession.settle = possession.touchFrames / 2;
}

/* Approach the intended foot at a bounded speed, preserving sub-pixel
 * angles through the whole touch. A regular trap needs a second motion. */
static void settleBall(Sprite *b)
{
    Sprite *p = possession.player;
    if (possession.touchFrames == 6 && lastTouch == REAL_TOUCH_SECOND) {
        possession.footX *= 0.5;
        possession.footY *= 0.5;
    }
    int32_t vx, vy;
    PlayerStepDelta(p, &vx, &vy);
    double dx = p->x.raw + vx - b->x.raw + possession.footX * 65536;
    double dy = p->y.raw + vy - b->y.raw + possession.footY * 65536;
    double length = hypot(dx, dy);
    const double maxStep = 1.5 * 65536;
    double scale = length > maxStep ? maxStep / length : 1;
    b->deltaX.raw = (int32_t)round(dx * scale);
    b->deltaY.raw = (int32_t)round(dy * scale);
    b->speed = (int)round(length * scale / 128);
    possession.destX = b->destX = p->x.s.i + (int)round(possession.footX);
    possession.destY = b->destY = p->y.s.i + (int)round(possession.footY);
    if (b->speed) {
        b->fullDirection = (int)round(atan2(dx, -dy) * (128.0 / kPi)) & 255;
        b->direction = ((b->fullDirection + 16) & 255) / 32;
    }
    possession.touchFrames--;
}

/* Push the ball into space, then let it roll under the usual friction
 * until the next stride. The carrier cannot steer a ball out of reach. */
static void dribble(Sprite *b)
{
    Sprite *p = possession.player;
    double x = (b->x.raw - p->x.raw) / 65536., y = (b->y.raw - p->y.raw) / 65536.;
    double distance = hypot(x, y);
    if (distance > 8) {
        release(0);
        return;
    }
    if (--possession.roll == 0) {
        int32_t dx, dy;
        PlayerStepDelta(p, &dx, &dy);
        double vx = dx / 65536., vy = dy / 65536.;
        double speed = hypot(vx, vy);
        int frames = limit(3 + (int)(2 * speed), 3, 6);
        if (speed) {
            double lead = 2.4 + 2.4 * speed;
            x = vx * (frames + lead / speed) - x;
            y = vy * (frames + lead / speed) - y;
        } else {
            /* Trap on the same side, even between two sprite bearings. */
            double pull = distance > 3 ? (3 - distance) / distance : 0;
            x *= pull;
            y *= pull;
        }
        double length = hypot(x, y);
        possession.roll = frames;
        possession.rollX = length ? x / length : 0;
        possession.rollY = length ? y / length : 0;
        /* Mean loss per step over this stride. Cap the impulse and let
         * very short touches stop naturally instead of overshooting. */
        double push = length * 512 / frames;
        double loss = _kBallGroundConstant * (frames - 1) / 2.;
        b->speed = limit((int)round(push + fmin(push, loss)), 0, 1240);
        possession.destX = b->destX = b->x.s.i + (int)round(2048 * possession.rollX);
        possession.destY = b->destY = b->y.s.i + (int)round(2048 * possession.rollY);
    }
    b->deltaX.raw = (int32_t)round(possession.rollX * b->speed * 128);
    b->deltaY.raw = (int32_t)round(possession.rollY * b->speed * 128);
    if (b->speed) {
        b->fullDirection = (int)round(atan2(possession.rollX, -possession.rollY) * (128.0 / kPi)) & 255;
        b->direction = ((b->fullDirection + 16) & 255) / 32;
    }
}

void Realistic_GroundMotion(Sprite *b)
{
    if (touchTimer) touchTimer--;
    if (possession.player) {
        if (possession.player == _lastPlayerPlayed && outfielder(possession.player) && !touchInterrupted(b)) {
            if (possession.touchFrames) settleBall(b);
            else if (possession.roll) dribble(b);
        }
        return;
    }
    if (_inSubstitutesMenu || _topTeamData.playerHasBall || _bottomTeamData.playerHasBall) return;
    Contact hit = {0};
    TeamGeneralInfo *teams[] = {&_topTeamData, &_bottomTeamData};
    for (int i = 0; i < 2; i++) {
        TeamGeneralInfo *team = teams[i];
        if (!team->ballInPlay || team->resetControls) continue;
        for (int j = 1; j < 11; j++)
            tryContact(&hit, team, team->spritesTable[j], b);
    }
    if (hit.player) firstTouch(b, &hit);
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
    /* A stationary ball just behind the CPU can be inside its old stop
     * distance but beyond heel reach. Keep closing until it can turn. */
    int close = _ballSprite.speed || _ballSprite.deltaZ.raw ? nearBall(p) : p->ballDistance <= sq(3);
    team->currentAllowedDirection = possession.team == team || (!possession.player && close)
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
    if (!outfielder(p)) return;
    if (!possession.player || possession.team == team) {
        Attack_Position(team, p);
        return;
    }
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
        if (team != possession.team && !possession.firstTime && !runner(p)->recover && (cpu || dir >= 0))
            won = challenge(team, p);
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
        if ((!won && !_ballSprite.deltaZ.raw) || !nearBall(p) || runner(p)->recover) {
            if (!cpu && team->fireThisFrame && _lastTeamPlayed != team && team->plNotFarFromBall)
                return REAL_ORIGINAL;
            return REAL_MOVE;
        }
        if (!won && !cpu && s->passWindow && !s->firstShot && s->passReceiver == p)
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
        release(team->quickFire && !team->normalFire);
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
    possession.firstTime = 0;
    carry(team, p);
    return REAL_MOVE;
}

/* A full burst fades after about two seconds. Partial pressure costs
 * proportionally less. The CPU and the digital dash still request 0 or 1. */
static double runningPace(Runner *r, int base, int carrying, int moving, double boost)
{
    int settling = carrying && possession.age <= possession.settle;
    r->sprint = moving && !r->recover && !settling ? boost : 0;
    if (r->sprint) {
        int burst = (carrying ? 88 : 85) - limit((r->effort - 45) / 2, 0, 25);
        r->effort = fmin(100, r->effort + r->sprint);
        return base + (burst - base) * r->sprint;
    }
    r->effort = fmax(0, r->effort - (moving ? 1 : 3));
    return settling || r->recover ? 20 : base;
}

/* The player's speed already includes skill, injury and the possession
 * handicap. Steer that velocity directly. The returned compass bearing
 * is only used to pick an animation, never to integrate the next step. */
int Realistic_Run(TeamGeneralInfo *team, Sprite *p, int32_t *dx, int32_t *dy)
{
    const RealisticInput *in = &buttons[team->playerNumber == 2].last;
    Runner *r = runner(p);
    int carrying = possession.player == p;
    double x = in->x, y = in->y;
    if (team->currentAllowedDirection < 0) x = y = 0;
    double length = hypot(x, y);
    double travel = !length ? 0 : in->travel ? in->travel : 1;
    double boost = side(team)->dash ? 1 : in->trigger;
    double pace = runningPace(r, carrying ? 46 : 55, carrying, travel > 0, boost * travel);
    double target = p->speed * 128. * pace / 100 * travel;
    double tx = length ? x * target / length : 0, ty = length ? y * target / length : 0;
    double vx = p->deltaX.raw, vy = p->deltaY.raw;
    double speed = hypot(vx, vy);
    PlayerInfo *skill = GetPlayerPointerFromShirtNumber(p, team);
    int agility = carrying ? skill->ballControl : skill->speed;
    double grip = (0.85 + 0.035 * agility) * (1 - 0.15 * r->effort / 100);
    /* Brake on the planted leg before pushing off the other way. A
     * bounded change in velocity naturally opens the turn at speed. */
    if (vx * tx + vy * ty < -0.5 * speed * target) tx = ty = 0;
    double change = hypot(tx - vx, ty - vy);
    double accel = (!tx && !ty ? 17500 : target < speed * 0.9 ? 11500 : 6500) * grip;
    double step = change > accel ? accel / change : 1;
    *dx = (int32_t)round(vx + (tx - vx) * step);
    *dy = (int32_t)round(vy + (ty - vy) * step);

    /* Leave clampAxis room for both 50 Hz steps, including a tiny
     * component across a sprite sector. Stop only the outward component. */
    if ((*dx < 0 && p->x.s.i < 79) || (*dx > 0 && p->x.s.i > 592)) *dx = 0;
    if ((*dy < 0 && p->y.s.i < 127) || (*dy > 0 && p->y.s.i > 771)) *dy = 0;
    p->destX = p->x.s.i + (*dx > 0 ? 8 : *dx < 0 ? -8 : 0);
    p->destY = p->y.s.i + (*dy > 0 ? 8 : *dy < 0 ? -8 : 0);
    p->speed = (int)round(hypot(*dx, *dy) / 128);
    p->frameDelay = limit(15 - p->speed / 110, 6, 14);
    return *dx || *dy ? (int)round(atan2(*dx, -*dy) * (128.0 / kPi)) & 255 : -1;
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
    int sprint = controlled && !team->playerNumber &&
                 (closing ? press(team) : !carrying && p->ballDistance > sq(55));
    int pace = controlled ? 55 : p == team->passToPlayerPtr ? 58 : 35;
    if (!controlled && p != team->passToPlayerPtr) {
        enum AttackRole role = Attack_Destination(team, p, NULL, NULL);
        if (role) pace = role == ATK_DEPTH || role == ATK_OVERLAP || role == ATK_FOLLOW ? 55 : 44;
    }
    if (p == side(team)->cover) pace = 46;
    if (carrying) pace = 46;
    if (closing && !sprint) pace = 40;
    pace = runningPace(r, pace, carrying, *dx || *dy, sprint);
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
