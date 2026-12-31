/* Decisions for a settled CPU carrier. The engine owns the clock, the
 * first touch and the kick itself. All distances below are pitch units. */
#if defined(SWOS_SDL_BUILD) && !defined(SWOS_DET_PROBE)
#include "realistic_v2.h"
#include "realistic_attack.h"
#include <math.h>
#include <stdlib.h>

extern TeamGeneralInfo _topTeamData;
extern Sprite _ballSprite;
extern uint8_t _gameTime[4];
extern uint16_t _team1TotalGoals, _team2TotalGoals;

static int clamp(int n, int lo, int hi) { return n < lo ? lo : n > hi ? hi : n; }
static int active(const Sprite *p) { return p && !p->sentAway && p->playerState == PL_NORMAL; }

int Real_Style(TeamGeneralInfo *team)
{
    int style = Real_Plan(team)->style;
    if (style >= STYLE_POSSESSION && style <= STYLE_WIDE) return style;
    /* Resolve AUTO from the manager's formation, including a change made
     * at the bench. Never replace a custom tactic with a preset. */
    switch (team->tactics) {
    case TACTIC_5_4_1: case TACTIC_DEFEND: return STYLE_LOW;
    case TACTIC_5_3_2: case TACTIC_SWEEP:  return STYLE_COUNTER;
    case TACTIC_4_2_4: case TACTIC_5_2_3:  return STYLE_DIRECT;
    case TACTIC_3_4_3: case TACTIC_ATTACK: return STYLE_PRESS;
    case TACTIC_4_3_3:                    return STYLE_WIDE;
    default:                              return STYLE_POSSESSION;
    }
}

typedef struct {
    TeamGeneralInfo *team;
    RealPlan *plan;
    RealSkills skill;
    int x, y, forward, style, urgency, pressed;
} View;

/* Use the attacking coordinate for depth, actual world vectors for kicks. */
static int depth(const View *v, int y) { return 449 + v->forward * (y - 449); }

static int urgency(TeamGeneralInfo *team)
{
    int minute = 100 * _gameTime[1] + 10 * _gameTime[2] + _gameTime[3];
    int margin = _team1TotalGoals - _team2TotalGoals;
    if (team->teamNumber == 2) margin = -margin;
    if (!margin || minute < 70) return 0;
    return (margin < 0 ? 1 : -1) * (minute >= 85 ? 2 : 1);
}

static int32_t offsideLine(const View *v)
{
    if (!realOptions.offside) return INT32_MAX;
    int32_t last = INT32_MIN, second = INT32_MIN;
    for (int i = 0; i <= 10; i++) {
        Sprite *q = v->team->opponentsTeam->spritesTable[i];
        if (!q || q->sentAway) continue; /* a grounded defender still counts */
        int32_t y = v->forward * q->y.raw;
        if (y >= last) {
            second = last;
            last = y;
        } else if (y > second) second = y;
    }
    if (second == INT32_MIN) return INT32_MAX;
    int32_t line = v->forward * 449 * 65536;
    if (line < second) line = second;
    return line > v->forward * _ballSprite.y.raw ? line : v->forward * _ballSprite.y.raw;
}

static RealKick kick(enum RealKind kind, double dx, double dy, int ticks, Sprite *target)
{
    double d = hypot(dx, dy);
    return (RealKick){kind, dx / d, dy / d, clamp(ticks, 1, REAL_PASS_MAX_TICKS), target};
}

/* The containing marker normally holds about 21 units off. A defender
 * sprinting in from the same spot will reach the ball much sooner. */
static double pressure(const View *v)
{
    double nearest = 40;
    for (int i = 0; i <= 10; i++) {
        Sprite *q = v->team->opponentsTeam->spritesTable[i];
        if (!active(q)) continue;
        double x = q->x.s.i - v->x, y = q->y.s.i - v->y;
        nearest = fmin(nearest, hypot(x, y));
        nearest = fmin(nearest, hypot(x + 5 * q->deltaX.raw / 65536., y + 5 * q->deltaY.raw / 65536.));
    }
    return nearest;
}

/* A defender behind the ball cannot intercept a pass away from him.
 * Look a few physics frames ahead for moving screens. Keep the margin at
 * the receiving foot separate so a loft can clear a block in midfield. */
typedef struct { double lane, end, takeoff; } Space;
static Space space(const View *v, double dx, double dy, int shot)
{
    double len = hypot(dx, dy);
    Space s = {40, 40, 40};
    for (int i = shot; i <= 10; i++) {
        Sprite *q = v->team->opponentsTeam->spritesTable[i];
        if (!active(q)) continue;
        double x = q->x.s.i - v->x, y = q->y.s.i - v->y;
        double along = (x * dx + y * dy) / len;
        if (along < 0) continue;
        double frames = fmin(8, fmin(along, len) / 3);
        x += frames * q->deltaX.raw / 65536.;
        y += frames * q->deltaY.raw / 65536.;
        double t = fmin(1, fmax(0, (x * dx + y * dy) / (len * len)));
        double gap = hypot(x - t * dx, y - t * dy);
        s.end = fmin(s.end, hypot(x - dx, y - dy));
        s.lane = fmin(s.lane, gap);
        if (t * len < 24) s.takeoff = fmin(s.takeoff, gap);
    }
    return s;
}

/* Prefer forward strides but check both shoulders and the touchlines.
 * Inertia breaks close ties so the carrier can finish a turn. */
static int carry(const View *v, Sprite *p, int *open)
{
    static const int xs[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    static const int ys[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
    int dir = -1;
    double best = -1e6;
    int wide = v->style == STYLE_WIDE && abs(v->x - 336) > 90 && depth(v, v->y) < 640;
    *open = 0;
    for (int i = 0; i < 8; i++) {
        int step = i & 1 ? 16 : 23, dx = xs[i] * step, dy = ys[i] * step;
        int x = v->x + dx, y = v->y + dy;
        if (x < 89 || x > 582 || y < 137 || y > 761) continue;
        Space s = space(v, dx, dy, 0);
        double score = v->forward * dy + (wide ? 0.1 : 0.55) * (abs(v->x - 336) - abs(x - 336)) +
                       0.65 * s.end + 0.35 * s.lane + (p->direction == i ? 4 : 0);
        if (s.lane < 10) score -= 38;
        if (score > best) {
            best = score;
            dir = i;
            *open = v->forward * dy > 0 && s.end > 21 && s.lane > 15;
        }
    }
    return dir;
}

typedef struct { RealKick kick; double score; } Option;

static void pass(const View *v, Sprite *q, Option *best)
{
    int dx = q->x.s.i - v->x, dy = q->y.s.i - v->y;
    int gain = v->forward * dy, y = depth(v, q->y.s.i), wing = abs(q->x.s.i - 336);
    int direct = v->style == STYLE_DIRECT;
    int cross = depth(v, v->y) > 615 && abs(v->x - 336) > 115 && wing < 90 && y > 650;
    double d = hypot(dx, dy);
    if (d < 23 || d > 145 + 14 * v->skill.vision + 38 * direct + 80 * cross + 25 * v->skill.specialist) return;
    Space s = space(v, dx, dy, 0);
    if (s.end < 11 || s.takeoff < 8) return;

    enum AttackRole role = Attack_Destination(v->team, q, NULL, NULL);
    int run = role == ATK_DEPTH || role == ATK_OVERLAP || role == ATK_FOLLOW ||
              v->plan->order[q->playerOrdinal - 1] == ORDER_RUN || v->forward * q->deltaY.raw > 30000;
    int blocked = s.lane < 10 + d / 36;
    int quality = cross ? v->skill.crossing : d > 110 ? v->skill.longPass : v->skill.shortPass;
    RealSkills receiver = Real_Skills(v->team, q);
    enum RealKind kind;
    if (cross) {
        kind = blocked || d > 170 || (receiver.targetMan && gain > 0) ? K_CROSS : K_LOW_CROSS;
    } else if (blocked || (direct && d > 135 && gain > 60)) {
        if (d < 110 || gain < 35 || s.end < 20 || (!direct && quality < 4)) return;
        kind = K_LOFT;
    } else if (run && gain > 24 && y < 716 && s.end > 18 && v->skill.vision >= 3) {
        kind = K_THROUGH;
    } else kind = d > 108 ? K_DRIVEN : K_GROUND;

    /* A safe outlet can beat a better-positioned but tightly marked man.
     * Reward reaching the box and breaking lines, without paying for
     * yards on a speculative ball down the touchline. */
    double score = 31 + 0.60 * s.end + 0.42 * s.lane + receiver.control +
                   (0.16 + 0.04 * v->urgency) * clamp(gain, -80, 120) -
                   fabs(d - 72) * (0.22 - 0.02 * quality);
    if (y > 645 && wing < 90) score += 15;
    if (gain < -25) score += v->pressed ? 8 : -12;
    if (y < 235 && wing < 68 && gain < 0) score -= 20;
    if (kind == K_THROUGH) score += 5 + v->skill.vision + 2 * (v->plan->runs - 2) + 4 * v->skill.playmaker;
    if (kind == K_LOFT) score += (receiver.targetMan ? 8 : -6) + 5 * v->skill.specialist + receiver.jump - 4;
    if (cross) score += 10 + quality;
    if (s.end > 21) score += receiver.positioning - 4 + 4 * receiver.playmaker;
    switch (v->style) {
    case STYLE_POSSESSION: score += d < 104 ? 14 : -18; break;
    case STYLE_COUNTER:    score += gain > 48 && run ? 21 : gain > 50 ? 8 : 0; break;
    case STYLE_DIRECT:     score += gain > 80 ? 23 + 0.06 * d : -5; break;
    case STYLE_PRESS:      score += gain > 15 && d < 105 ? 12 : 0; break;
    case STYLE_LOW:        score += depth(v, v->y) < 340 && gain > 70 ? 15 : 0; break;
    case STYLE_WIDE:       score += cross ? 19 : wing > 145 ? 14 : 0; break;
    }
    if (score <= best->score) return;
    /* Enough pace to reach the intended foot with some speed to spare
     * after ground friction, without firing a short pass at full power. */
    int ticks = (int)round((sqrt(650. * 650 + 16000 * d) - 1050) / 90) + 1;
    if (kind == K_DRIVEN || kind == K_LOW_CROSS) ticks -= 2;
    *best = (Option){kick(kind, dx, dy, ticks, q), score};
}

static void finish(const View *v, Option *best)
{
    int toLine = 769 - depth(v, v->y), offset = abs(v->x - 336);
    double range = hypot(toLine, offset);
    if (toLine <= 0 || offset > 32 + toLine || range > 72 + 6 * v->skill.finish + 8 * v->urgency) return;
    Sprite *keeper = v->team->opponentsTeam->spritesTable[0];
    int keeperY = active(keeper) ? 769 - depth(v, keeper->y.s.i) : 0;
    for (int side = -1; side <= 1; side += 2) {
        int dx = 335 + 21 * side - v->x, dy = toLine * v->forward;
        Space s = space(v, dx, dy, 1);
        if (s.lane < 8) continue;
        int gap = active(keeper) ? (int)fabs(v->x + dx * (1. - (double)keeperY / toLine) - keeper->x.s.i) : 40;
        /* Avoid low-percentage attempts into a packed box or a set
         * keeper from range. Leave an open tap-in immediately available. */
        if (range > 64 && gap < 14 && v->urgency < 1) continue;
        if (range > 76 && (s.lane < 16 || offset > toLine * 0.65) && v->urgency < 1) continue;
        double score = 111 - 0.64 * range - 0.34 * offset + 2 * v->skill.finish +
                       0.4 * clamp(gap, 0, 36) + 0.3 * s.lane + 6 * v->urgency;
        if (score <= best->score) continue;
        enum RealKind kind = K_SHOT;
        if (keeperY > 28 && toLine > keeperY + 17 && range > 55 && gap < 32 && v->skill.composure >= 4) kind = K_CHIP;
        else if (range > 82) kind = K_POWER;
        else if (range < 49 && (v->pressed || keeperY > 13)) kind = K_LOW;
        else if (v->skill.finish >= 4 && !v->pressed) kind = K_PLACED;
        /* A chip must be descending at the line. Limit the rise of power
         * shots near the peak of the arc to the height of the crossbar. */
        int ticks = kind == K_CHIP ? ((int)hypot(dx, dy) - 50) / 7 : clamp(4 + (int)range / 12, 4, 9);
        *best = (Option){kick(kind, dx, dy, ticks, NULL), score};
    }
}

RealKick Real_Decide(TeamGeneralInfo *team, Sprite *p, int age, int *direction)
{
    View v = {team, Real_Plan(team), Real_Skills(team, p), _ballSprite.x.s.i, _ballSprite.y.s.i,
              team == &_topTeamData ? 1 : -1, Real_Style(team), urgency(team), 0};
    double nearest = pressure(&v);
    v.pressed = nearest < 20 - 0.5 * v.skill.composure;
    *direction = -1;
    /* Team ticks at 25 Hz. Receive and look up, then move while waiting
     * for a better option. A close challenge cuts either wait short. */
    int pace = v.plan->tempo - 2 + v.urgency;
    int look = 12 - 2 * pace - v.skill.decisions / 2;
    if (v.style == STYLE_POSSESSION || v.style == STYLE_LOW) look += 3;
    if (v.style == STYLE_COUNTER || v.style == STYLE_PRESS) look -= 3;
    if (!v.pressed && age < clamp(look, 5, 20)) return (RealKick){0};

    int open;
    int dir = carry(&v, p, &open);
    Option best = {0};
    int32_t line = offsideLine(&v);
    for (int i = 1; i <= 10; i++) {
        Sprite *q = team->spritesTable[i];
        if (!active(q) || q == p || v.forward * q->y.raw > line) continue;
        pass(&v, q, &best);
    }
    finish(&v, &best);
    /* Let the support triangle develop. A free player can survey the
     * field, while pressure, a break or a clear chance shortens the wait. */
    int wait = look + 31 - 5 * pace + (7 - v.skill.decisions);
    if (v.style == STYLE_POSSESSION) wait += 12;
    if (v.style == STYLE_LOW) wait += 5;
    if (v.style == STYLE_DIRECT || v.style == STYLE_COUNTER) wait -= 6;
    if (open) wait += v.skill.dribble + 2 * (v.plan->freedom - 2);
    /* An opponent screening at arm's length is different from a tackle.
     * Keep the ball on the open side while support arrives in midfield. */
    int midfield = depth(&v, v.y) >= 245 && depth(&v, v.y) < 625;
    if (midfield && !v.pressed) wait += 6;
    if (v.pressed) {
        wait = nearest < 13 ? 5 : 12;
        if (midfield && nearest >= 13 && best.kick.kind < K_SHOT &&
            best.kick.y * v.forward >= 0 && age < 13 - pace) {
            *direction = open ? dir : -1;
            return (RealKick){0};
        }
    }
    if (!v.pressed && best.kick.kind < K_SHOT && best.kick.kind != K_CROSS &&
        best.kick.kind != K_LOW_CROSS && age < wait - 9) {
        *direction = open || age > look + 7 ? dir : -1;
        return (RealKick){0};
    }
    if (best.kick.kind >= K_SHOT) {
        if (!v.pressed && age < 12 && depth(&v, v.y) < 725) return (RealKick){0};
        wait = clamp(wait / 2, 3, 15);
    }
    double threshold = 68 + clamp(wait - age, -33, 30) * 1.4;
    if (v.pressed) threshold -= 22;
    if (best.kick.kind && best.score >= threshold) return best.kick;
    if (nearest < 13 && depth(&v, v.y) < 245 && age >= 5)
        return kick(K_LOFT, v.x < 336 ? -0.45 : 0.45, v.forward, 14, NULL);
    *direction = dir;
    return (RealKick){0};
}
#endif
