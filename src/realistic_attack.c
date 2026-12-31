/* One attacking unit. Decide together at 25 Hz, then let UpdatePlayers
 * steer each idle player with the usual acceleration and pitch physics. */
#if defined(SWOS_SDL_BUILD) && !defined(SWOS_DET_PROBE)
#include "realistic_attack.h"
#include "realistic_v2.h"
#include "ball_physics.h"
#include "player_positioning.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

extern TeamGeneralInfo _topTeamData, *_lastTeamPlayed;
extern Sprite _ballSprite, *_lastPlayerPlayed;
extern int16_t _inSubstitutesMenu;
extern uint16_t _normalReplayRunning;

/* Work towards increasing Y, irrespective of team number or half. */
typedef struct { int x, y; } Point;
typedef struct {
    enum AttackRole role;
    Point to;
    int ticks, blocked;
} Run;

static struct {
    TeamGeneralInfo *team;
    Sprite *carrier, *passer;
    Point ball, anchor[11];
    Run run[11];
    int positions[11], review, depthRest, widest, inBox, transition;
    int pendingLB, combination, request;
    int messageTicks, called;
    const char *message;
} attack;
static int drill;
/* A standing tackle releases the old carrier before registering the new
 * one. Remember the last side through that gap and short loose balls. */
static TeamGeneralInfo *lastSide;
static int looseTicks;

static int pitchY(int y) { return attack.team == &_topTeamData ? y : 898 - y; }
static Point here(const Sprite *p) { return (Point){p->x.s.i, pitchY(p->y.s.i)}; }
static int clamp(int n, int lo, int hi) { return n < lo ? lo : n > hi ? hi : n; }
static Point inside(Point p)
{
    p.x = clamp(p.x, drill ? DRILL_LEFT + 9 : 91, drill ? DRILL_RIGHT - 9 : 580);
    p.y = clamp(p.y, drill ? DRILL_TOP + 9 : 139, drill ? DRILL_BOTTOM - 9 : 759);
    return p;
}
static double gap(Point a, Point b) { return hypot(a.x - b.x, a.y - b.y); }
static int active(const Sprite *p) { return p && !p->sentAway && p->playerState == PL_NORMAL; }
static Sprite *mate(int i) { return attack.team->spritesTable[i]; }
static int eligible(int i)
{
    Sprite *p = mate(i);
    return active(p) && p != attack.carrier && p != attack.team->controlledPlayer &&
           p != attack.team->passToPlayerPtr;
}
static int wing(int pos) { return pos == POS_LEFT_WING || pos == POS_RIGHT_WING; }
static int fullback(int pos) { return pos == POS_LEFT_BACK || pos == POS_RIGHT_BACK; }

void Attack_Reset(void) { memset(&attack, 0, sizeof attack); }
void Attack_Drill(int on)
{
    drill = on;
    lastSide = NULL;
}

int Attack_InDrill(void) { return drill; }
static int orderFor(int i) { return drill ? ORDER_AUTO : Real_Plan(attack.team)->order[i]; }

/* The original lookup uses the team address to mirror the pitch. Keep
 * that identity, selecting the other table only for this single read. */
static Point formation(TeamGeneralInfo *team, int ordinal, int shape)
{
    Sprite slot = {.playerOrdinal = ordinal};
    int saved = team->tactics;
    if (shape >= 1 && shape <= 12) team->tactics = shape - 1;
    SetPlayerWithNoBallDestination(&slot, team, _ballSprite.x.s.i, _ballSprite.y.s.i);
    team->tactics = saved;
    return (Point){slot.destX, slot.destY};
}

void Attack_CancelInput(void)
{
    attack.pendingLB = attack.combination = attack.request = 0;
    attack.called = attack.messageTicks = 0;
}

void Attack_Touch(TeamGeneralInfo *team, Sprite *p)
{
    if (team != attack.team) Attack_Reset();
    if (lastSide && lastSide != team) attack.transition = 38;
    lastSide = team;
    looseTicks = 0;
    attack.team = team;
    attack.carrier = p;
    attack.passer = NULL;
    attack.pendingLB = attack.combination = attack.request = 0;
    attack.review = 0;
    attack.widest = abs(p->x.s.i - 336);
    /* On a completed pass keep the run of the passer and any off-ball
     * sprint. Rebuild the triangle around the new carrier. */
    for (int i = 1; i <= 10; i++) {
        enum AttackRole role = attack.run[i].role;
        if (mate(i) == p || (i != attack.called && role != ATK_FOLLOW && role != ATK_DEPTH && role != ATK_OVERLAP))
            attack.run[i] = (Run){0};
    }
    if (attack.called && mate(attack.called) == p) Attack_CancelInput();
}

/* A tap is resolved on LB release. A chord can therefore start with
 * either button and stay charged indefinitely without also calling a run. */
void Attack_Input(int held, int pressed, int passing, int shot)
{
    if (shot) {
        Attack_CancelInput();
        return;
    }
    if (attack.combination || !attack.carrier) return;
    if (pressed & REAL_LB) attack.pendingLB = 1;
    if (attack.pendingLB && passing) {
        attack.combination = 1;
        attack.pendingLB = attack.request = 0;
    }
    if (attack.pendingLB && !(held & REAL_LB)) {
        attack.request = ATK_DEPTH;
        attack.pendingLB = 0;
    } else if ((pressed & REAL_RB) && !attack.pendingLB && !attack.combination) {
        attack.request = ATK_SHORT;
    }
}

static void feedback(int index, const char *message)
{
    attack.called = index;
    attack.message = index ? message : "SEM OPCAO";
    attack.messageTicks = 32;
}

const char *Attack_Feedback(Sprite **target)
{
    *target = NULL;
    if (!Realistic_Live() || _normalReplayRunning || !attack.team || !attack.team->playerNumber) return NULL;
    if (attack.combination || attack.pendingLB) {
        *target = attack.carrier;
        return attack.combination ? "TABELA" : "SOLTE OU PASSE";
    }
    if (!attack.messageTicks) return NULL;
    if (attack.called) *target = mate(attack.called);
    return attack.message;
}

/* Distance to the finite pass segment. Include the receiving foot, but
 * don't let a defender behind the ball veto a back pass away from him. */
static double clearance(Point from, Point to)
{
    double dx = to.x - from.x, dy = to.y - from.y, len2 = dx * dx + dy * dy;
    double best = 40 * 40;
    for (int i = 0; i <= 10; i++) {
        Sprite *p = attack.team->opponentsTeam->spritesTable[i];
        if (!active(p)) continue;
        Point q = here(p);
        double x = q.x - from.x, y = q.y - from.y;
        double t = len2 ? (x * dx + y * dy) / len2 : 1;
        if (t < 0) continue;
        if (t > 1) t = 1;
        x -= t * dx;
        y -= t * dy;
        best = fmin(best, x * x + y * y);
    }
    return sqrt(best);
}

static int distinct(Point a, Point b)
{
    Point o = attack.ball;
    double dot = (a.x - o.x) * (b.x - o.x) + (a.y - o.y) * (b.y - o.y);
    return dot < 0.82 * gap(o, a) * gap(o, b);
}

static int room(int index, Point to, int triangle)
{
    if (gap(attack.ball, to) < 30) return 0;
    for (int j = 1; j <= 10; j++) {
        if (j == index || !active(mate(j))) continue;
        Run r = attack.run[j];
        if (r.role) {
            if (gap(to, r.to) < 33) return 0;
            if (triangle && (r.role == ATK_SHORT || r.role == ATK_RETURN || r.role == ATK_FOLLOW) &&
                !distinct(to, r.to)) return 0;
        } else if (gap(to, here(mate(j))) < 21) return 0;
    }
    return 1;
}

static int assigned(enum AttackRole role)
{
    for (int i = 1; i <= 10; i++)
        if (attack.run[i].role == role) return i;
    return 0;
}

/* Search diagonals on both sides of the shadow. The current position
 * competes too: a clean, well-spaced option needn't keep shuffling. */
static int support(int back, int call)
{
    static const int offsets[][2] = {{55, 34}, {40, 55}, {66, 8}, {22, 66}, {72, 50}, {52, -26}};
    double best = 1e6;
    int pick = 0;
    Point dest = {0}, ball = attack.ball;
    for (int i = 1; i <= 10; i++) {
        if (!eligible(i) || attack.run[i].role) continue;
        int order = orderFor(i);
        if (!call && order != ORDER_AUTO && order != ORDER_SUPPORT) continue;
        int pos = attack.positions[i];
        Point p = here(mate(i)), home = attack.anchor[i];
        double d = gap(p, ball);
        if (d > (call ? 235 : 178) || (call && d < 47)) continue;
        if (back && !drill && (pos == POS_ATTACKER || wing(pos) || p.y > ball.y + 32)) continue;
        if (!back && !call && !drill && pos == POS_DEFENDER && p.y < ball.y - 55) continue;
        int count = sizeof offsets / sizeof *offsets;
        for (int k = -1; k < 2 * count; k++) {
            Point to = p;
            if (k >= 0) {
                int scale = call ? 62 : 100;
                to.x = ball.x + (k % 2 ? 1 : -1) * offsets[k / 2][0] * scale / 100;
                to.y = ball.y + (back ? -1 : 1) * offsets[k / 2][1] * scale / 100;
                to = inside(to);
            }
            double range = gap(to, ball), travel = gap(p, to);
            if (range < (call ? 32 : 44) || range > (call ? 51 : 96) ||
                (call && range > d - 12) || (back && to.y > ball.y - 23) ||
                (!back && !call && to.y < ball.y - 30) || (!call && travel > 115)) continue;
            if (!room(i, to, 1)) continue;
            double lane = clearance(ball, to);
            if (lane < 11 || clearance(to, to) < 16) continue;
            double score = travel + 0.24 * gap(home, to) + 0.45 * fabs(range - (call ? 40 : 64)) -
                           0.7 * fmin(lane, 25);
            if (!drill && (back ? pos == POS_DEFENDER : pos == POS_MIDFIELDER)) score -= 22;
            if (!call && order == ORDER_SUPPORT) score -= 40;
            if (!back && !call && to.y < ball.y + 15) score += 16;
            if (score < best) {
                best = score;
                pick = i;
                dest = to;
            }
        }
    }
    if (pick) attack.run[pick] = (Run){back ? ATK_RETURN : ATK_SHORT, dest, call ? 53 : 38};
    return pick;
}

/* A single depth lane, shared by an overlap and a forward's run.
 * A marker stepping towards the ball leaves the channel behind him. */
static int depth(int call, int overlap)
{
    Point ball = attack.ball, dest = {0};
    int flank = ball.x < 336 ? -1 : 1;
    int pressed = clearance(ball, ball) < 22;
    double best = 1e6;
    int pick = 0;
    for (int i = 1; i <= 10; i++) {
        int pos = attack.positions[i];
        enum AttackRole role = attack.run[i].role;
        /* When the marker jumps, let the winger peel off his short
         * support. A midfielder can fill that slot on this same turn. */
        int canLeave = (overlap && role == ATK_RETURN) ||
                       (role == ATK_SHORT && wing(pos) && pressed && i != attack.called);
        if (!eligible(i) || (role && !canLeave)) continue;
        int order = orderFor(i);
        if (!call && order != ORDER_AUTO && order != ORDER_RUN) continue;
        Point p = here(mate(i));
        if (overlap && (!fullback(pos) || flank * (p.x - 336) < 75 || p.y > ball.y + 10)) continue;
        if (gap(p, ball) > 207 || (!overlap && p.y < ball.y - (call ? 65 : 15))) continue;
        if (!drill && !call && !overlap && pos != POS_ATTACKER && !wing(pos) && order != ORDER_RUN) continue;
        if (!drill && pos == POS_DEFENDER && order != ORDER_RUN) continue;
        for (int k = -1; k <= 1; k++) {
            Point to = {p.x + 36 * k, p.y + (call ? 84 : 62)};
            if (overlap) to = (Point){336 + flank * (211 + 18 * k), ball.y + 55};
            to = inside(to);
            double travel = gap(p, to);
            if (to.y < p.y + 29 || to.y < ball.y + 25 || travel > 155 || !room(i, to, 0)) continue;
            double space = clearance(p, to);
            if (space < 10 || clearance(to, to) < 19) continue;
            double lane = clearance(ball, to);
            if (!call && lane < 9 && !overlap) continue;
            double score = gap(p, ball) + gap(attack.anchor[i], to) * 0.24 + travel * 0.35 -
                           space * 0.45 - lane * 0.55;
            if (wing(pos) && flank * (p.x - 336) > 85) score -= 36;
            if (!call && order == ORDER_RUN) score -= 40;
            if (score < best) {
                best = score;
                pick = i;
                dest = to;
            }
        }
    }
    if (pick) {
        int previous = assigned(ATK_DEPTH);
        if (previous) attack.run[previous] = (Run){0};
        attack.run[pick] = (Run){overlap ? ATK_OVERLAP : ATK_DEPTH, dest, overlap ? 84 : 54};
        attack.depthRest = drill ? 78 : 78 - 21 * (Real_Plan(attack.team)->runs - 2);
    }
    return pick;
}

/* Staggered arrivals, or one outlet on the weak side. Reserve each
 * destination before selecting the next player. */
static void occupy(enum AttackRole role, Point to)
{
    if (assigned(role)) return;
    int pick = 0;
    double best = 1e6;
    for (int i = 1; i <= 10; i++) {
        if (!eligible(i) || attack.run[i].role || !room(i, to, 0)) continue;
        int order = orderFor(i);
        if (order != ORDER_AUTO && order != (role == ATK_WIDTH ? ORDER_WIDE : ORDER_RUN)) continue;
        int pos = attack.positions[i];
        Point p = here(mate(i));
        if (pos == POS_DEFENDER || (fullback(pos) && role != ATK_WIDTH)) continue;
        if (role == ATK_WIDTH && (p.x - 336) * (to.x - 336) < 0) continue;
        double score = gap(p, to) + 0.35 * gap(attack.anchor[i], to);
        if (score > 230) continue;
        int suited = role == ATK_WIDTH ? wing(pos) : role == ATK_EDGE ? pos == POS_MIDFIELDER : pos == POS_ATTACKER;
        if (suited || order != ORDER_AUTO) score -= 40;
        if (score < best) {
            pick = i;
            best = score;
        }
    }
    if (pick) attack.run[pick] = (Run){role, to, 48};
}

void Attack_Pass(TeamGeneralInfo *team, Sprite *passer)
{
    if (attack.team != team || attack.carrier != passer) return;
    attack.carrier = NULL;
    attack.passer = passer;
    int combo = attack.combination, index = passer->playerOrdinal - 1;
    attack.combination = attack.pendingLB = attack.request = 0;
    Point p = here(passer);
    Sprite *receiver = team->passingToPlayer ? team->passToPlayerPtr : NULL;
    /* Retire the last wall pass. The named receiver already has his
     * own engine path; don't keep reserving his old support position. */
    int previous = assigned(ATK_FOLLOW);
    if (previous) attack.run[previous] = (Run){0};
    if (receiver) attack.run[receiver->playerOrdinal - 1] = (Run){0};
    if (!combo && (orderFor(index) == ORDER_HOLD || orderFor(index) == ORDER_MARK)) return;
    Point from = receiver ? here(receiver) : p;
    if (!receiver) {
        /* On a manual pass use the ball's outgoing line as a reference
         * for the return angle, without nominating a receiver. */
        double dx = _ballSprite.destX - _ballSprite.x.s.i;
        double dy = pitchY(_ballSprite.destY) - pitchY(_ballSprite.y.s.i);
        double scale = 80 / fmax(1, hypot(dx, dy));
        from.x += (int)(dx * scale);
        from.y += (int)(dy * scale);
    }
    int forward = combo || (from.y < p.y + 30 && attack.positions[index] != POS_DEFENDER);
    int side = from.x < p.x ? 1 : -1;
    for (int k = 0; k < 4; k++) {
        int step = (k & 1 ? -side : side);
        Point to = {p.x + step * (k < 2 ? 29 : 42), p.y + (k < 2 && forward ? 75 : 27)};
        if (!forward) to.x = p.x + (from.x - p.x) / 3 + step * 19;
        to = inside(to);
        if (gap(to, p) < 24 || gap(to, from) < 31 || !room(index, to, 0) ||
            clearance(to, to) < 14 || clearance(p, to) < 9 || (receiver && clearance(from, to) < 9)) continue;
        attack.run[index] = (Run){ATK_FOLLOW, to, 60};
        if (combo) feedback(index, "TABELA");
        return;
    }
    if (combo) feedback(0, NULL);
}

void Attack_Prepare(TeamGeneralInfo *team, Sprite *owner, int charging)
{
    if (team == lastSide && (!team->ballInPlay || (!owner && ++looseTicks > 50))) lastSide = NULL;
    if (attack.team != team) return;
    if (_inSubstitutesMenu || team->resetControls) {
        Attack_CancelInput();
        return;
    }
    if (!team->ballInPlay || (owner && owner != attack.carrier) ||
        (!owner && (!attack.passer || _lastTeamPlayed != team || _lastPlayerPlayed != attack.passer ||
                    !team->passInProgress || !_ballSprite.speed || _ballSprite.deltaZ.raw))) {
        Attack_Reset();
        return;
    }
    if (attack.messageTicks && !--attack.messageTicks) attack.called = 0;
    if (attack.transition) attack.transition--;
    if (!owner) return; /* Preserve runs while the pass is travelling. */
    attack.ball = here(&_ballSprite);
    Point b = attack.ball;
    int wide = abs(b.x - 336);
    if (wide > attack.widest) attack.widest = wide;
    if (attack.depthRest) attack.depthRest--;
    int box = !drill && b.y > (attack.inBox ? 608 : 623) && wide >= (attack.inBox ? 110 : 124);
    if (box != attack.inBox) attack.review = 0;
    for (int i = 1; i <= 10; i++) {
        Run *r = &attack.run[i];
        if (!r->role) continue;
        int hold = charging && (r->role == ATK_SHORT || r->role == ATK_RETURN);
        if (!eligible(i) || (!hold && --r->ticks <= 0) ||
            (box != attack.inBox && i != attack.called && r->role != ATK_FOLLOW)) {
            *r = (Run){0};
            if (i == attack.called) attack.called = attack.messageTicks = 0;
            attack.review = 0;
        }
    }
    attack.inBox = box;
    if (!attack.request && attack.review > 0) {
        attack.review--;
        return;
    }
    /* Recheck the screen every 0.24 s. A new command, a new carrier
     * or an expiring run always gets the very next team decision. */
    attack.review = 5;
    RealPlan *plan = Real_Plan(team);
    for (int i = 1; i <= 10; i++) {
        Point home = formation(team, i + 1, drill ? 0 : plan->attackShape);
        attack.anchor[i] = (Point){home.x, pitchY(home.y)};
        attack.positions[i] = GetPlayerPointerFromShirtNumber(mate(i), team)->position;
        Run *r = &attack.run[i];
        if (r->role == ATK_SHORT || r->role == ATK_RETURN) {
            if (clearance(b, r->to) < 9 || gap(b, r->to) < 30 || gap(b, r->to) > 115) {
                if (++r->blocked >= 2) {
                    *r = (Run){0};
                    if (i == attack.called) attack.called = attack.messageTicks = 0;
                }
            } else r->blocked = 0;
        }
    }
    if (attack.request) {
        int run = attack.request == ATK_DEPTH;
        attack.request = 0;
        /* Give the call first choice, then keep every compatible run.
         * If nobody can respond the existing shape stays intact. */
        Run prior[11];
        memcpy(prior, attack.run, sizeof prior);
        for (int i = 1; i <= 10; i++)
            if (prior[i].role != ATK_FOLLOW) attack.run[i] = (Run){0};
        int pick = run ? depth(1, 0) : support(0, 1);
        for (int i = 1; i <= 10; i++) {
            enum AttackRole role = prior[i].role;
            if (!role || i == pick) continue;
            if (pick && (run ? role == ATK_DEPTH || role == ATK_OVERLAP : role == ATK_SHORT)) continue;
            if (!pick || room(i, prior[i].to, role == ATK_SHORT || role == ATK_RETURN)) attack.run[i] = prior[i];
        }
        feedback(pick, run ? "INFILTRA" : "APOIO");
    }
    int flank = b.x < 336 ? -1 : 1;
    if (box) {
        occupy(ATK_NEAR_POST, (Point){336 + 32 * flank, 726});
        occupy(ATK_FAR_POST, (Point){336 - 38 * flank, 714});
        occupy(ATK_EDGE, (Point){336 + 10 * flank, 664});
    } else if ((drill || plan->runs) && !assigned(ATK_FOLLOW) && !assigned(ATK_OVERLAP)) {
        int carrier = owner->playerOrdinal - 1;
        int cut = attack.widest - wide;
        if (!attack.called && !drill && wide > 72 && wide < 182 &&
            (wing(attack.positions[carrier]) || cut > 22) &&
            (cut > 12 || flank * (attack.anchor[carrier].x - b.x) > 24))
            depth(0, 1);
        if (!attack.depthRest && !assigned(ATK_DEPTH) && !assigned(ATK_OVERLAP)) depth(0, 0);
    }
    if (!assigned(ATK_SHORT)) support(0, 0);
    if (!assigned(ATK_RETURN)) support(1, 0);
    if (!box && !drill && wide > 84)
        occupy(ATK_WIDTH, (Point){336 - flank * 192, clamp(b.y + 32, 300, 680)});
}

enum AttackRole Attack_Destination(TeamGeneralInfo *team, Sprite *p, int *x, int *y)
{
    if (team != attack.team || !p || p->playerOrdinal <= 1 || !eligible(p->playerOrdinal - 1))
        return ATK_FORMATION;
    Run r = attack.run[p->playerOrdinal - 1];
    if (r.role && x && y) {
        *x = r.to.x;
        *y = pitchY(r.to.y);
    }
    return r.role;
}

/* Unassigned players retain their formation. If a run or the carrier
 * occupies that exact anchor, stop a little short on the approach side.
 * This changes only the destination; the normal braking step still applies. */
void Attack_Position(TeamGeneralInfo *team, Sprite *p)
{
    if (attack.team != team || p->playerOrdinal <= 1 || !eligible(p->playerOrdinal - 1)) return;
    int x, y;
    if (Attack_Destination(team, p, &x, &y)) {
        p->destX = x;
        p->destY = y;
        return;
    }
    if (!attack.carrier) return;
    Point to = {p->destX, pitchY(p->destY)}, current = here(p);
    for (int i = 0; i <= 10; i++) {
        if (i && !attack.run[i].role) continue;
        Point taken = i ? attack.run[i].to : here(attack.carrier);
        if (gap(taken, to) >= 24) continue;
        double d = gap(current, taken);
        if (d < 1) continue;
        to.x = taken.x + (int)round(28 * (current.x - taken.x) / d);
        to.y = taken.y + (int)round(28 * (current.y - taken.y) / d);
        to = inside(to);
        p->destX = to.x;
        p->destY = pitchY(to.y);
        return;
    }
}

/* Mark the nearest outlet in this player's zone, staying goal-side.
 * The designated presser and cover already deal with the carrier. */
static Point markOutlet(TeamGeneralInfo *team, Point home, int forward)
{
    Point to = home;
    double best = 130;
    for (int i = 1; i <= 10; i++) {
        Sprite *q = team->opponentsTeam->spritesTable[i];
        if (!active(q) || q == Realistic_Owner()) continue;
        Point at = {q->x.s.i, q->y.s.i};
        double d = gap(at, home);
        if (d >= best) continue;
        best = d;
        to = (Point){at.x + clamp((336 - at.x) / 6, -6, 6), at.y - forward * 12};
    }
    return to;
}

/* Called after the normal formation and marking pass. Keep the original
 * coordinates at neutral settings, including the separation around runs.
 * AUTO already has the shape of its own tactic. Explicit identities can
 * also impose a different block on that same starting formation. */
void Real_Shape(TeamGeneralInfo *team, Sprite *p, int attacking)
{
    if (drill || !active(p) || p->playerOrdinal <= 1 || p->playerOrdinal > 11 ||
        p == team->controlledPlayer || p == team->passToPlayerPtr) return;
    if (attacking && Attack_Destination(team, p, NULL, NULL) != ATK_FORMATION) return;
    RealPlan *plan = Real_Plan(team);
    int i = p->playerOrdinal - 1, order = plan->order[i];
    int shape = attacking ? plan->attackShape : plan->defenseShape;
    int forward = team == &_topTeamData ? 1 : -1;
    int line = plan->line - 2, width = plan->width - 2, compact = plan->compact - 2;
    int pressure = plan->pressure - 2, runs = plan->runs - 2, freedom = plan->freedom - 2;
    int transition = plan->transition - 2;
    switch (plan->style) {
    case STYLE_POSSESSION: line++; compact++; break;
    case STYLE_COUNTER:    line--; runs++; transition--; break;
    case STYLE_DIRECT:     runs++; compact--; break;
    case STYLE_PRESS:      line++; pressure++; transition += 2; break;
    case STYLE_LOW:        line -= 2; compact++; pressure--; transition--; break;
    case STYLE_WIDE:       width += 2; break;
    }
    Point ball = {_ballSprite.x.s.i, _ballSprite.y.s.i};
    Point to = {p->destX, p->destY};
    /* Preserve a local adjustment made by the lane marker when translating
     * an anchor into another formation. HOLD uses the exact slot. */
    if (shape || order == ORDER_HOLD || (!attacking && freedom)) {
        Point base = formation(team, i + 1, 0);
        Point home = shape ? formation(team, i + 1, shape) : base;
        int weight = order == ORDER_HOLD ? 0 : attacking ? 2 : 2 + freedom;
        to.x = home.x + (to.x - base.x) * weight / 2;
        to.y = home.y + (to.y - base.y) * weight / 2;
    }
    int pos = GetPlayerPointerFromShirtNumber(p, team)->position;
    int back = pos == POS_DEFENDER || fullback(pos);
    int centre = 449 + (ball.y - 449) * 2 / 3 - forward * (attacking ? 24 : 62);
    to.x += (to.x - 336) * width / 10 + (ball.x - to.x) * compact / 24;
    to.y += (centre - to.y) * compact / 12 + forward * line * (back ? 15 : 10);
    int side = to.x < 336 ? -1 : 1;
    if (attacking) {
        if (order == ORDER_RUN) {
            to.y += forward * (62 + 9 * runs);
        } else if (order == ORDER_WIDE) {
            to.x = 336 + side * 218;
        } else if (order == ORDER_SUPPORT) {
            /* A fallback if the triangle already has both its players. */
            int sign = to.x < ball.x ? -1 : 1;
            if (ball.x + sign * 55 < 90 || ball.x + sign * 55 > 580) sign = -sign;
            to.x += clamp(ball.x + sign * 55 - to.x, -95, 95);
            to.y += clamp(ball.y - forward * 36 - to.y, -95, 95);
        } else if (order == ORDER_AUTO && !back) {
            to.y += forward * runs * (pos == POS_ATTACKER ? 16 : 10);
            to.x += clamp(ball.x - to.x, -96, 96) * freedom / 9;
        }
    } else if (order == ORDER_MARK) {
        to = markOutlet(team, to, forward);
    } else if (order != ORDER_HOLD) {
        /* Only the players near the turnover squeeze the passing lanes.
         * The rest recover into the block, with the effect fading over
         * the next 1.5 seconds, including a pass by the new owners. */
        int lost = attack.team == team->opponentsTeam ? attack.transition : 0;
        int close = gap((Point){p->x.s.i, p->y.s.i}, ball) < 135;
        int step = close ? pressure * 6 + transition * lost / 3 : 0;
        to.x += clamp(ball.x - to.x, -100, 100) * step / 100;
        to.y += clamp(ball.y - to.y, -100, 100) * step / 100;
        if (transition < 0) to.y += forward * transition * lost / 2;
        if (order == ORDER_WIDE) to.x += side * 26;
    }
    p->destX = clamp(to.x, 81, 590);
    p->destY = clamp(to.y, 129, 769);
}
#endif
