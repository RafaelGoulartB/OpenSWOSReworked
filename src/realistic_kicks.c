/* Offline REALISTIC. Preview and release solve the same kick without changing
 * possession, the random stream or the ball's existing flight. */
#if defined(SWOS_SDL_BUILD) && !defined(SWOS_DET_PROBE)
#include "realistic_v2.h"
#include "platform_sdl.h"
#include <math.h>

extern TeamGeneralInfo _topTeamData;
extern Sprite _ballSprite;
extern PlatformInitOptions *g_arcadeOpts;
extern int16_t _kBallGroundConstant, _kBallAirConstant, _pitchBallSpeedFactor;
extern int32_t _kGravityConstant;

static const double degree = 3.141592653589793 / 180.;

/* Horizontal speed and 16.16 vertical impulse at a tap, then per extra
 * 25 Hz tick. The ball itself always travels at 50 Hz. */
static const struct {
    int speed, step, dz, rise;
} kicks[] = {
    [K_GROUND]    = {1050, 90,      0,    0},
    [K_DRIVEN]    = {1500, 90,      0,    0},
    [K_THROUGH]   = {1180, 85,      0,    0},
    [K_LOFT]      = {1220, 70,  90000, 3600},
    [K_CROSS]     = {1390, 75,  98000, 3700},
    [K_LOW_CROSS] = {1420, 85,      0,    0},
    [K_SHOT]      = {1630, 65,  57000, 3100},
    [K_PLACED]    = {1480, 52,  47000, 2300},
    [K_CHIP]      = { 975, 58,  94000, 1575},
    [K_POWER]     = {1900, 78,  61000, 2900},
    [K_LOW]       = {1600, 64,      0,    0}
};

static double clamp(double value, double lo, double hi)
{
    return fmin(hi, fmax(lo, value));
}

static double angle(RealLaunch aim, double x, double y)
{
    return atan2(aim.x * y - aim.y * x, aim.x * x + aim.y * y);
}

static void rotate(RealLaunch *aim, double radians)
{
    double c = cos(radians), s = sin(radians), x = aim->x;
    aim->x = x * c - aim->y * s;
    aim->y = x * s + aim->y * c;
}

/* UpdateBall moves speed/512 before each loss of speed. Invert the sum of
 * those steps, stopping at rest even if the pass falls short. */
static double arrival(RealLaunch ball, double distance)
{
    double ground = _kBallGroundConstant + _pitchBallSpeedFactor;
    double loss = ball.dz ? _kBallAirConstant : ground;
    /* The first step of a loft still starts on the grass. */
    double remaining = 512 * distance - ball.speed;
    if (remaining <= 0) return 512 * distance / ball.speed;
    double v = ball.speed - ground + 0.5 * loss;
    return 1 + (v - sqrt(fmax(0, v * v - 2 * loss * remaining))) / loss;
}

/* Aim through a runner into space, or meet him on the cross. A standing
 * forward can still break towards the opposing goal for a through ball. */
static void lead(TeamGeneralInfo *team, Sprite *q, RealKick kick, RealLaunch ball,
                 RealSkills skill, double *x, double *y)
{
    if (kick.kind == K_GROUND || kick.kind == K_DRIVEN) return;
    int depth = kick.kind == K_THROUGH || kick.kind == K_LOFT;
    int technique = depth ? (kick.kind == K_LOFT ? skill.longPass : skill.shortPass) : skill.crossing;
    double vx = q->deltaX.raw / 65536., vy = q->deltaY.raw / 65536.;
    double dx = *x, dy = *y;
    if (depth) {
        double space = 7 + kick.ticks;
        double pace = hypot(vx, vy);
        /* Blend towards the actual run as the receiver accelerates. */
        double stride = fmax(0.5, pace);
        dx += space * vx / stride;
        dy += space * (vy / stride + (team == &_topTeamData ? 1 : -1) * (1 - pace / stride));
    }
    /* A run away from the ball also increases its travel time. Extrapolate
     * no more than a second before a change of pace becomes likely. */
    double bx = _ballSprite.x.raw / 65536., by = _ballSprite.y.raw / 65536.;
    for (int i = 0; i < 3; i++) {
        double frames = fmin(50, arrival(ball, hypot(*x, *y))) * (0.79 + 0.03 * technique);
        *x = clamp(bx + dx + frames * vx, 83, 588) - bx;
        *y = clamp(by + dy + frames * vy, 131, 767) - by;
    }
}

static RealLaunch pass(TeamGeneralInfo *team, Sprite *p, RealKick kick, RealLaunch ball)
{
    int power = g_arcadeOpts ? g_arcadeOpts->pass_power : REAL_PASS_POWER_DEFAULT;
    ball.speed = (ball.speed * power + 50) / 100;
    int human = team->playerNumber != 0;
    double cone = (g_arcadeOpts ? g_arcadeOpts->pass_assist : REAL_PASS_DEFAULT) * degree;
    if (human ? cone <= 0 : !kick.target) return ball;

    RealSkills skill = Real_Skills(team, p);
    double best = cone, nearest = 0, turn = 0, distance = 0;
    for (int i = 0; i < 11; i++) {
        Sprite *q = team->spritesTable[i];
        if (!q || q == p || q->sentAway || q->playerState != PL_NORMAL) continue;
        if (!human && q != kick.target) continue;
        double x = (q->x.raw - _ballSprite.x.raw) / 65536.;
        double y = (q->y.raw - _ballSprite.y.raw) / 65536.;
        double range = hypot(x, y);
        if (!range || (human && ball.x * x + ball.y * y <= 0)) continue;
        double feet = angle(ball, x, y);
        lead(team, q, kick, ball, skill, &x, &y);
        if ((!x && !y) || (human && ball.x * x + ball.y * y <= 0)) continue;
        double ahead = angle(ball, x, y);
        /* The stick may point at the feet or the running lane. Even when
         * pointing at the feet, lead must never widen the selected cone. */
        double error = fmin(fabs(feet), fabs(ahead));
        if (human && (error > best || (error == best && ball.target && range >= nearest))) continue;
        best = error;
        nearest = range;
        ball.target = q;
        turn = human ? clamp(ahead, -cone, cone) : ahead;
        distance = hypot(x, y);
    }
    if (!ball.target) return ball;
    rotate(&ball, turn);
    if (ball.dz) {
        /* Gravity is subtracted before the first step. Drop a lofted pass
         * to the grass, or offer a cross at head height on the way down.
         * A badly under/overhit ball can still miss the receiver. */
        /* At very short range use the lowest arc that clears a header. */
        double frames = fmax(16, arrival(ball, distance));
        double height = kick.kind == K_CROSS ? 8 : 0;
        double dz = _kGravityConstant * (frames + 1) / 2 + height * 65536 / frames;
        ball.dz = (int)round(clamp(dz, ball.dz * 0.70, ball.dz * 1.25));
    }
    return ball;
}

/* Keep the player's choice of corner. Only a near miss can be pulled
 * inside the posts (the scoring window is ball X 303..367, Z <= 15). */
static void assistShot(TeamGeneralInfo *team, RealLaunch *ball)
{
    if (!team->playerNumber || realOptions.shotAssist <= 0) return;
    double x = _ballSprite.x.raw / 65536.;
    double dy = (team == &_topTeamData ? 769 : 129) - _ballSprite.y.raw / 65536.;
    if (dy * ball->y <= 0) return;
    double atGoal = x + dy * ball->x / ball->y;
    if (atGoal >= 307 && atGoal <= 363) return;
    double turn = angle(*ball, clamp(atGoal, 307, 363) - x, dy);
    if (fabs(turn) <= realOptions.shotAssist * degree) rotate(ball, turn);
}

static RealLaunch shot(TeamGeneralInfo *team, Sprite *p, RealKick kick, RealLaunch ball, double fx, double fy)
{
    RealSkills skill = Real_Skills(team, p);
    double pressure = 0;
    for (int i = 0; i < 11; i++) {
        Sprite *q = team->opponentsTeam->spritesTable[i];
        if (!q || q->sentAway || (q->playerState != PL_NORMAL && q->playerState != PL_TACKLING)) continue;
        double gap = hypot(q->x.raw - p->x.raw, q->y.raw - p->y.raw) / 65536.;
        pressure = fmax(pressure, 1 - gap / 24);
    }

    /* Screen Y increases downwards. Project the ball onto the player's
     * right side to tell which foot has to strike it. */
    double side = (fx * (_ballSprite.y.raw - p->y.raw) - fy * (_ballSprite.x.raw - p->x.raw)) / 65536.;
    double weak = clamp(((skill.leftFoot ? side : -side) - 0.5) / 3, 0, 1);
    double vx = p->deltaX.raw / 65536., vy = p->deltaY.raw / 65536.;
    double across = ball.x * vy - ball.y * vx;
    double turn = angle(ball, fx, fy) / degree;
    /* A sprite represents a whole 45 degree sector. Within it a planted,
     * unmarked player on his good foot keeps the exact analogue direction. */
    double twist = fmax(0, fabs(turn) - 22.5) / 157.5;
    double motion = fmax(0, hypot(vx, vy) - 0.35) + fabs(across);
    double error = (5 * twist + motion) * (1.2 - 0.09 * skill.balance)
                 + 4 * pressure * (1.2 - 0.10 * skill.composure) + 2 * weak;
    error *= 1.2 - 0.09 * skill.finish;
    if (kick.kind == K_PLACED) error *= 0.55;
    if (kick.kind == K_POWER) error *= 1 + 0.035 * kick.ticks;
    /* Under-rotate a turn or carry the run's lateral momentum. A straight
     * pressured strike pulls towards the kicking side, with no RNG. */
    double pull = twist ? turn : fabs(across) > 0.1 ? across : skill.leftFoot ? -1 : 1;
    /* Solve the physical error on the original stick vector so toggling
     * assistance never changes the penalty or exceeds its angular limit. */
    assistShot(team, &ball);
    if (error) rotate(&ball, copysign(fmin(error, 15) * degree, pull));
    ball.speed += 18 * skill.strength + 12 * skill.finish - (int)round(100 * weak);
    return ball;
}

RealLaunch Real_Ballistics(TeamGeneralInfo *team, Sprite *p, RealKick kick)
{
    if (kick.kind <= K_NONE || kick.kind > K_LOW) return (RealLaunch){0};
    static const int compass[] = {0, 1, 1, 1, 0, -1, -1, -1};
    int dir = p->direction & 7;
    double scale = dir & 1 ? sqrt(0.5) : 1;
    double fx = compass[dir] * scale, fy = compass[(dir + 6) & 7] * scale;
    double length = hypot(kick.x, kick.y);
    kick.ticks = (int)clamp(kick.ticks, 1, REAL_PASS_MAX_TICKS);
    int charge = kick.ticks - 1;
    RealLaunch ball = {
        .x = length ? kick.x / length : fx,
        .y = length ? kick.y / length : fy,
        .speed = kicks[kick.kind].speed + charge * kicks[kick.kind].step,
        .dz = kicks[kick.kind].dz + charge * kicks[kick.kind].rise
    };
    if (kick.kind < K_SHOT) return pass(team, p, kick, ball);
    return shot(team, p, kick, ball, fx, fy);
}
#endif
