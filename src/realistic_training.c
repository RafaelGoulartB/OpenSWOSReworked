/* Standalone midfield drill. Synthetic teams and a schematic pitch let the
 * exact same match loop inputs, physics and player logic run without data files. */
#if defined(SWOS_SDL_BUILD) && !defined(SWOS_DET_PROBE)
#include "realistic_v2.h"
#include "realistic_attack.h"
#include "ball_physics.h"
#include "dos_mode.h"
#include "game_init.h"
#include "match_step.h"
#include "player_anim.h"
#include "player_positioning.h"
#include "match_setup.h"
#include "tactics_data.h"
#include "team_control.h"
#include "swos_settings.h"
#include "mod_micro.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <SDL.h>
#ifdef SWOS_WASM_BUILD
#include <emscripten.h>
#endif

extern uint16_t _frameCount, _lastFrameTicks, _topTeamPlayerNo, _bottomTeamPlayerNo;
extern uint16_t _teamPlayingUp, _gameStatePl, _trainingGame, _currentGameTick, _currentTick;
extern TeamGame *_topTeamPtr, *_bottomTeamPtr;
extern TeamGeneralInfo _topTeamData, _bottomTeamData, *_lastTeamPlayed;
extern Sprite _ballSprite;
extern Sprite *_lastPlayerPlayed;
extern AnimTable _playerNormalStandingAnimTable;
extern int InputSDL_Init(void);
extern void InputSDL_Shutdown(void);
extern void InputSDL_PostFrame(void);
extern void InputSDL_HandleEvent(const SDL_Event *event);
extern int InputSDL_DrillDevice(SDL_JoystickID id);
extern int InputSDL_DrillButton(SDL_JoystickID id, int button);
extern void InputSDL_RealisticKeys(RealisticInput *input, int player);
extern int InputSDL_AnyPadControls(RealisticInput *input);
extern PlatformInitOptions *g_arcadeOpts;
extern const char *g_arcadeIniPath;

static TeamGame squads[2];
static TeamGeneralInfo *const teams[2] = {&_topTeamData, &_bottomTeamData};
enum { Left = DRILL_LEFT, Right = DRILL_RIGHT, Top = DRILL_TOP, Bottom = DRILL_BOTTOM };
static void place(Sprite *p, int x, int y)
{
    p->x.raw = p->y.raw = p->deltaX.raw = p->deltaY.raw = 0;
    p->destX = p->x.s.i = x;
    p->destY = p->y.s.i = y;
}

static void startDrill(int pressure)
{
    /* A diamond and three defenders. In unused slots players stay sent off. */
    static const int pos[2][4][2] = {{{234, 449}, {332, 389}, {332, 509}, {434, 449}},
                                     {{302, 460}, {360, 405}, {397, 507}}};
    static const uint8_t anchors[2][4] = {{0x47, 0x76, 0x79, 0xa7}, {0x68, 0x96, 0x99}};
    _topTeamPtr = &squads[0];
    _bottomTeamPtr = &squads[1];
    _teamPlayingUp = _topTeamPlayerNo = _trainingGame = _lastFrameTicks = 1;
    _bottomTeamPlayerNo = _currentTick = _currentGameTick = _frameCount = 0;
    MatchStep_Reset();
    MatchStep_ResetControls();
    memset(&_topTeamData, 0, sizeof _topTeamData);
    memset(&_bottomTeamData, 0, sizeof _bottomTeamData);
    InitTeamsData();
    Attack_Drill(1);
    for (int t = 0; t < 2; t++) {
        TeamGeneralInfo *team = teams[t];
        team->tactics = 12 + t;
        for (int i = 0; i < 11; i++) {
            Sprite *p = team->spritesTable[i];
            *p = (Sprite){.playerOrdinal = i + 1,
                          .teamNumber = t + 1,
                          .onScreen = 1,
                          .direction = t ? 6 : 2,
                          .imageIndex = -1};
            squads[t].players[i] = (PlayerInfo){.position = i ? 3 : 0,
                                                .passing = 5,
                                                .ballControl = 5,
                                                .speed = 4,
                                                .tackling = 4,
                                                .shooting = 4,
                                                .goalieSkill = 4};
            if (i == 0 || i > (t ? (pressure ? 3 : 0) : 4)) {
                p->sentAway = 1;
                place(p, -20, 449);
            } else {
                place(p, pos[t][i - 1][0], pos[t][i - 1][1]);
                PlayerPositions *slot = &_teamTacticsTable[team->tactics]->positions[i - 1];
                memset(slot, t ? 0xef - anchors[t][i - 1] : anchors[t][i - 1], sizeof *slot);
            }
            SetPlayerAnimationTable(&_playerNormalStandingAnimTable, p);
        }
    }
    _ballSprite = (Sprite){.direction = -1, .frameDelay = 5, .imageIndex = -1, .cycleFramesTimer = 1};
    place(&_ballSprite, 237, 449);
    UpdateBall();
    for (int t = 0; t < 2; t++)
        teams[t]->ballInPlay = teams[t]->ballOutOfPlay = 1;
}

static void simulateFrame(void)
{
    _frameCount++;
    UpdateAndApplyTeamControls();
    UpdateBall();
    MovePlayers();
}

static void tickInput(int keys, RealisticInput input)
{
    MatchPlayerInput in[2] = {{.controls = keys}, {0}};
    Realistic_Sample(1, input, keys);
    MatchStep_AdvanceClock();
    MatchStep_ApplyInput(in, -1);
    simulateFrame();
}

static void tick(int keys) { tickInput(keys, (RealisticInput){0}); }

static void play(int frames, int keys)
{
    while (frames-- > 0)
        tick(keys);
}

/* A diagonal aimed at the upper corner of the diamond, about 32 degrees
 * above horizontal. A digital diagonal is outside even the widest cone. */
static void passUpfield(void)
{
    startDrill(0);
    play(10, 0);
    play(16, MATCH_FIRE);
    tickInput(MATCH_UP | MATCH_RIGHT, (RealisticInput){24000, -15000});
    tick(0);
}

static Sprite *incoming(int selected, int parity, int dx, int dy, int speed)
{
    startDrill(0);
    _frameCount = parity;
    Sprite *p = _topTeamData.spritesTable[1];
    p->direction = 6;
    if (selected) {
        _topTeamData.passingToPlayer = _topTeamData.passingBall = 1;
        _topTeamData.passToPlayerPtr = p;
    }
    place(&_ballSprite, p->x.s.i + dx, p->y.s.i + dy);
    _ballSprite.direction = 2;
    _ballSprite.speed = speed;
    _ballSprite.destX = 650;
    return p;
}

/* Measure the end of the guide and check that each pixel belongs to the line. */
static int endX, endY, linePixels;
static void recordLine(int x, int y)
{
    endX = x;
    endY = y;
    linePixels++;
}
static int hasPassLine(void)
{
    linePixels = 0;
    Realistic_DrawPassLine(0, 0, recordLine);
    return linePixels > 0;
}

#define CHECK(test)                                                                                            \
    do {                                                                                                       \
        if (!(test)) {                                                                                         \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #test);                                            \
            failures++;                                                                                        \
        }                                                                                                      \
    } while (0)

static int receptionTests(void)
{
    int failures = 0;
    Sprite *b = &_ballSprite;
    for (int parity = 0; parity <= 1; parity++) {
        /* The old 25 Hz samples straddled (0,6) at (-4,6) and (+4,6).
         * Check last touch separately: a technical spill is still contact. */
        for (int selected = 0; selected <= 1; selected++) {
            Sprite *p = incoming(selected, parity, selected ? -18 : -11, 6, selected ? 1792 : 2048);
            play(8, 0);
            CHECK(_lastPlayerPlayed == p && Realistic_Owner() == p);
            CHECK(teams[0]->controlledPlayer == p && !teams[0]->passingToPlayer);
        }
        /* Both endpoints of a single 50 Hz step miss. Move the line from
         * just inside to just outside the leg, keeping the integer y. */
        for (int outside = 0; outside <= 1; outside++) {
            Sprite *p = incoming(0, parity, -4, 6, 2048);
            b->x.raw += 32768;
            b->y.raw += 32768 + (outside ? 128 : -128);
            int start = b->x.raw;
            tick(0);
            CHECK(outside ? !_lastPlayerPlayed : _lastPlayerPlayed == p);
            CHECK(outside ? b->x.raw - start > 3 * 65536 : b->x.raw > start && b->x.raw - start < 2 * 65536);

            p = incoming(0, parity, -7, 2, 2048);
            p->direction = 7;
            if (outside) b->x.raw -= 16384;
            b->destY = b->y.s.i + b->destX - b->x.s.i;
            tick(0);
            CHECK(outside ? !_lastPlayerPlayed : _lastPlayerPlayed == p);
        }

        /* Both bodies reach in one step. The nearer interception wins
         * even against an explicit receiver and the opposite poll order. */
        for (int first = 0; first < 2; first++) {
            Sprite *p = incoming(1, parity, -10, 0, 2048);
            Sprite *q = teams[1]->spritesTable[1];
            q->sentAway = 0;
            place(q, p->x.s.i + (first ? -1 : 1), p->y.s.i);
            tick(0);
            CHECK(Realistic_Owner() == (first ? q : p));
            CHECK(teams[first]->playerHasBall && !teams[!first]->playerHasBall);
            CHECK(!teams[0]->passToPlayerPtr && !teams[0]->passingToPlayer);

            /* Exact overlap: favour the intercepting side symmetrically. */
            p = incoming(0, parity, -3, 0, 1400);
            q->sentAway = 0;
            place(q, p->x.s.i, p->y.s.i);
            _lastTeamPlayed = teams[!first];
            tick(0);
            CHECK(Realistic_Owner() == (first ? q : p));
        }

        /* Release before a very hard ball arrives. The next stick sample
         * must neither redirect the buffered kick nor trigger a spill. */
        Sprite *p = incoming(1, parity, -22, 0, 3000);
        squads[0].players[1].ballControl = 0;
        _lastTeamPlayed = teams[0];
        _lastPlayerPlayed = teams[0]->passingKickingPlayer = teams[0]->spritesTable[2];
        teams[0]->passKickTimer = 25;
        teams[0]->passInProgress = 1;
        tick(MATCH_FIRE);
        tickInput(MATCH_DOWN, (RealisticInput){-3800, 25000});
        play(6, MATCH_LEFT);
        CHECK(!Realistic_Owner() && teams[0]->passingKickingPlayer == p);
        CHECK(b->deltaY.raw > 0 && fabs((double)b->deltaX.raw / b->deltaY.raw + 0.152) < 0.0001);

        p = incoming(0, parity, -6, 0, 2350);
        for (int frame = 0; frame < 3; frame++)
            tickInput(MATCH_FIRE, (RealisticInput){.shot = 1});
        CHECK(!Realistic_Owner() && teams[0]->shooting && !teams[0]->passInProgress && b->deltaZ.raw > 0);
    }

    /* On the other team's tick the player continues his existing step.
     * He can stretch into the path, but cannot run past his destination. */
    Sprite *p = incoming(0, 1, -4, 7, 2048);
    p->deltaY.raw = 65536;
    p->destY += 8;
    tick(0);
    CHECK(Realistic_Owner() == p);
    p = incoming(0, 1, -4, 7, 2048);
    p->deltaY.raw = 65536;
    tick(0);
    CHECK(!_lastPlayerPlayed && p->y.s.i == 449);

    /* Face the same pass with the toes, side or back of the body. */
    for (int dir = 0; dir <= 4; dir += 2) {
        for (int gap = 6; gap <= 7; gap++) {
            p = incoming(0, 1, 0, gap, 1400);
            p->direction = dir;
            tick(0);
            CHECK((_lastPlayerPlayed == p) == (dir == 4 || (dir == 2 && gap == 6)));
        }
    }

    /* Read the actual ball offsets during the touch, before normal carry.
     * A neutral stick cushions, following opens up space, opposing brakes. */
    const int keys[] = {0, MATCH_RIGHT, MATCH_LEFT, MATCH_UP, MATCH_DOWN, MATCH_DOWN};
    const int aimX[] = {0, 0, 0, 0, 2100, 2300};
    double offset[6];
    for (int i = 0; i < 6; i++) {
        p = incoming(0, 1, -8, 0, 1024);
        tickInput(keys[i], (RealisticInput){aimX[i], aimX[i] ? 30000 : 0});
        CHECK(Realistic_LastTouch() == REAL_TOUCH_CLOSE);
        for (int frame = 0; frame < 11; frame++) {
            tick(0);
            CHECK(hypot(b->deltaX.raw, b->deltaY.raw) <= 1.5 * 65536 + 1);
        }
        CHECK(Realistic_Owner() == p);
        offset[i] = (b->x.raw - p->x.raw) / 65536.;
        if (i == 3) CHECK(b->y.s.i < p->y.s.i && fabs(offset[i]) < 0.001);
        if (aimX[i]) CHECK(fabs(offset[i] * 65536 / (b->y.raw - p->y.raw) - aimX[i] / 30000.) < 0.0001);
    }
    CHECK(offset[0] < 0 && offset[0] > -3 && offset[1] > 5 && offset[2] < 0 && offset[4] < offset[5]);

    /* P2's raw stick is independent of P1's, including on an interception. */
    p = incoming(0, 0, -8, 0, 1024);
    Sprite *q = teams[1]->spritesTable[1];
    teams[1]->playerNumber = 2;
    q->sentAway = 0;
    place(q, p->x.s.i, p->y.s.i);
    place(p, 300, 449);
    Realistic_Sample(2, (RealisticInput){3000, -24000}, MATCH_UP);
    play(11, MATCH_DOWN);
    CHECK(Realistic_Owner() == q && b->y.raw < q->y.raw);
    CHECK(fabs((double)(b->x.raw - q->x.raw) / (b->y.raw - q->y.raw) + 0.125) < 0.0001);

    /* Speed changes the outcome without a random roll. The middle grade
     * comes back under control on the second motion. The last two spill. */
    const int speed[] = {1200, 1900, 2450, 2900, 3200};
    double reach[5];
    for (int i = 0; i < 5; i++) {
        p = incoming(0, 1, -8, 0, speed[i]);
        tick(0);
        CHECK(_lastPlayerPlayed == p && Realistic_LastTouch() == REAL_TOUCH_CLOSE + i);
        CHECK(Realistic_Owner() == (i < 3 ? p : NULL));
        play(10, 0);
        reach[i] = fabs((b->x.raw - p->x.raw) / 65536.);
        if (i == 2) {
            play(6, 0);
            CHECK(Realistic_Owner() == p && fabs((b->x.raw - p->x.raw) / 65536.) < 3);
        }
        if (i >= 3) CHECK(!Realistic_Owner() && b->speed > 0 && b->deltaX.raw > 0);
    }
    CHECK(reach[0] < reach[1] && reach[1] < reach[2] && reach[4] > reach[3]);
    p = incoming(0, 1, -8, 0, 2450);
    squads[0].players[1].ballControl = 7;
    tick(0);
    CHECK(Realistic_LastTouch() == REAL_TOUCH_GOOD);

    /* No old path through an interruption, deflection or high ball. */
    b->destX = 80;
    b->speed = 1000;
    tick(0);
    CHECK(b->deltaX.raw < 0 && !Realistic_Owner());
    incoming(1, 1, -8, 0, 1500);
    tick(0);
    CHECK(Realistic_Owner() == p && Realistic_LastTouch());
    StopAllPlayers();
    CHECK(!Realistic_LastTouch() && !Realistic_Owner());
    place(b, 340, 450);
    UpdateBall();
    CHECK(b->x.s.i == 340 && !Realistic_Owner());
    p = incoming(0, 1, -4, 0, 1024);
    Sprite *keeper = teams[0]->spritesTable[0];
    keeper->sentAway = 0;
    place(keeper, p->x.s.i, p->y.s.i);
    p->sentAway = 1;
    tick(0);
    CHECK(!_lastPlayerPlayed && !Realistic_Owner());
    incoming(1, 0, -10, 0, 2048);
    b->z.s.i = 10;
    play(6, 0);
    CHECK(!_lastPlayerPlayed && !Realistic_Owner());
    incoming(0, 1, -4, 0, 2048);
    _gameStatePl = ST_THROW_IN_CENTER_LEFT;
    UpdateBall();
    CHECK(!_lastPlayerPlayed && !Realistic_Owner());

    /* Do not strand a CPU player just beyond heel reach. */
    p = incoming(0, 0, 5, 0, 0);
    teams[0]->playerNumber = 0;
    play(4, 0);
    CHECK(Realistic_Owner() == p);

    /* Identical pace of arrival, first planted, then sprinting into it. */
    p = incoming(0, 1, -8, 0, 2050);
    tick(0);
    CHECK(Realistic_LastTouch() == REAL_TOUCH_GOOD);
    startDrill(0);
    place(b, 285, 449);
    play(2, MATCH_RIGHT);
    play(2, 0);
    play(11, MATCH_RIGHT);
    CHECK(Realistic_Sprinting(p));
    place(b, p->x.s.i + 6, p->y.s.i);
    b->destX = 80;
    b->speed = 2050;
    tick(0);
    CHECK(Realistic_LastTouch() == REAL_TOUCH_SECOND);

    /* A backwards pass crosses the passer's own foot. */
    startDrill(0);
    play(10, 0);
    play(2, MATCH_FIRE);
    play(8, MATCH_LEFT);
    CHECK(!Realistic_Owner() && teams[0]->passingKickingPlayer == p && b->deltaX.raw < 0);
    printf("Ground reception: %s\n", failures ? "FAIL" : "PASS");
    return failures;
}

static void startEleven(int round)
{
    startDrill(1);
    Attack_Drill(0);
    for (int t = 0; t < 2; t++) {
        TeamGeneralInfo *team = teams[t];
        team->playerNumber = 0;
        team->tactics = (round + t) % 12;
        for (int j = 0; j < 11; j++) {
            Sprite *pl = team->spritesTable[j];
            pl->sentAway = 0;
            SetPlayerWithNoBallDestination(pl, team, 336, 449);
            place(pl, pl->destX, pl->destY);
        }
    }
    place(teams[round % 2]->spritesTable[7], 336, 449);
    place(&_ballSprite, 336, 449);
}

/* Compare identical stationary screens through the match clock, movement
 * and formation lookup. Only the defending unit is held still here; the
 * free-running 22-player simulations below use both live controllers. */
static void flank(int end)
{
    static const int xy[][2] = {
        {336, 153}, {138, 425}, {232, 361}, {340, 302}, {491, 370}, {150, 505},
        {246, 456}, {350, 489}, {460, 501}, {266, 571}, {372, 580}
    };
    static const int positions[] = {POS_GOALKEEPER, POS_LEFT_BACK, POS_DEFENDER, POS_DEFENDER, POS_RIGHT_BACK,
                                    POS_LEFT_WING, POS_MIDFIELDER, POS_MIDFIELDER, POS_RIGHT_WING,
                                    POS_ATTACKER, POS_ATTACKER};
    startEleven(0);
    TeamGeneralInfo *team = teams[end], *opp = teams[!end];
    team->playerNumber = 1;
    team->tactics = 0;
    opp->resetControls = 1;
    for (int i = 0; i <= 10; i++) {
        squads[end].players[i].position = positions[i];
        place(team->spritesTable[i], xy[i][0], end ? 898 - xy[i][1] : xy[i][1]);
        place(opp->spritesTable[i], 270 + i * 25, end ? 210 : 688);
    }
    place(opp->spritesTable[1], 144, end ? 433 : 465); /* winger's shadow */
    place(opp->spritesTable[2], 196, end ? 457 : 441); /* pivot */
    place(opp->spritesTable[3], 188, end ? 505 : 393); /* centre-back */
    place(&_ballSprite, 141, end ? 473 : 425);
    tick(0);
}

/* Independent of the planner: measure the actual segment to the feet
 * each frame, including the ten-unit radius around the receiving end. */
static int openLane(TeamGeneralInfo *team, Sprite *p)
{
    double dx = p->x.s.i - _ballSprite.x.s.i, dy = p->y.s.i - _ballSprite.y.s.i;
    double dist = hypot(dx, dy);
    if (dist < 30 || dist > 125) return 0;
    for (int i = 0; i <= 10; i++) {
        Sprite *q = team->opponentsTeam->spritesTable[i];
        if (q->sentAway) continue;
        double x = q->x.s.i - _ballSprite.x.s.i, y = q->y.s.i - _ballSprite.y.s.i;
        double along = (x * dx + y * dy) / dist;
        if (along < 0) continue;
        if (along > dist) along = dist;
        if (hypot(x - dx * along / dist, y - dy * along / dist) < 10) return 0;
    }
    return 1;
}

static Sprite *rolePlayer(TeamGeneralInfo *team, enum AttackRole role)
{
    for (int i = 1; i <= 10; i++) {
        Sprite *p = team->spritesTable[i];
        if (Attack_Destination(team, p, NULL, NULL) == role) return p;
    }
    return NULL;
}

static int supportTests(void)
{
    int failures = 0;
    for (int end = 0; end < 2; end++) {
        TeamGeneralInfo *team = teams[end];
        Sprite **pl = team->spritesTable;
        for (int plan = 0; plan < 2; plan++) {
            flank(end);
            CHECK(Realistic_Owner() == pl[1]);
            if (!plan) Attack_Reset(); /* formation only until the next touch */
            int open = 0, both = 0, streak = 0, longest = 0, changes = 0;
            int ox = 0, oy = 0;
            double spacing = 1000;
            for (int f = 0; f < 120; f++) {
                tick(0);
                int a = openLane(team, pl[6]), b = openLane(team, pl[2]);
                open += a + b;
                both += a && b;
                streak = a && b ? streak + 1 : 0;
                if (streak > longest) longest = streak;
                spacing = fmin(spacing, hypot(pl[2]->x.s.i - pl[6]->x.s.i, pl[2]->y.s.i - pl[6]->y.s.i));
                if (f > 3 && hypot(ox - pl[6]->destX, oy - pl[6]->destY) > 10) changes++;
                ox = pl[6]->destX;
                oy = pl[6]->destY;
            }
            double distance = hypot(pl[6]->x.s.i - _ballSprite.x.s.i, pl[6]->y.s.i - _ballSprite.y.s.i);
            printf("Flank %d plan %d: %d/240 lanes, both %d/120, longest %d, pivot %.1f, gap %.1f, changes %d\n",
                   end, plan, open, both, longest, distance, spacing, changes);
            CHECK(Realistic_Owner() == pl[1] && team->controlledPlayer == pl[1]);
            if (plan) {
                CHECK(rolePlayer(team, ATK_SHORT) == pl[6] && rolePlayer(team, ATK_RETURN) == pl[2]);
                CHECK(open > 135 && longest >= 50 && spacing > 38 && changes <= 2 && distance < 95);
                CHECK(rolePlayer(team, ATK_WIDTH) == pl[8]);
                /* Even an unused formation slot can't pile onto the pivot. */
                pl[3]->destX = pl[6]->destX;
                pl[3]->destY = pl[6]->destY;
                Realistic_OffBall(team, pl[3]);
                CHECK(hypot(pl[3]->destX - pl[6]->destX, pl[3]->destY - pl[6]->destY) > 22);
            }
        }

        flank(end);
        place(teams[!end]->spritesTable[1], 150, end ? 385 : 513);
        place(pl[9], 346, end ? 295 : 603);
        play(6, 0);
        CHECK(!rolePlayer(team, ATK_DEPTH));
        int x, y;
        place(teams[!end]->spritesTable[1], 133, end ? 462 : 436);
        play(55, 0);
        printf("Wing %d: gained %d units after the marker stepped out\n",
               end, (end ? 898 - pl[5]->y.s.i : pl[5]->y.s.i) - 505);
        CHECK(rolePlayer(team, ATK_DEPTH) == pl[5]);
        CHECK((end ? 898 - pl[5]->y.s.i : pl[5]->y.s.i) > 535);

        /* Two opponents close down the carrier. The centre-back starts
         * directly behind the second man and opens up for a return. */
        flank(end);
        place(teams[!end]->spritesTable[1], 149, end ? 455 : 443);
        place(teams[!end]->spritesTable[2], 162, end ? 479 : 419);
        CHECK(!openLane(team, pl[2]));
        play(80, 0);
        CHECK(rolePlayer(team, ATK_RETURN) == pl[2] && openLane(team, pl[2]));

        /* Same decisions with a CPU carrier before it can release. */
        flank(end);
        team->playerNumber = 0;
        play(2, 0);
        CHECK(Realistic_Owner() == pl[1] && rolePlayer(team, ATK_SHORT) == pl[6]);

        /* A wide receiver turns infield; his fullback can go around him. */
        flank(end);
        place(pl[5], 158, end ? 382 : 516);
        place(&_ballSprite, 161, pl[5]->y.s.i);
        play(52, MATCH_RIGHT);
        CHECK(Realistic_Owner() == pl[5] && rolePlayer(team, ATK_OVERLAP) == pl[1]);
        play(85, 0);
        CHECK(pl[1]->x.s.i < pl[5]->x.s.i - 25 && (end ? 898 - pl[1]->y.s.i : pl[1]->y.s.i) > 520);

        flank(end);
        place(pl[5], 152, end ? 244 : 654);
        place(&_ballSprite, 155, pl[5]->y.s.i);
        play(16, 0);
        CHECK(rolePlayer(team, ATK_NEAR_POST) && rolePlayer(team, ATK_FAR_POST) && rolePlayer(team, ATK_EDGE));
        for (int role = ATK_NEAR_POST; role <= ATK_EDGE; role++) {
            Sprite *p = rolePlayer(team, role);
            if (!p) continue;
            CHECK(Attack_Destination(team, p, &x, &y) == role);
            CHECK(role == ATK_EDGE ? (end ? 898 - y : y) == 664 : role == ATK_NEAR_POST ? x < 336 : x > 336);
        }
    }
    return failures;
}

static int commandIs(const char *name, Sprite **called)
{
    const char *msg = Attack_Feedback(called);
    return msg && !strcmp(name, msg);
}

static int commandTests(void)
{
    TeamGeneralInfo *team = teams[0];
    Sprite *p = team->spritesTable[1], *called = NULL;
    int failures = 0, x, y;
    for (int call = 0; call <= 1; call++) {
        for (int pressure = 0; pressure <= 1; pressure++) {
            startDrill(pressure);
            play(10, 0);
            tickInput(0, (RealisticInput){.shoulders = call ? REAL_RB : REAL_LB});
            play(3, 0);
            CHECK(commandIs(call ? "APOIO" : "INFILTRA", &called));
            CHECK(called && called != p && !called->sentAway);
            if (!called) continue;
            CHECK(Attack_Destination(team, called, &x, &y) == (call ? ATK_SHORT : ATK_DEPTH));
            CHECK(x > Left && x < Right && y > Top && y < Bottom);
            int start = called->y.s.i;
            double d = hypot(called->x.s.i - p->x.s.i, called->y.s.i - p->y.s.i);
            play(37, 0);
            CHECK(Realistic_Owner() == p && !team->passInProgress && team->controlledPlayer == p);
            CHECK(call ? hypot(called->x.s.i - p->x.s.i, called->y.s.i - p->y.s.i) < d - 13
                       : called->y.s.i > start + 17);
            printf("Drill pressure %d call %d: dy %d, distance %.1f -> %.1f\n", pressure, call, called->y.s.i - start,
                   d, hypot(called->x.s.i - p->x.s.i, called->y.s.i - p->y.s.i));
        }
    }
    /* Both chord orders, including LB released before a long pass.
     * The actual kick and assigned receiver must be identical. */
    int dx = 0, dy = 0, speed = 0;
    int targetX[5] = {0}, targetY[5] = {0};
    for (int order = 0; order < 3; order++) {
        startDrill(0);
        play(10, 0);
        for (int f = 0; f < 24; f++) {
            int lb = (order == 1 && f < 18) || (order == 2 && f >= 12);
            tickInput(f >= 8 ? MATCH_FIRE : 0, (RealisticInput){.shoulders = lb ? REAL_LB : 0});
        }
        CHECK(Realistic_Owner() == p && !_ballSprite.speed && hasPassLine());
        if (order) CHECK(commandIs("TABELA", &called) && called == p);
        for (int i = 2; i <= 4; i++) {
            Sprite *q = team->spritesTable[i];
            if (!order) {
                targetX[i] = q->destX;
                targetY[i] = q->destY;
            }
            CHECK(q->destX == targetX[i] && q->destY == targetY[i]);
        }
        tickInput(MATCH_UP | MATCH_RIGHT, (RealisticInput){24000, -15000});
        if (!order) {
            dx = _ballSprite.deltaX.raw;
            dy = _ballSprite.deltaY.raw;
            speed = _ballSprite.speed;
        }
        CHECK(_ballSprite.deltaX.raw == dx && _ballSprite.deltaY.raw == dy && _ballSprite.speed == speed);
        CHECK(team->passToPlayerPtr == team->spritesTable[2] && !Realistic_Owner());
        play(15, 0);
        CHECK(!Realistic_Owner() && team->passInProgress && team->passingToPlayer);
        CHECK(team->passToPlayerPtr && Attack_Destination(team, team->passToPlayerPtr, &x, &y) == ATK_FORMATION);
        if (order) {
            CHECK(commandIs("TABELA", &called) && called == p);
            CHECK(rolePlayer(team, ATK_FOLLOW) == p && p->y.s.i > 452);
        }
        play(49, 0);
        CHECK(Realistic_Owner() == team->spritesTable[2] && !team->passInProgress);
        CHECK(rolePlayer(team, ATK_FOLLOW) == p);
        if (order) CHECK(p->y.s.i > 480);
    }

    startDrill(0);
    play(10, 0);
    for (int i = 2; i <= 4; i++) team->spritesTable[i]->sentAway = 1;
    tickInput(0, (RealisticInput){.shoulders = REAL_RB});
    play(4, 0);
    CHECK(commandIs("SEM OPCAO", &called) && !called && Realistic_Owner() == p);
    CHECK(!rolePlayer(team, ATK_SHORT) && !rolePlayer(team, ATK_DEPTH));

    /* An input sampled while defending can't become an order on regain. */
    startDrill(0);
    for (int f = 0; f < 12; f++) tickInput(0, (RealisticInput){.shoulders = REAL_LB});
    play(4, 0);
    CHECK(!Attack_Feedback(&called));
    tickInput(0, (RealisticInput){.shoulders = REAL_RB});
    play(4, 0);
    CHECK(commandIs("APOIO", &called));
    Sprite *q = teams[1]->spritesTable[1];
    q->sentAway = 0;
    place(q, p->x.s.i + 7, p->y.s.i);
    CHECK(Realistic_Slide(teams[1], q));
    CHECK(!Attack_Feedback(&called) && !rolePlayer(team, ATK_SHORT));
    place(&_ballSprite, q->x.s.i + 2, q->y.s.i);
    play(2, 0);
    CHECK(Realistic_Owner() == q && !rolePlayer(team, ATK_DEPTH));

    /* No assisted target. A manual combination keeps the pass vector,
     * and a real interception immediately hands the shape to the other side. */
    startDrill(0);
    play(10, 0);
    g_arcadeOpts->pass_assist = 0;
    for (int f = 0; f < 12; f++)
        tickInput(MATCH_FIRE, (RealisticInput){.shoulders = REAL_LB});
    tickInput(MATCH_RIGHT, (RealisticInput){30000, 2100});
    CHECK(!team->passToPlayerPtr && team->passInProgress && rolePlayer(team, ATK_FOLLOW) == p);
    CHECK(fabs((double)_ballSprite.deltaY.raw / _ballSprite.deltaX.raw - 0.07) < 0.0001);
    q->sentAway = 0;
    place(q, _ballSprite.x.s.i + 12, _ballSprite.y.s.i);
    play(6, 0);
    CHECK(_lastPlayerPlayed == q && !rolePlayer(team, ATK_FOLLOW) && !Attack_Feedback(&called));
    g_arcadeOpts->pass_assist = REAL_PASS_DEFAULT;

    for (int unplug = 0; unplug <= 1; unplug++) {
        startDrill(0);
        play(10, 0);
        for (int f = 0; f < 9; f++)
            tickInput(MATCH_FIRE, (RealisticInput){.shoulders = REAL_LB, .device = 5});
        CHECK(commandIs("TABELA", &called));
        if (!unplug) {
            extern volatile uint16_t _paused;
            _paused = 1;
            Realistic_Sample(1, (RealisticInput){.device = 5}, 0);
            _paused = 0;
        }
        play(6, 0);
        CHECK(!Attack_Feedback(&called) && Realistic_Owner() == p && !team->passInProgress);
    }
    return failures;
}

/* Pin the attacker and ball after a genuine reception. The defender is
 * on the exposed side, facing left. The next poll belongs to him. */
static Sprite *duel(int gap)
{
    startDrill(1);
    Sprite *q = teams[1]->spritesTable[1], *p = teams[0]->spritesTable[1];
    place(q, 300, 449);
    q->direction = 2;
    place(&_ballSprite, 303, 449);
    place(p, 331, 449);
    play(2, 0);
    teams[1]->resetControls = 1;
    place(p, 303 + gap, 449);
    p->direction = 6;
    return p;
}

static int defenseTests(void)
{
    int failures = 0;
    TeamGeneralInfo *blue = teams[0], *red = teams[1];
    Sprite *q = red->spritesTable[1], *a = blue->spritesTable[2], *c = blue->spritesTable[3];
    Sprite *b = &_ballSprite;
    Sprite *p = duel(5);
    play(12, MATCH_LEFT);
    CHECK(Realistic_Owner() == q && p->playerState == PL_NORMAL);
    for (int gap = 6; gap <= 8; gap++) {
        p = duel(gap);
        int x = b->x.raw;
        tick(MATCH_FIRE);
        CHECK(Realistic_Owner() == p && p->playerState == PL_NORMAL && abs(b->x.raw - x) < 2 * 65536);
        play(6, MATCH_FIRE);
        play(4, 0);
        CHECK(Realistic_Owner() == p && !blue->shooting && !blue->passInProgress && !hasPassLine());
        p = duel(gap);
        tickInput(MATCH_FIRE | MATCH_LEFT, (RealisticInput){.shot = 1});
        CHECK(p->playerState == PL_TACKLING && !Realistic_Owner() && b->speed > 0 && b->deltaX.raw < 0);
    }

    /* Timing, shielding, orientation, skill and running across the ball. */
    p = duel(11);
    tick(MATCH_FIRE);
    place(p, 308, 449);
    tick(0);
    tick(MATCH_FIRE);
    CHECK(Realistic_Owner() == q && p->playerState == PL_NORMAL);
    play(17, 0);
    tick(MATCH_FIRE);
    CHECK(Realistic_Owner() == p);
    p = duel(7);
    place(b, 301, 449);
    place(p, 293, 449);
    p->direction = 2;
    tick(MATCH_FIRE);
    CHECK(Realistic_Owner() == q);
    p = duel(5);
    p->direction = 2;
    tick(MATCH_FIRE);
    CHECK(Realistic_Owner() == q);
    p = duel(8);
    squads[0].players[1].tackling = 0;
    tick(MATCH_FIRE);
    CHECK(Realistic_Owner() == q);
    p = duel(7);
    p->deltaY.raw = 65536;
    tick(MATCH_FIRE);
    CHECK(Realistic_Owner() == q);

    /* Actual MovePlayers steps, including the off-poll press, stick
     * reversal and deceleration. The sprite can still face due left. */
    for (int angle = 10; angle <= 70; angle += 15) {
        p = duel(43);
        double rad = angle * 3.141592653589793 / 180;
        int x = p->x.raw, y = p->y.raw;
        tick(0);
        tickInput(MATCH_FIRE | MATCH_LEFT, (RealisticInput){.shot = 1, .x = -round(30000 * cos(rad)),
                                                          .y = round(30000 * sin(rad))});
        tick(MATCH_RIGHT);
        CHECK(p->playerState == PL_TACKLING);
        play(3, MATCH_RIGHT);
        double dx = x - p->x.raw, dy = p->y.raw - y;
        CHECK(hypot(dx, dy) > 8 * 65536 && fabs(atan2(dy, dx) - rad) < 0.0001);
    }

    /* A glancing slide retains its heading through the ball, then
     * commits the tackler to the usual period on the ground. */
    p = duel(7);
    tickInput(MATCH_LEFT | MATCH_FIRE, (RealisticInput){.shot = 1, .x = -30000, .y = 10000});
    CHECK(b->deltaX.raw < 0 && abs(b->deltaX.raw + 3 * b->deltaY.raw) <= 2);
    CHECK(p->deltaX.raw < 0 && abs(p->deltaX.raw + 3 * p->deltaY.raw) <= 2);
    play(4, 0);
    CHECK(p->playerState == PL_TACKLING && blue->controlledPlayer != p);
    play(100, 0);
    CHECK(p->playerState == PL_NORMAL);

    /* A queued edge is forgotten on pause, including a button that
     * stays down. A fresh press after release works immediately. */
    p = duel(7);
    tick(0);
    tickInput(MATCH_FIRE, (RealisticInput){.shot = 1, .shoulders = REAL_LB});
    Realistic_CancelInput(1);
    tickInput(MATCH_FIRE, (RealisticInput){.shot = 1, .shoulders = REAL_LB});
    CHECK(blue->controlledPlayer == p && p->playerState == PL_NORMAL);
    tick(0);
    tick(MATCH_FIRE);
    CHECK(Realistic_Owner() == p);

    /* Keep original aerial actions and intercept an opponent's pass
     * on the ground without either face button. */
    for (int shot = 0; shot <= 1; shot++) {
        p = incoming(0, 0, -18, 0, 1024);
        _lastTeamPlayed = red;
        b->z.s.i = 14;
        tickInput(MATCH_FIRE | MATCH_LEFT, (RealisticInput){.shot = shot});
        CHECK(p->playerState == PL_JUMP_HEADING);
    }
    p = incoming(0, 0, -10, 0, 1024);
    _lastTeamPlayed = red;
    play(6, 0);
    CHECK(Realistic_Owner() == p && !blue->shooting && !blue->passInProgress);

    double slow = 0;
    for (int fast = 0; fast <= 1; fast++) {
        p = duel(28);
        RealisticInput contain = {.contain = 1, .trigger = fast};
        p->direction = 2;
        tickInput(0, contain);
        CHECK(!p->deltaX.raw && !p->deltaY.raw && p->direction == 6);
        for (int i = 0; i < 26; i++) tickInput(MATCH_RIGHT, contain);
        CHECK(p->direction == 6 && p->deltaX.raw > 0 && !p->deltaY.raw);
        if (!fast) slow = p->deltaX.raw;
        else CHECK(p->deltaX.raw > slow && Realistic_Sprinting(p));
        tickInput(MATCH_DOWN, contain);
        CHECK(p->deltaX.raw > 0); /* inertia */
        for (int i = 0; i < 44; i++) tickInput(MATCH_DOWN, contain);
        CHECK(p->deltaY.raw > 0 && !p->deltaX.raw && (p->direction == 6 || p->direction == 7));
    }

    /* Smart and directional selection, rearm and loss of eligibility. */
    p = duel(19);
    place(a, 311, 411);
    place(c, 311, 487);
    tickInput(0, (RealisticInput){.shoulders = REAL_LB});
    CHECK(blue->controlledPlayer == a);
    play(32, 0);
    CHECK(blue->controlledPlayer == a);
    place(p, 322, 449);
    place(a, 303, 411);
    place(c, 303, 487);
    for (int i = 0; i < 4; i++) tickInput(0, (RealisticInput){.rightY = 32000});
    CHECK(blue->controlledPlayer == c);
    for (int i = 0; i < 4; i++) tickInput(0, (RealisticInput){.rightY = -32000});
    CHECK(blue->controlledPlayer == c);
    tickInput(0, (RealisticInput){.rightY = 4000});
    tickInput(0, (RealisticInput){.rightY = -32000});
    CHECK(blue->controlledPlayer == a);
    a->sentAway = 1;
    play(2, 0);
    CHECK(blue->controlledPlayer == p);
    c->onScreen = 0;
    blue->spritesTable[4]->sentAway = 1;
    tickInput(0, (RealisticInput){.shoulders = REAL_LB});
    play(1, 0);
    CHECK(blue->controlledPlayer == p);
    p->sentAway = 1;
    play(2, 0);
    CHECK(!blue->controlledPlayer);

    /* Screen with the human, send just one teammate, then release. */
    p = duel(22);
    place(a, 303, 413);
    place(c, 303, 509);
    tickInput(0, (RealisticInput){.shoulders = REAL_RB});
    CHECK(blue->controlledPlayer == p && a->destX == b->x.s.i && a->destY == b->y.s.i);
    CHECK(c->destY == b->y.s.i - 45 && !p->deltaX.raw && !p->deltaY.raw);
    play(2, 0);
    CHECK(a->destY != b->y.s.i && blue->controlledPlayer == p);

    /* Without RB the marker still closes down a bad touch while the
     * controlled defender stays out of the duel. */
    p = duel(40);
    place(b, 306, 449);
    place(a, 306, 415);
    tickInput(0, (RealisticInput){.contain = 1});
    CHECK(blue->controlledPlayer == p && a->destX == b->x.s.i && a->destY == b->y.s.i);

    /* A shoulder held through an interception must not become a new
     * command. Check both edges, including a fresh press after release. */
    Sprite *called;
    for (int button = REAL_LB; button <= REAL_RB; button++) {
        p = incoming(0, 1, -7, 0, 1024);
        _lastTeamPlayed = red;
        red->passInProgress = 1;
        CHECK(Realistic_Defending(1));
        for (int f = 0; f < 8; f++) tickInput(0, (RealisticInput){.shoulders = button});
        play(4, 0);
        CHECK(Realistic_Owner() == p && !Attack_Feedback(&called));
        tickInput(0, (RealisticInput){.shoulders = button});
        play(4, 0);
        CHECK(commandIs(button == REAL_LB ? "INFILTRA" : "APOIO", &called));

        p = incoming(0, 1, -15, 0, 1024);
        _lastTeamPlayed = blue;
        place(q, p->x.s.i - 18, p->y.s.i);
        q->sentAway = 0;
        tickInput(0, (RealisticInput){.shoulders = button});
        CHECK(Realistic_Owner() == q && Realistic_Defending(1));
        red->resetControls = 1;
        place(p, b->x.s.i + 22, b->y.s.i);
        place(a, b->x.s.i, b->y.s.i - 36);
        place(c, b->x.s.i, b->y.s.i + 60);
        tickInput(0, (RealisticInput){.shoulders = button});
        CHECK(blue->controlledPlayer == p && a->destY != b->y.s.i);
        tick(0);
        tickInput(0, (RealisticInput){.shoulders = button});
        if (button == REAL_LB) CHECK(blue->controlledPlayer == a);
        else CHECK(blue->controlledPlayer == p && a->destY == b->y.s.i && c->destY == b->y.s.i - 45);
    }

    /* A rolling interception is still automatic. A defensive edge on
     * the other team's frame cannot become a buffered kick on contact. */
    for (int shot = 0; shot <= 1; shot++) {
        p = incoming(0, 1, -7, 0, 1024);
        _lastTeamPlayed = red;
        red->passInProgress = 1;
        CHECK(Realistic_Defending(1));
        for (int f = 0; f < 4; f++) tickInput(MATCH_FIRE, (RealisticInput){.shot = shot});
        play(5, 0);
        CHECK(Realistic_Owner() == p && !blue->passInProgress && !blue->shooting && !b->deltaZ.raw);
        /* Attack edge, opposing interception, then a defensive poll
         * while still held. Neither pass nor shot may start a challenge. */
        p = incoming(0, 1, -15, 0, 1024);
        _lastTeamPlayed = blue;
        place(q, p->x.s.i - 18, p->y.s.i);
        q->sentAway = 0;
        tickInput(MATCH_FIRE, (RealisticInput){.shot = shot});
        CHECK(Realistic_Owner() == q);
        red->resetControls = 1;
        place(p, q->x.s.i + 8, q->y.s.i);
        tickInput(MATCH_FIRE, (RealisticInput){.shot = shot});
        CHECK(Realistic_Owner() == q && p->playerState == PL_NORMAL);
        play(2, 0);
        CHECK(!blue->quickFire && !blue->normalFire);
    }

    /* A pass headed toward our own goal. The goal-side defender beats a
     * closer player trailing the ball. Check both ends and both keepers. */
    for (int t = 0; t < 2; t++) {
        startEleven(0);
        TeamGeneralInfo *team = teams[t];
        team->playerNumber = 1;
        int sign = t ? 1 : -1;
        Sprite *keeper = team->spritesTable[0], *ahead = team->spritesTable[2];
        for (int i = 1; i < 11; i++) {
            place(team->spritesTable[i], 150, 450);
            place(teams[1 - t]->spritesTable[i], 510, 450);
        }
        place(team->spritesTable[1], 310, 449);
        place(ahead, 336, 449 + sign * 34);
        place(team->spritesTable[3], 336, 449 - sign * 20);
        team->controlledPlayer = team->spritesTable[1];
        place(b, 336, 449);
        _lastTeamPlayed = teams[1 - t];
        b->speed = 1350;
        b->destY += sign * 500;
        b->deltaY.raw = sign * 3 * 65536;
        _frameCount = t;
        tickInput(0, (RealisticInput){.shoulders = REAL_LB, .rush = 1});
        CHECK(team->controlledPlayer == ahead);
        CHECK(keeper->destY == (t ? 685 : 213) && sign * keeper->deltaY.raw < 0);
        play(2, 0);
        CHECK(keeper->destY != (t ? 685 : 213));
        Realistic_Sample(1, (RealisticInput){.rush = 1}, 0);
        keeper->playerState = PL_GOALIE_DIVING_HIGH;
        CHECK(!Realistic_Rush(team, keeper));
        keeper->playerState = PL_NORMAL;
        team->goalkeeperPlaying = 1;
        CHECK(!Realistic_Rush(team, keeper));
        team->goalkeeperPlaying = 0;
        extern int16_t _playingPenalties, _penalty;
        _playingPenalties = 1;
        CHECK(!Realistic_Rush(team, keeper));
        _playingPenalties = 0;
        _penalty = 1;
        CHECK(!Realistic_Rush(team, keeper));
        _penalty = 0;

        /* At contact Y must not pre-empt the keeper's handling routine. */
        tick(0);
        place(keeper, 336, t ? 752 : 146);
        place(b, 336, keeper->y.s.i - sign * 4);
        b->speed = 0;
        tickInput(0, (RealisticInput){.rush = 1});
        CHECK(!Realistic_Live() && team->controlledPlayer == keeper);
    }
    printf("Manual defense: %s\n", failures ? "FAIL" : "PASS");
    return failures;
}

static int movementTests(void)
{
    int failures = 0;
    Sprite *b = &_ballSprite;
    /* Open play with 22 active players. Run at the same shallow angle
     * towards a loose ball and carrying it, at two different intensities. */
    for (int carrying = 0; carrying < 2; carrying++) {
        int slow = 0;
        for (int fast = 0; fast < 2; fast++) {
            startEleven(0);
            teams[0]->playerNumber = 1;
            Sprite *p = teams[0]->spritesTable[7];
            place(b, carrying ? 339 : 380, 449);
            teams[0]->controlledPlayer = p;
            teams[0]->playerSwitchTimer = 50;
            play(12, 0);
            int x = p->x.raw, y = p->y.raw;
            RealisticInput stick = {.x = 30000, .y = 6000, .travel = fast ? 1 : 0.3};
            for (int i = 0; i < 32; i++) tickInput(MATCH_RIGHT, stick);
            CHECK(teams[0]->controlledPlayer == p && (Realistic_Owner() == p) == carrying);
            CHECK(p->x.raw > x && fabs((double)(p->y.raw - y) / (p->x.raw - x) - 0.2) < 0.0001);
            printf("11v11 possession=%d at %.0f%%: %.3f, %.3f\n", carrying, stick.travel * 100,
                   (p->x.raw - x) / 65536., (p->y.raw - y) / 65536.);
            if (!fast) slow = p->x.raw - x;
            else CHECK(p->x.raw - x > 2 * slow);
        }
    }

    /* Change direction 90 degrees and measure the actual turning radius.
     * A more agile player should shed forward momentum earlier. */
    int overshoot[3];
    for (int i = 0; i < 3; i++) {
        startDrill(0);
        Sprite *p = teams[0]->spritesTable[1];
        squads[0].players[1].ballControl = i == 2 ? 7 : 2;
        play(14, 0);
        RealisticInput stick = {.x = 30000, .travel = i ? 1 : 0.2};
        for (int f = 0; f < 32; f++) tickInput(MATCH_RIGHT, stick);
        int x = p->x.raw, y = p->y.raw;
        stick.x = 0;
        stick.y = 30000;
        for (int f = 0; f < 12; f++) tickInput(MATCH_DOWN, stick);
        overshoot[i] = p->x.raw - x;
        CHECK(p->y.raw > y && Realistic_Owner() == p);
    }
    CHECK(overshoot[0] < overshoot[2] && overshoot[2] < overshoot[1]);

    startDrill(0);
    Sprite *p = teams[0]->spritesTable[1];
    play(14, 0);
    RealisticInput walk = {.x = 8000, .travel = 0.1};
    for (int i = 0; i < 3; i++) {
        tickInput(MATCH_RIGHT, walk);
        tickInput(MATCH_RIGHT, walk);
        CHECK(!Realistic_Sprinting(p));
        play(2, 0);
    }
    /* Digital diagonals and full stick travel have the same top speed. */
    play(34, MATCH_DOWN | MATCH_RIGHT);
    double diagonal = hypot(p->deltaX.raw, p->deltaY.raw);
    play(30, MATCH_RIGHT);
    CHECK(fabs(diagonal - p->deltaX.raw) < 2);
    int forward = p->deltaX.raw;
    play(2, MATCH_LEFT);
    CHECK(p->deltaX.raw > 0 && p->deltaX.raw < forward && p->direction == 2);
    play(24, MATCH_LEFT);
    CHECK(p->deltaX.raw == -forward && p->direction == 6 && Realistic_Owner() == p);
    play(24, 0);
    CHECK(!p->deltaX.raw && !p->deltaY.raw && p->direction == 6 && !b->speed);
    CHECK(b->x.raw < p->x.raw && Realistic_Owner() == p);

    /* A sprint exposes the ball. Between touches it rolls under friction.
     * A deflection, or running out of reach, ends the dribble. */
    for (int deflect = 0; deflect <= 1; deflect++) {
        startDrill(0);
        play(14, 0);
        RealisticInput sprint = {.x = 32767, .travel = 1, .trigger = 1};
        for (int i = 0; i < 50; i++) tickInput(MATCH_RIGHT, sprint);
        int speed = b->deltaX.raw;
        int fresh = p->deltaX.raw;
        tickInput(MATCH_RIGHT, sprint);
        CHECK(b->deltaX.raw > 0 && b->deltaX.raw != speed && b->x.raw > p->x.raw + 5 * 65536);
        for (int i = 0; i < 110; i++) tickInput(MATCH_RIGHT, sprint);
        CHECK(Realistic_Owner() == p && p->deltaX.raw < fresh && p->deltaX.raw > forward);
        if (deflect) b->destX = 80;
        else b->x.raw = p->x.raw + 10 * 65536;
        play(2, 0);
        CHECK(!Realistic_Owner() && (deflect ? b->deltaX.raw < 0 : b->deltaX.raw > 0));
    }
    printf("Analog movement: %s\n", failures ? "FAIL" : "PASS");
    return failures;
}

#if SDL_VERSION_ATLEAST(2, 0, 14)
/* Same angles, stick travel and physical trigger positions for virtual
 * SDL devices and the Gamepad API fixture in tests/wasm_movement.cjs. */
static void setStick(SDL_Joystick *pad, int degrees, int percent, int rt)
{
    double a = degrees * 3.141592653589793 / 180;
    int x = (int)round(cos(a) * 32767 * percent / 100);
    int y = (int)round(sin(a) * 32767 * percent / 100);
#ifdef SWOS_WASM_BUILD
    EM_ASM({ Module['testStick']($0, $1, $2); }, x, y, rt);
#else
    SDL_JoystickSetVirtualAxis(pad, 0, x);
    SDL_JoystickSetVirtualAxis(pad, 1, y);
    SDL_JoystickSetVirtualAxis(pad, 5, rt * 65535 / 100 - 32768);
#endif
    SDL_JoystickUpdate();
}

/* Button numbers here follow the standard Gamepad API. SDL maps LB/RB
 * to different indices, and the raw six-axis fixture has analog LT/RT. */
static void defensePadState(SDL_Joystick *pad, int button, int lt, int rx, int ry)
{
#ifdef SWOS_WASM_BUILD
    EM_ASM({ Module['testDefense']($0, $1, $2, $3); }, button, lt, rx, ry);
#else
    int mapped = SDL_GameControllerFromInstanceID(SDL_JoystickInstanceID(pad)) != NULL;
    SDL_JoystickSetVirtualAxis(pad, 2, rx);
    SDL_JoystickSetVirtualAxis(pad, 3, ry);
    SDL_JoystickSetVirtualAxis(pad, 4, lt ? 32767 : -32768);
    for (int i = 0; i < 6; i++) {
        int index = mapped && i >= 4 ? (i == 4 ? SDL_CONTROLLER_BUTTON_LEFTSHOULDER
                                                : SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) : i;
        SDL_JoystickSetVirtualButton(pad, index, i == button);
    }
#endif
    SDL_JoystickUpdate();
}

static void padFrame(void)
{
    MatchStep_AdvanceClock();
    InputSDL_PostFrame();
    simulateFrame();
}

/* P2, including the split-keyboard case. The fixture updates physical
 * button numbers; SDL and the browser bridge still do the actual reads. */
static void setCommands(SDL_Joystick *pad, int shoulders, int pass)
{
#ifdef SWOS_WASM_BUILD
    EM_ASM({ Module['testButtons']($0, $1); }, shoulders, pass);
#else
    int mapped = SDL_GameControllerFromInstanceID(SDL_JoystickInstanceID(pad)) != NULL;
    SDL_JoystickSetVirtualButton(pad, mapped ? SDL_CONTROLLER_BUTTON_LEFTSHOULDER : 4, !!(shoulders & REAL_LB));
    SDL_JoystickSetVirtualButton(pad, mapped ? SDL_CONTROLLER_BUTTON_RIGHTSHOULDER : 5, !!(shoulders & REAL_RB));
    SDL_JoystickSetVirtualButton(pad, 0, pass);
#endif
    SDL_JoystickUpdate();
}

static int commandPad(SDL_Joystick *pad)
{
    int failures = 0;
    extern uint16_t _twoPlayers;
    _twoPlayers = 1;
    Sprite *called = NULL;
    for (int order = 0; order < 3; order++) {
        startDrill(0);
        play(10, 0);
        teams[0]->playerNumber = 2;
        int button = order == 1 ? REAL_RB : REAL_LB;
        setCommands(pad, button, order == 2);
        RealisticInput input;
        int bits = InputSDL_AnyPadControls(&input);
        CHECK(input.shoulders == button && !!(bits & MATCH_FIRE) == (order == 2));
        for (int i = 0; i < 8; i++) padFrame();
        CHECK(Realistic_Owner() == teams[0]->spritesTable[1]);
        setCommands(pad, 0, 0);
        InputSDL_AnyPadControls(&input);
        for (int i = 0; i < 5; i++) padFrame();
        CHECK(commandIs(order == 0 ? "INFILTRA" : order == 1 ? "APOIO" : "TABELA", &called));
        CHECK(called && called->teamNumber == 1);
        if (order == 2) CHECK(teams[0]->passInProgress && called == teams[0]->spritesTable[1]);
    }
    /* A command from P2 must not reach the P1 carrier. */
    startDrill(0);
    play(10, 0);
    setCommands(pad, REAL_RB, 0);
    padFrame();
    setCommands(pad, 0, 0);
    padFrame();
    CHECK(!Attack_Feedback(&called));
#ifdef SWOS_WASM_BUILD
    /* The Gamepad API can disconnect before SDL sends DEVICEREMOVED. */
    startDrill(0);
    play(10, 0);
    teams[0]->playerNumber = 2;
    setCommands(pad, REAL_LB, 1);
    for (int f = 0; f < 6; f++) padFrame();
    CHECK(commandIs("TABELA", &called));
    EM_ASM({ Module['testDisconnect'](); });
    for (int f = 0; f < 6; f++) padFrame();
    CHECK(!Attack_Feedback(&called) && Realistic_Owner() == teams[0]->spritesTable[1]);
#endif
    _twoPlayers = 0;
    return failures;
}

#ifndef SWOS_WASM_BUILD
static int remapTests(SDL_Joystick *pad)
{
    extern int InputSDL_SetPadButton(int d, int bench, int b);
    extern void InputSDL_SetShouldersOff(int on);
    extern int InputSDL_PlayerDevice(int p);
    extern void InputSDL_SetP2Keyboard(int on);
    extern int InputSDL_SetKeyBinding(int which, const char *name);
    int failures = 0, d = InputSDL_PlayerDevice(1);
    int lb = SDL_CONTROLLER_BUTTON_LEFTSHOULDER;
    InputSDL_SetShouldersOff(0);
    for (int bench = 0; bench < 2; bench++) {
        CHECK(!InputSDL_SetPadButton(d, bench, lb));
        setCommands(pad, REAL_LB, 0);
        RealisticInput in;
        int bits = InputSDL_AnyPadControls(&in);
        CHECK(!in.shoulders && !!(bits & MATCH_FIRE) == !bench);
        setCommands(pad, 0, 0);
        InputSDL_AnyPadControls(&in);
        CHECK(!InputSDL_SetPadButton(d, bench, -1));
    }
    InputSDL_SetShouldersOff(1);
    /* Fast taps survive until the sample, but a custom direction owns
     * the key. P2 keyboard shortcuts only exist in dual-keyboard play. */
    InputSDL_SetP2Keyboard(1);
    for (int k = 0; k < 3; k++) {
        startDrill(0);
        play(10, 0);
        teams[0]->playerNumber = k == 1 ? 2 : 1;
        if (k == 2) CHECK(!InputSDL_SetKeyBinding(0, "Z"));
        SDL_Event e = {.key = {.type = SDL_KEYDOWN}};
        e.key.keysym.sym = k == 1 ? SDLK_y : SDLK_z;
        e.key.keysym.scancode = k == 1 ? SDL_SCANCODE_Y : SDL_SCANCODE_Z;
        InputSDL_HandleEvent(&e);
        e.key.type = SDL_KEYUP;
        InputSDL_HandleEvent(&e);
        for (int f = 0; f < 5; f++) padFrame();
        Sprite *called = NULL;
        CHECK(k == 2 ? !Attack_Feedback(&called) : commandIs(k ? "APOIO" : "INFILTRA", &called));
    }
    InputSDL_SetKeyBinding(0, "");
    InputSDL_SetP2Keyboard(0);
    return failures;
}
#endif

static int defensePad(SDL_Joystick *pad)
{
    extern uint16_t _twoPlayers;
    _twoPlayers = 1;
    int failures = 0;
    TeamGeneralInfo *team = teams[0];
    Sprite *p, *a = team->spritesTable[2], *c = team->spritesTable[3];
    RealisticInput in;
    defensePadState(pad, -1, 0, 0, 0);
    p = duel(23);
    team->playerNumber = 2;
    setStick(pad, 0, 100, 75);
    defensePadState(pad, 5, 1, 0, 0);
    CHECK(InputSDL_AnyPadControls(&in) == MATCH_RIGHT && in.shoulders == REAL_RB && in.contain && in.trigger > 0.7);
    padFrame();
    CHECK(p->direction == 6 && p->deltaX.raw > 0 && Realistic_Sprinting(p));
    CHECK(team->controlledPlayer == p && a->destY == _ballSprite.y.s.i);
    setStick(pad, 0, 0, 0);
    defensePadState(pad, 4, 0, 0, 0);
    CHECK(!InputSDL_AnyPadControls(&in) && in.shoulders == REAL_LB && !in.contain);
    padFrame();
    padFrame();
    CHECK(team->controlledPlayer == a);
    place(p, 335, 449);
    place(a, 310, 412);
    place(c, 310, 488);
    defensePadState(pad, -1, 0, 0, 30000);
    CHECK(!InputSDL_AnyPadControls(&in) && !in.shoulders && in.rightY > 29000);
    padFrame();
    padFrame();
    CHECK(team->controlledPlayer == c);

    for (int shot = 0; shot <= 1; shot++) {
        p = duel(7);
        team->playerNumber = 2;
        defensePadState(pad, shot, 0, 0, 0);
        CHECK(InputSDL_AnyPadControls(&in) == MATCH_FIRE && in.shot == shot);
        padFrame();
        CHECK(shot ? p->playerState == PL_TACKLING : Realistic_Owner() == p);
        defensePadState(pad, -1, 0, 0, 0);
        padFrame();
        padFrame();
        CHECK(!team->shooting && !team->passInProgress);
    }
    /* The captured heading must survive the next stick sample in the
     * full match input path, too. */
    p = duel(38);
    team->playerNumber = 2;
    setStick(pad, 160, 100, 0);
    defensePadState(pad, 1, 0, 0, 0);
    int x = p->x.raw, y = p->y.raw;
    padFrame();
    setStick(pad, 0, 0, 0);
    defensePadState(pad, -1, 0, 0, 0);
    for (int i = 0; i < 3; i++) padFrame();
    CHECK(p->playerState == PL_TACKLING && fabs(atan2(p->y.raw - y, x - p->x.raw) - 0.349066) < 0.0001);

    startEleven(0);
    team->playerNumber = 2;
    _lastTeamPlayed = teams[1];
    Sprite *gk = team->spritesTable[0];
    defensePadState(pad, 3, 0, 0, 0);
    padFrame();
    CHECK(gk->destY == 213 && team->controlledPlayer != gk);
    defensePadState(pad, -1, 0, 0, 0);
    for (int i = 0; i < 16; i++) padFrame();
    CHECK(gk->destY != 213);

    /* X and Y go through the same pad paths in the drill and in a match.
     * A press must not trigger a replay, reset, bench or keeper rush. */
    for (int button = 2; button <= 3; button++) {
        startDrill(0);
        play(12, 0);
        team->playerNumber = 2;
        defensePadState(pad, button, 0, 0, 0);
        CHECK(!InputSDL_AnyPadControls(&in) && in.cross == (button == 2) &&
              in.through == (button == 3) && !in.rush && !in.shot);
        for (int f = 0; f < 10; f++) padFrame();
        CHECK(Realistic_Owner() == team->spritesTable[1]);
        defensePadState(pad, -1, 0, 0, 0);
        InputSDL_AnyPadControls(&in);
        for (int f = 0; f < 3; f++) padFrame();
        CHECK(Real_LastKick(team) == (button == 2 ? K_CROSS : K_THROUGH));
    }
#ifndef SWOS_WASM_BUILD
    /* Short SDL events can arrive and disappear between two samples. */
    int mapped = SDL_GameControllerFromInstanceID(SDL_JoystickInstanceID(pad)) != NULL;
    SDL_Event tap = {.jbutton = {.type = mapped ? SDL_CONTROLLERBUTTONDOWN : SDL_JOYBUTTONDOWN,
                                 .which = SDL_JoystickInstanceID(pad), .button = 1}};
    p = duel(20);
    team->playerNumber = 2;
    InputSDL_HandleEvent(&tap);
    padFrame();
    CHECK(p->playerState == PL_TACKLING);
    p = duel(20);
    team->playerNumber = 2;
    extern volatile uint16_t _paused;
    _paused = 1;
    InputSDL_HandleEvent(&tap);
    InputSDL_PostFrame();
    _paused = 0;
    padFrame();
    CHECK(p->playerState == PL_NORMAL);

    /* A remap applies to both match and drill, on raw and mapped pads. */
    extern int InputSDL_PlayerDevice(int p);
    extern int InputSDL_SetPadButton(int d, int bench, int b);
    int device = InputSDL_PlayerDevice(mapped);
    CHECK(!InputSDL_SetPadButton(device, 0, 1));
    defensePadState(pad, 1, 0, 0, 0);
    CHECK(InputSDL_AnyPadControls(&in) == MATCH_FIRE && !in.shot);
    defensePadState(pad, 0, 0, 0, 0);
    CHECK(InputSDL_AnyPadControls(&in) == MATCH_FIRE && in.shot);
    CHECK(!InputSDL_SetPadButton(device, 0, -1));
    defensePadState(pad, -1, 0, 0, 0);
    InputSDL_AnyPadControls(&in);
    if (mapped) {
        extern volatile uint16_t _keyCount;
        SDL_Event event = {.cbutton = {.type = SDL_CONTROLLERBUTTONDOWN, .which = SDL_JoystickInstanceID(pad),
                                        .button = SDL_CONTROLLER_BUTTON_Y}};
        duel(30);
        team->playerNumber = 2;
        uint16_t before = _keyCount;
        InputSDL_HandleEvent(&event);
        CHECK(_keyCount == before);
        startDrill(0);
        team->playerNumber = 2;
        InputSDL_HandleEvent(&event);
        CHECK(_keyCount == before); /* Y now plays a through ball in attack. */
        padFrame(); /* consume the injected through-ball edge on this team */
        _keyCount = before;
    }
#endif
    _twoPlayers = 0;
    printf("Defense controls: %s\n", failures ? "FAIL" : "PASS");
    return failures;
}

static int movementPad(SDL_Joystick *pad)
{
    int failures = 0;
    static const int angles[] = {0, 10, 20, 25, 35, 45, 70, 103, 172, 207, 285, 359};
    static const int effort[] = {0, 14, 15, 20, 30, 35, 50, 60, 85, 100};
    Sprite *p = teams[0]->spritesTable[1], *b = &_ballSprite;
    double full = 0, previous = 0, maxError = 0;
    for (int n = 0; n < (int)(sizeof angles / sizeof *angles); n++) {
        startDrill(0);
        play(14, 0);
        int x = p->x.raw, y = p->y.raw;
        setStick(pad, angles[n], 100, 0);
        for (int f = 0; f < 50; f++) {
            RealisticInput input;
            int bits = InputSDL_AnyPadControls(&input);
            tickInput(bits, input);
        }
        double dx = (p->x.raw - x) / 65536., dy = (p->y.raw - y) / 65536.;
        double distance = hypot(dx, dy);
        if (!n) full = distance;
        double a = angles[n] * 3.141592653589793 / 180;
        double error = atan2(fabs(dy * cos(a) - dx * sin(a)), dx * cos(a) + dy * sin(a));
        maxError = fmax(maxError, error * 180 / 3.141592653589793);
        CHECK(Realistic_Owner() == p && full > 30 && fabs(distance - full) < 0.02);
        CHECK(fabs(dx - full * cos(a)) < 0.02 && fabs(dy - full * sin(a)) < 0.02);
        double bx = (b->x.raw - p->x.raw) / 65536., by = (b->y.raw - p->y.raw) / 65536.;
        CHECK(bx * cos(a) + by * sin(a) > 4 && fabs(bx * sin(a) - by * cos(a)) < 0.02);
    }
    printf("Full travel: %.2f units, max heading error %.4f degrees\n", full, maxError);
    CHECK(maxError < 0.01);

    /* Run the same drill through the actual match registers on P2.
     * This covers both the one-pad split and the second controller. */
    extern uint16_t _twoPlayers;
    _twoPlayers = 1;
    int count = sizeof effort / sizeof *effort;
    for (int n = 0; n < count + 4; n++) {
        startDrill(0);
        play(14, 0);
        teams[0]->playerNumber = 2;
        int x = p->x.raw;
        int tilt = n < count ? effort[n] : 100;
        int rt = n < count ? 0 : (n - count + 1) * 25;
        setStick(pad, 0, tilt, rt);
        for (int f = 0; f < 50; f++) {
            MatchStep_AdvanceClock();
            InputSDL_PostFrame();
            simulateFrame();
        }
        double distance = (p->x.raw - x) / 65536.;
        double lead = (b->x.raw - p->x.raw) / 65536.;
        printf("Stick %3d%% RT %3d%%: %.2f units, ball %.2f ahead\n", tilt, rt, distance, lead);
        CHECK(Realistic_Owner() == p && !p->deltaY.raw && Realistic_Sprinting(p) == !!rt);
        CHECK(tilt <= 15 ? !distance : distance > previous);
        if (tilt == 30) CHECK(lead > 2 && lead < 3);
        if (tilt == 100 && !rt) CHECK(fabs(distance - full) < 0.02);
        if (rt == 100) CHECK(lead > 5 && lead < 8);
        previous = distance;
    }
    /* Holding only RT cannot move or rotate a resting player. */
    startDrill(0);
    play(14, 0);
    int facing = p->direction;
    setStick(pad, 245, 12, 100);
    RealisticInput input;
    int bits = InputSDL_AnyPadControls(&input);
    CHECK(!bits && !input.x && !input.y && !input.travel && input.trigger == 1);
    for (int f = 0; f < 12; f++) tickInput(bits, input);
    CHECK(!p->deltaX.raw && !p->deltaY.raw && p->direction == facing && !Realistic_Sprinting(p));
    setStick(pad, 0, 0, 0);
    _twoPlayers = 0;
    return failures;
}
#endif

#include "realistic_actions_test.inc"
#include "realistic_cpu_test.inc"
#include "realistic_kicks_test.inc"
#include "realistic_keeper_test.inc"
#include "realistic_offside_test.inc"
#include "realistic_view_test.inc"
#include "realistic_sim.inc"

/* Exercise the game input path, including alternate-team polling. */
static int selftest(void)
{
    static PlatformInitOptions opts = {.pass_assist = REAL_PASS_DEFAULT, .pass_power = REAL_PASS_POWER_DEFAULT, .pass_line = 1};
    g_arcadeOpts = &opts;
    int failures = 0;
    startDrill(0);
    Sprite *p = _topTeamData.spritesTable[1], *q = _bottomTeamData.spritesTable[1];
    CHECK(Realistic_Live());
    play(100, 0);
    CHECK(Realistic_Owner() == p && _ballSprite.speed == 0 && p->x.s.i == 234);
    play(2, MATCH_RIGHT);
    int first = p->deltaX.raw;
    play(32, MATCH_RIGHT);
    int normal = p->deltaX.raw;
    CHECK(first > 0 && first < normal && normal < 70000);
    play(2, 0);
    CHECK(p->deltaX.raw > 0 && p->deltaX.raw < normal);
    play(20, 0);
    CHECK(!p->deltaX.raw && _ballSprite.speed == 0 && Realistic_Owner() == p);
    play(2, MATCH_RIGHT);
    play(2, 0);
    play(40, MATCH_RIGHT);
    CHECK(Realistic_Sprinting(p) && p->deltaX.raw > normal && Realistic_Owner() == p);
    play(2, MATCH_LEFT);
    CHECK(p->deltaX.raw > 0 && !Realistic_Sprinting(p));
    /* A long run costs pace. Resting brings the next burst back. */
    startDrill(0);
    play(10, 0);
    play(2, MATCH_RIGHT);
    play(2, 0);
    play(40, MATCH_RIGHT);
    int fresh = p->deltaX.raw, sprintSpeed = p->speed;
    play(156, MATCH_RIGHT);
    CHECK(Realistic_Owner() == p && p->deltaX.raw < fresh && p->deltaX.raw > normal);
    play(100, 0);
    play(2, MATCH_LEFT);
    play(2, 0);
    play(40, MATCH_LEFT);
    CHECK(Realistic_Sprinting(p) && p->speed == sprintSpeed);

    /* The receiver must finish closing the gap on a weak pass. */
    startDrill(0);
    _topTeamData.passingBall = _topTeamData.passingToPlayer = 1;
    _topTeamData.passToPlayerPtr = p;
    place(&_ballSprite, p->x.s.i + 7, p->y.s.i);
    play(16, 0);
    CHECK(Realistic_Owner() == p);
    passUpfield();
    CHECK(!Realistic_Owner() && _ballSprite.speed > 1400 &&
          _topTeamData.passToPlayerPtr == _topTeamData.spritesTable[2]);
    play(70, 0);
    CHECK(Realistic_Owner() == _topTeamData.spritesTable[2]);
    startDrill(1);
    Sprite *cover = _bottomTeamData.spritesTable[2];
    play(54, 0);
    CHECK(Realistic_Owner() == p && q->x.s.i > p->x.s.i + 8);
    CHECK(cover->destY == _ballSprite.y.s.i + 45);
    int when = 54;
    while (when < 250 && Realistic_Owner() == p) {
        tick(0);
        when++;
    }
    printf("First challenge after %.2fs, marker (%d,%d), ball (%d,%d)\n", when / 50., q->x.s.i, q->y.s.i,
           _ballSprite.x.s.i, _ballSprite.y.s.i);
    CHECK(Realistic_Owner() == q && when > 75 && when < 250);
    startDrill(1);
    play(4, 0);
    place(q, p->x.s.i - 4, p->y.s.i);
    CHECK(!Realistic_Slide(&_bottomTeamData, q));
    Realistic_Separate();
    CHECK(q->x.s.i <= p->x.s.i - 7 && Realistic_Owner() == p);
    place(q, p->x.s.i + 7, p->y.s.i);
    CHECK(Realistic_Slide(&_bottomTeamData, q) && !Realistic_Owner());
    startDrill(0);
    _ballSprite.speed = 2200;
    _ballSprite.direction = 6;
    _ballSprite.destX = 90;
    squads[0].players[1].ballControl = 0;
    tick(MATCH_RIGHT);
    CHECK(!Realistic_Owner() && _ballSprite.speed > 0 && _ballSprite.speed < 1600);
    startDrill(0);
    play(10, 0);
    tickInput(MATCH_FIRE, (RealisticInput){.shot = 1});
    CHECK(Realistic_Owner() == p && !_topTeamData.shooting);
    play(8, 0); /* expire the second-tap window */
    CHECK(!Realistic_Owner() && _ballSprite.speed > 1400 && _ballSprite.deltaZ.raw > 0);
    CHECK(_topTeamData.shooting && !_topTeamData.passInProgress && _topTeamData.spinTimer < 0);
    play(2, 0);
    CHECK(!_topTeamData.quickFire);
    Realistic_Stop();
    CHECK(!Realistic_Owner());
    /* A second tap before the pass arrives is for the receiver. */
    passUpfield();
    Sprite *target = _topTeamData.spritesTable[2];
    int wait = 0;
    /* Start the tap one poll earlier: the foot can now meet the ball
     * during the approach, before the old point sample at the next poll. */
    while (target->ballDistance > 32 * 32 && wait++ < 60)
        tick(0);
    CHECK(wait < 60 && !Realistic_Owner());
    opts.pass_assist = 0;
    play(2, MATCH_DOWN | MATCH_FIRE);
    tickInput(MATCH_DOWN, (RealisticInput){-3800, 25000});
    CHECK(!Realistic_Owner() && _topTeamData.passingKickingPlayer == p);
    play(9, MATCH_LEFT);
    CHECK(_topTeamData.passingKickingPlayer == target && _ballSprite.deltaY.raw > 0);
    CHECK(fabs((double)_ballSprite.deltaX.raw / _ballSprite.deltaY.raw + 0.152) < 0.0001);
    CHECK(_ballSprite.speed <= 1155 && !_ballSprite.deltaZ.raw);

    /* Change the stick on the very next frame (before the human team's
     * poll). Measure displacement, including two sub-degree adjustments
     * that share both the eight-way sector and the old trig table entry. */
    const int ys[] = { 1000, 1100, -1000 };
    for (int i = 0; i < 3; i++) {
        startDrill(0);
        play(10, 0);
        tick(MATCH_FIRE);
        int x = _ballSprite.x.raw, y = _ballSprite.y.raw;
        tickInput(MATCH_RIGHT, (RealisticInput){30000, ys[i]});
        play(16, MATCH_UP);
        CHECK(!Realistic_Owner() && !_topTeamData.passingToPlayer && !_topTeamData.passToPlayerPtr);
        CHECK(_ballSprite.x.raw > x && !_ballSprite.deltaZ.raw);
        CHECK(fabs((double)(_ballSprite.y.raw - y) / (_ballSprite.x.raw - x) - ys[i] / 30000.) < 0.0001);
        CHECK(_ballSprite.speed == 1155 - 16 * 16);
    }

    /* Compare the visible guide to the kick with and without a correction.
     * Merely drawing it must never commit to a target. */
    for (int assist = 0; assist <= 1; assist++) {
        opts.pass_assist = assist ? REAL_PASS_DEFAULT : 0;
        startDrill(0);
        play(10, 0);
        CHECK(!hasPassLine());
        play(2, MATCH_FIRE);
        place(_topTeamData.spritesTable[4], 437, 449);
        RealisticInput stick = {30000, 3600};
        Realistic_Sample(1, stick, MATCH_RIGHT | MATCH_FIRE);
        CHECK(hasPassLine() && linePixels == 13 && endX == 18 && endY == (assist ? 0 : 2));
        int guideX = endX, guideY = endY;
        Settings_TogglePassLine(&opts, NULL);
        CHECK(!hasPassLine() && !_topTeamData.passToPlayerPtr && !_topTeamData.passingToPlayer);
        tickInput(MATCH_RIGHT, stick);
        CHECK(_ballSprite.speed == 1155 - 16 && _ballSprite.deltaX.raw > 0 &&
              fabs((double)_ballSprite.deltaY.raw / _ballSprite.deltaX.raw * guideX - guideY) <= 0.5);
        Settings_TogglePassLine(&opts, NULL);
        CHECK(!hasPassLine());
    }
    startDrill(0);
    play(10, 0);
    Realistic_Sample(1, (RealisticInput){0}, MATCH_UP | MATCH_FIRE);
    CHECK(hasPassLine() && linePixels == 13 && !endX && endY < -24); /* clears the player marker */
    Realistic_Sample(1, (RealisticInput){.shot = 1}, MATCH_FIRE);
    CHECK(!hasPassLine());
    _topTeamData.playerNumber = 2;
    Realistic_Sample(2, (RealisticInput){0}, MATCH_FIRE);
    CHECK(hasPassLine() && endX > 0 && !endY); /* neutral, second controller */
    _topTeamData.playerNumber = 0;
    CHECK(!hasPassLine());
    opts.pass_assist = 0;

    /* At the same hold duration 100% preserves the old speed and the new
     * default adds 10%. Check both slider ends and the charge cap too. */
    const int power[] = {80, 100, REAL_PASS_POWER_DEFAULT, 140};
    const int midSpeed[] = {1200, 1500, 1650, 2100};
    for (int i = 0; i < 4; i++) {
        opts.pass_power = power[i];
        startDrill(0);
        play(10, 0);
        play(12, MATCH_FIRE);
        tick(MATCH_RIGHT);
        CHECK(_ballSprite.speed == midSpeed[i] - 16 && !_ballSprite.deltaY.raw);
    }
    opts.pass_power = REAL_PASS_POWER_DEFAULT;

    /* No target, even straight at a teammate. Compare actual stopping
     * points, with nobody else on the passing lane. */
    const int held[] = {1, 6, REAL_PASS_MAX_TICKS, 60};
    int reach[4];
    for (int i = 0; i < 4; i++) {
        startDrill(0);
        /* Start farther back so the strongest pass stops before the touchline. */
        place(p, 150, 449);
        place(&_ballSprite, 153, 449);
        play(10, 0);
        play(2 * held[i], MATCH_FIRE);
        CHECK(Realistic_Owner() == p && !_topTeamData.normalFire);
        int start = _ballSprite.x.raw;
        place(_topTeamData.spritesTable[4], 437, 449);
        tick(0); /* neutral: use the carrier's facing */
        CHECK(!_topTeamData.passToPlayerPtr && _ballSprite.deltaX.raw > 0 && !_ballSprite.deltaY.raw);
        CHECK(!_ballSprite.deltaZ.raw && _topTeamData.passInProgress && _topTeamData.spinTimer < 0);
        for (int j = 2; j <= 4; j++) _topTeamData.spritesTable[j]->sentAway = 1;
        for (int j = 0; j < 160 && _ballSprite.speed; j++) tick(0);
        reach[i] = (_ballSprite.x.raw - start) / 65536;
        CHECK(!_ballSprite.speed && !Realistic_Owner());
    }
    printf("Manual pass range: %d / %d / %d / %d\n", reach[0], reach[1], reach[2], reach[3]);
    CHECK(reach[0] > 30 && reach[0] < reach[1] && reach[1] < reach[2] && reach[2] == reach[3]);

    /* The cone is symmetric. Reject the closer, misaligned teammate,
     * ignore sent-off players, then break a true tie by distance. */
    for (int degrees = 6; degrees <= 10; degrees += 2) {
        opts.pass_assist = degrees;
        for (int sign = -1; sign <= 1; sign += 2) {
            for (int inside = 0; inside <= 1; inside++) {
                startDrill(0);
                play(10, 0);
                play(2, MATCH_FIRE);
                place(_topTeamData.spritesTable[4], 437, 449);
                double angle = (degrees + (inside ? -0.01 : 0.01)) * (3.141592653589793 / 180);
                tickInput(MATCH_RIGHT, (RealisticInput){30000, sign * (int)round(30000 * tan(angle))});
                CHECK(_topTeamData.passToPlayerPtr == (inside ? _topTeamData.spritesTable[4] : NULL));
                CHECK(inside ? !_ballSprite.deltaY.raw : sign * _ballSprite.deltaY.raw > 0);
            }
        }
    }
    opts.pass_assist = REAL_PASS_DEFAULT;
    for (int tie = 0; tie <= 1; tie++) {
        startDrill(0);
        play(10, 0);
        play(2, MATCH_FIRE);
        Sprite *closer = _topTeamData.spritesTable[2], *farther = _topTeamData.spritesTable[4];
        place(closer, 277, tie ? 449 : 453);
        place(farther, 437, 449);
        place(_topTeamData.spritesTable[5], 260, 449); /* sent off */
        tick(MATCH_RIGHT);
        CHECK(_topTeamData.passToPlayerPtr == (tie ? closer : farther));
        CHECK(!_ballSprite.deltaY.raw && _ballSprite.speed == 1155 - 16);
    }

    startDrill(0);
    play(10, 0);
    play(2, MATCH_FIRE);
    tick(MATCH_UP | MATCH_RIGHT);
    CHECK(!_topTeamData.passingToPlayer && _ballSprite.deltaX.raw == -_ballSprite.deltaY.raw);
    /* Even a one-frame tap between team polls must reach the field. */
    startDrill(0);
    play(11, 0);
    tick(MATCH_FIRE);
    tick(MATCH_LEFT);
    CHECK(!Realistic_Owner() && _ballSprite.deltaX.raw < 0 && !_ballSprite.deltaY.raw);
    startDrill(0);
    opts.pass_assist = 0;
    play(10, 0);
    tick(MATCH_FIRE);
    tick(0);
    tick(MATCH_UP);
    CHECK(_ballSprite.deltaX.raw > 0 && !_ballSprite.deltaY.raw);

    /* The marker must also get around an unresponsive player's back. */
    startDrill(1);
    p->direction = 6;
    place(&_ballSprite, p->x.s.i - 3, p->y.s.i);
    play(40, 0);
    CHECK(Realistic_Owner() == p);
    int back = 40;
    while (back < 300 && Realistic_Owner() == p) {
        tick(0);
        back++;
    }
    printf("Shielded reception: %d frames, marker (%d,%d), ball (%d,%d)\n", back, q->x.s.i, q->y.s.i,
           _ballSprite.x.s.i, _ballSprite.y.s.i);
    CHECK(back < 300 && Realistic_Owner() == q);

    /* Repeated open-play sequences, both CPU sides with all 22 players.
     * Stop before a restart would require the menus, commentary or artwork. */
    int frames = 0, releases = 0, regains = 0;
    for (int round = 0; round < 24; round++) {
        startEleven(round);
        int lastSide = 0;
        for (int i = 0; i < 1200; i++) {
            Sprite *before = Realistic_Owner();
            tick(0);
            frames++;
            Sprite *after = Realistic_Owner();
            if (before && !after && _ballSprite.speed > 1200) releases++;
            if (after && lastSide && lastSide != after->teamNumber) regains++;
            if (after) {
                lastSide = after->teamNumber;
                CHECK(teams[lastSide - 1]->controlledPlayer == after);
                CHECK(teams[lastSide - 1]->playerHasBall);
                CHECK(!teams[2 - lastSide]->playerHasBall);
            }
            CHECK(!teams[0]->wonTheBallTimer && !teams[1]->wonTheBallTimer);
            if (_gameStatePl != ST_GAME_IN_PROGRESS || _ballSprite.x.s.i < 95 || _ballSprite.x.s.i > 575 ||
                _ballSprite.y.s.i < 240 || _ballSprite.y.s.i > 660)
                break;
        }
        StopAllPlayers();
        CHECK(!Realistic_Owner());
    }
    printf("11v11: %d frames, %d releases, %d changes of possession\n", frames, releases, regains);
    CHECK(frames >= 3000 && releases > 0 && regains > 0);

    /* Same input, opposite approaches. Keep the receiver still so that the
     * outcome depends on which side of his body the ball is on. */
    for (int rear = 0; rear <= 1; rear++) {
        startDrill(1);
        place(q, 300, 449);
        place(p, rear ? 280 : 320, 449);
        place(&_ballSprite, 303, 449);
        q->direction = 2;
        play(2, 0);
        CHECK(Realistic_Owner() == q);
        _bottomTeamData.resetControls = 1;
        int fouls = _topTeamData.teamStatsPtr->foulsConceded;
        tickInput((rear ? MATCH_RIGHT : MATCH_LEFT) | MATCH_FIRE, (RealisticInput){.shot = 1});
        CHECK(p->playerState == PL_TACKLING);
        for (int i = 0; i < 30 && Realistic_Live() && Realistic_Owner() == q; i++)
            tick(0);
        CHECK(!Realistic_Owner());
        CHECK(_topTeamData.teamStatsPtr->foulsConceded == fouls + rear);
        CHECK(rear ? !Realistic_Live() : _ballSprite.speed > 0);
    }

    failures += receptionTests();
    failures += movementTests();
    opts.pass_assist = REAL_PASS_DEFAULT;
    failures += supportTests();
    failures += commandTests();
    failures += defenseTests();
    failures += actionTests();

#if SDL_VERSION_ATLEAST(2, 0, 14) && !defined(SWOS_WASM_BUILD)
    /* Drive the real local match input path. The top team is P2, first
     * sharing a keyboard and one raw stick, then with its own mapped pad. */
    extern uint16_t _twoPlayers;
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    CHECK(SDL_Init(SDL_INIT_GAMECONTROLLER) == 0);
    int devices[2] = {-1, -1};
    opts.pass_assist = 0;
    for (int i = 0; i < 2; i++) {
        devices[i] = SDL_JoystickAttachVirtual(i ? SDL_JOYSTICK_TYPE_GAMECONTROLLER : SDL_JOYSTICK_TYPE_UNKNOWN,
                                               6, 16, 0);
        CHECK(devices[i] >= 0);
        if (devices[i] < 0) break;
        SDL_Event e = {.jdevice = {.type = SDL_JOYDEVICEADDED, .which = devices[i]}};
        InputSDL_HandleEvent(&e);
        SDL_Joystick *j = SDL_JoystickFromInstanceID(SDL_JoystickGetDeviceInstanceID(devices[i]));
        CHECK(j);
        if (!j) break;
        failures += movementPad(j);
        failures += commandPad(j);
        if (i == 1) failures += remapTests(j);
        failures += defensePad(j);
        for (int shot = 0; shot < 2; shot++) {
            startDrill(0);
            play(10, 0);
            _twoPlayers = 1;
            _topTeamData.playerNumber = 2;
            int y = i ? -3600 : 2100;
            SDL_JoystickSetVirtualAxis(j, 0, 30000);
            SDL_JoystickSetVirtualAxis(j, 1, y);
            for (int f = 0; f < (shot ? 9 : 3); f++) {
                SDL_JoystickSetVirtualButton(j, shot, f == 0);
                SDL_JoystickUpdate();
                RealisticInput drillInput;
                int bits = InputSDL_AnyPadControls(&drillInput);
                if (f <= 1) {
                    CHECK(drillInput.x == 30000 && drillInput.y == y);
                    CHECK(!!(bits & MATCH_FIRE) == (f == 0) && drillInput.shot == (shot && !f));
                }
                MatchStep_AdvanceClock();
                InputSDL_PostFrame();
                simulateFrame();
            }
            CHECK(!Realistic_Owner());
            if (shot)
                CHECK(_ballSprite.deltaZ.raw > 0 && !_topTeamData.passInProgress);
            else
                CHECK(_topTeamData.passInProgress && _ballSprite.deltaX.raw > 0 &&
                      fabs((double)_ballSprite.deltaY.raw / _ballSprite.deltaX.raw - y / 30000.) < 0.0001);
        }
        setStick(j, 0, 0, 0);
        if (i == 1) {
            SDL_Joystick *first = SDL_JoystickFromInstanceID(SDL_JoystickGetDeviceInstanceID(devices[0]));
            /* Simultaneous opposite input. Only the assigned pad's stick
             * and trigger should reach P2, then stop on unplug. */
            startDrill(0);
            play(14, 0);
            teams[0]->playerNumber = 2;
            setStick(first, 180, 100, 100);
            setStick(j, 20, 50, 0);
            for (int f = 0; f < 24; f++) {
                MatchStep_AdvanceClock();
                InputSDL_PostFrame();
                simulateFrame();
            }
            CHECK(p->deltaX.raw > 0 && p->deltaY.raw > 0 && !Realistic_Sprinting(p));
            setStick(first, 0, 0, 0);
            setStick(j, 0, 0, 75);
            SDL_JoystickSetVirtualButton(j, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 1);
            SDL_JoystickUpdate();
            RealisticInput input;
            CHECK(InputSDL_AnyPadControls(&input) == MATCH_RIGHT && !input.travel && input.trigger > 0.7);
            setCommands(j, REAL_LB, 1);
            for (int f = 0; f < 5; f++) padFrame();
            Sprite *called;
            CHECK(commandIs("TABELA", &called));
            defensePadState(j, 5, 1, 22000, 0);
            CHECK(InputSDL_AnyPadControls(&input) == MATCH_RIGHT && input.shoulders == REAL_RB && input.contain);
            e.jdevice.type = SDL_JOYDEVICEREMOVED;
            e.jdevice.which = SDL_JoystickInstanceID(j);
            CHECK(SDL_JoystickDetachVirtual(devices[i]) == 0);
            devices[i] = -1;
            InputSDL_HandleEvent(&e);
            CHECK(!InputSDL_AnyPadControls(&input) && !input.trigger && !input.travel &&
                  !input.contain && !input.shoulders && !input.rightX);
            for (int f = 0; f < 16; f++) {
                MatchStep_AdvanceClock();
                InputSDL_PostFrame();
                simulateFrame();
            }
            CHECK(!p->deltaX.raw && !p->deltaY.raw && !Realistic_Sprinting(p));
            CHECK(!Attack_Feedback(&called) && Realistic_Owner() == p && !teams[0]->passInProgress);
        }
    }
    _twoPlayers = 0;
    InputSDL_Shutdown();
    for (int i = 1; i >= 0; i--)
        if (devices[i] >= 0) SDL_JoystickDetachVirtual(devices[i]);

    /* Reuse the raw slot with a two-axis adapter and a digital hat. */
    int adapter = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_UNKNOWN, 2, 2, 1);
    CHECK(adapter >= 0);
    if (adapter >= 0) {
        SDL_Event e = {.jdevice = {.type = SDL_JOYDEVICEADDED, .which = adapter}};
        InputSDL_HandleEvent(&e);
        SDL_Joystick *j = SDL_JoystickFromInstanceID(SDL_JoystickGetDeviceInstanceID(adapter));
        CHECK(j && SDL_JoystickSetVirtualHat(j, 0, SDL_HAT_LEFTUP) == 0);
        SDL_JoystickUpdate();
        RealisticInput input;
        CHECK(InputSDL_AnyPadControls(&input) == (MATCH_LEFT | MATCH_UP));
        CHECK(!input.travel && !input.trigger);
        InputSDL_Shutdown();
        SDL_JoystickDetachVirtual(adapter);
    }
    SDL_Quit();
#elif defined(SWOS_WASM_BUILD)
    if (EM_ASM_INT({ return !!Module['testStick']; })) {
        CHECK(SDL_Init(SDL_INIT_GAMECONTROLLER) == 0);
        InputSDL_Init();
        failures += movementPad(NULL);
        if (EM_ASM_INT({ return !!Module['testDefense']; })) failures += defensePad(NULL);
        if (EM_ASM_INT({ return !!Module['testButtons']; })) failures += commandPad(NULL);
        InputSDL_Shutdown();
        SDL_Quit();
    }
#endif

    failures += cpuTests();
    failures += kickTests();
    failures += keeperTests();
    failures += viewTests();
    failures += offsideTests();
    failures += simulationTests();
    Gameplay_SetStyle(GAMEPLAY_AMIGA);
    startDrill(0);
    CHECK(!Realistic_Live());
    play(10, 0);
    play(10, MATCH_FIRE);
    CHECK(_topTeamData.normalFire && !_topTeamData.quickFire);
    printf("REALISTIC %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures != 0;
#undef CHECK
}

/* Standalone viewer. One logical pixel is one pitch unit. */
static SDL_Renderer *renderer;
enum { Ink = 0x102333, White = 0xf4faf5, Gold = 0xffda60, Mint = 0x7cf6c6 };
static void color(int rgb) { SDL_SetRenderDrawColor(renderer, rgb >> 16, rgb >> 8, rgb, 255); }
static void box(int x, int y, int w, int h, int rgb)
{
    SDL_Rect rect = {x, y, w, h};
    color(rgb);
    SDL_RenderFillRect(renderer, &rect);
}
static void pixel(void *ctx, int32_t x, int32_t y, int32_t ink)
{
    color(ink ? *(int *)ctx : Ink);
    SDL_RenderDrawPoint(renderer, x, y);
}
static void text(int x, int y, const char *str, int rgb) { Micro_Text(x, y, str, pixel, &rgb); }
static void passLinePixel(int x, int y)
{
    if (x > 10 && x < 350 && y > 29 && y < 249)
        SDL_RenderDrawPoint(renderer, x, y);
}
static void drawPlayer(const Sprite *p, int selected)
{
    int x = p->x.s.i - Left + 10, y = p->y.s.i - Top + 29;
    int blue = p->teamNumber == 1;
    int shirt = blue ? 0x40bfff : 0xff634c, trim = blue ? 0x144fbd : 0xb52a37;
    int skin = p->playerOrdinal & 1 ? 0xb56843 : 0xffc090;
    int stride = (p->deltaX.raw || p->deltaY.raw) ? ((_frameCount / 6) % 2 ? 1 : -1) : 0;
    int facing = (p->direction >= 1 && p->direction <= 3) - (p->direction >= 5);
    box(x - 4, y - 1, 11, 3, 0x175a45);
    if (p->playerState != PL_NORMAL) {
        box(x - 6, y - 3, 6, 4, White);
        box(x, y - 3, 6, 4, shirt);
        box(x + 6, y - 3, 3, 3, skin);
    } else {
        box(x - 3, y - 4, 2, 4, White);
        box(x + 1, y - 4, 2, 4, White);
        box(x - 3 + stride, y - 1, 3, 2, Ink);
        box(x + 1 - stride, y - 1, 3, 2, Ink);
        box(x - 3, y - 6, 6, 3, blue ? 0x1c3762 : White);
        box(x - 4, y - 10, 8, 5, trim);
        box(x - 3, y - 10, 6, 4, shirt);
        box(x - 5, y - 8 + stride, 2, 3, skin);
        box(x + 3, y - 8 - stride, 2, 3, skin);
        box(x - 2, y - 14, 4, 5, skin);
        box(x - 2 + facing, y - 12, 4, 2, skin);
        box(x - 2, y - 15, 4, p->direction == 0 ? 5 : 2, Ink);
        box(x - 3, y - 14, 6, 2, Ink);
    }
    if (selected) {
        int c = Realistic_Sprinting(p) ? Mint : Gold;
        for (int j = 0; j < 5; j++)
            box(x - 4 + j, y - 23 + j, 9 - 2 * j, 1, c);
        if (realOptions.indicators) {
            int shot;
            double charge = Real_Charge(teams[0], &shot);
            double energy = Real_Energy(p);
            int row = y > 60 ? y - 28 : y + 5;
            box(x - 8, row, 17, 3, Ink);
            box(x - 7, row + 1, (int)round(15 * energy), 1, energy < 0.25 ? 0xff634c : Mint);
            if (charge > 0) {
                box(x - 8, row - 4, 17, 4, Ink);
                box(x - 7, row - 3, (int)ceil(15 * charge), 2, shot ? Gold : White);
            }
        }
    }
}
enum { DrillPower, DrillAssist, DrillLine, DrillShot };

static void drawPassSettings(int selected)
{
    char label[32];
    const int power = g_arcadeOpts->pass_power, degrees = g_arcadeOpts->pass_assist;
    const int pos = Realistic_PassPowerOffset(power, 84);
    const int row = 102 + 23 * selected;
    const int powerInk = selected == DrillPower ? Gold : White;
    const int assistInk = selected == DrillAssist ? Gold : White;
    const int lineInk = selected == DrillLine ? Gold : White;
    box(78, 78, 204, 144, Ink);
    text(180 - Micro_Width("AJUSTES REALISTIC V2") / 2, 87, "AJUSTES REALISTIC V2", Mint);
    box(86, row, 188, 21, 0x203d50);
    box(86, row, 2, 21, Gold);
    text(94, 110, "FORCA DO PASSE", powerInk);
    box(156, 111, 84, 3, 0x476374);
    if (pos) box(156, 111, pos, 3, Mint);
    box(154 + pos, 108, 5, 9, powerInk);
    snprintf(label, sizeof label, "%d%%", power);
    text(266 - Micro_Width(label), 110, label, powerInk);
    text(94, 133, "ASSIST. DE PASSE", assistInk);
    if (degrees) snprintf(label, sizeof label, "+/- %d GRAUS", degrees);
    else snprintf(label, sizeof label, "DESLIGADA  /  MANUAL");
    text(266 - Micro_Width(label), 133, label, assistInk);
    text(94, 156, "LINHA DE MIRA", lineInk);
    const char *line = g_arcadeOpts->pass_line ? "LIGADA" : "DESLIGADA";
    text(266 - Micro_Width(line), 156, line, lineInk);
    int shotInk = selected == DrillShot ? Gold : White;
    text(94, 179, "ASSIST. DE CHUTE", shotInk);
    if (realOptions.shotAssist) snprintf(label, sizeof label, "+/- %d GRAUS", realOptions.shotAssist);
    else snprintf(label, sizeof label, "DESLIGADA  /  MANUAL");
    text(266 - Micro_Width(label), 179, label, shotInk);
    const char *help = "CIMA / BAIXO  SELECIONAR     ESQ / DIR  AJUSTAR";
    text(180 - Micro_Width(help) / 2, 204, help, Mint);
}

static void adjustPassSettings(int *selected, int keys)
{
    if (keys & MATCH_UP) {
        if (*selected > DrillPower) (*selected)--;
    } else if (keys & MATCH_DOWN) {
        if (*selected < DrillShot) (*selected)++;
    } else if (keys & (MATCH_LEFT | MATCH_RIGHT)) {
        int dir = keys & MATCH_LEFT ? -1 : 1;
        if (*selected == DrillPower) Settings_StepPassPower(g_arcadeOpts, g_arcadeIniPath, dir);
        else if (*selected == DrillAssist) Settings_StepPassAssist(g_arcadeOpts, g_arcadeIniPath, dir);
        else if (*selected == DrillShot) Settings_StepShotAssist(g_arcadeOpts, g_arcadeIniPath, dir);
        else Settings_TogglePassLine(g_arcadeOpts, g_arcadeIniPath);
    }
}

static void drawDrill(int pressure, int count, int best, const char *status, int hasPad, int paused, int passSetting)
{
    char label[80];
    color(Ink);
    SDL_RenderClear(renderer);
    for (int i = 0; i < 10; i++)
        box(10 + i * 34, 29, 34, 220, i % 2 ? 0x26855a : 0x298d60);
    color(0x97d9a9);
    SDL_Rect pitch = {10, 29, 341, 221};
    SDL_RenderDrawRect(renderer, &pitch);
    SDL_RenderDrawLine(renderer, 180, 29, 180, 249);
    for (int i = 0; i <= 40; i++) {
        int j = (int)(SDL_sqrt(1600 - i * i) + 0.5);
        for (int a = -1; a <= 1; a += 2)
            for (int b = -1; b <= 1; b += 2) {
                SDL_RenderDrawPoint(renderer, 180 + a * i, 139 + b * j);
                SDL_RenderDrawPoint(renderer, 180 + a * j, 139 + b * i);
            }
    }
    box(179, 138, 3, 3, 0x97d9a9);
    for (int t = 0; t < 2; t++)
        for (int i = 1; i < 11; i++) {
            Sprite *p = teams[t]->spritesTable[i];
            if (!p->sentAway)
                drawPlayer(p, !t && p == (teams[t]->passingToPlayer ? teams[t]->passToPlayerPtr
                                                                    : teams[t]->controlledPlayer));
        }
    int bx = _ballSprite.x.s.i - Left + 10, by = _ballSprite.y.s.i - Top + 29;
    box(bx - 2, by, 6, 2, 0x184536);
    by -= _ballSprite.z.s.i + 2;
    box(bx - 3, by - 2, 7, 5, Ink);
    box(bx - 2, by - 3, 5, 7, Ink);
    box(bx - 2, by - 1, 5, 3, White);
    box(bx - 1, by - 2, 3, 5, White);
    box(bx + 1, by, 1, 2, Ink);
    if (!paused) {
        color(White);
        Realistic_DrawPassLine(bx, by, passLinePixel);
    }
    text(10, 11, pressure ? "REALISTIC V2  /  4 X 3" : "REALISTIC V2  /  LIVRE", Mint);
    text(180 - Micro_Width(status) / 2, 11, status, Gold);
    snprintf(label, sizeof label, "PASSES  %02d    MELHOR  %02d", count, best);
    text(350 - Micro_Width(label), 11, label, White);
    Sprite *called;
    const char *cue = Attack_Feedback(&called);
    if (cue && called && !paused && called != teams[0]->controlledPlayer) {
        int x = called->x.s.i - Left + 10, y = called->y.s.i - Top + 29;
        for (int j = 0; j < 4; j++) {
            box(x - 4 + j, y - 25 + j, 2, 2, Mint);
            box(x + 3 - j, y - 25 + j, 2, 2, Mint);
        }
    }
    if (paused) drawPassSettings(passSetting);
    if (Realistic_Defending(1) && !paused) {
        if (hasPad) {
            text(10, 259, "LT   CONTER     RT   CORRER     A   BOTE     B   CARRINHO     RB   PRESSIONAR", White);
            text(10, 271, "LB OU ANALOGICO DIREITO   TROCAR     L3   MARCACAO     BACK   REINICIAR", Mint);
        } else {
            text(10, 259, "C   CONTER    SHIFT   CORRER    ESPACO   BOTE    X   CARRINHO    V   PRESSIONAR", White);
            text(10, 271, "Z OU I J K L   TROCAR      TAB   MARCACAO      R   REINICIAR      P   PAUSA", Mint);
        }
    } else if (hasPad) {
        text(10, 259, "A   PASSE    Y   PROFUNDIDADE    X   CRUZAR    B   CHUTE    LT   PROTEGER    RT   CORRER", White);
        text(10, 271, "LB   INFILTRAR    RB   APOIO    L3   MARCACAO    BACK   REINICIAR    START   AJUSTES", Mint);
    } else {
        text(10, 259, "SETAS / WASD    ESPACO   PASSE    G   PROFUNDIDADE    B   CRUZAR    X   CHUTE    C   PROTEGER", White);
        text(10, 271, "Z   INFILTRAR    V   APOIO    TAB   MARCACAO    R   REINICIAR    P   PAUSA / AJUSTES", Mint);
    }
    SDL_RenderPresent(renderer);
}

static int controls(void)
{
    const Uint8 *k = SDL_GetKeyboardState(NULL);
    return ((k[SDL_SCANCODE_UP] || k[SDL_SCANCODE_W]) ? MATCH_UP : 0) |
           ((k[SDL_SCANCODE_DOWN] || k[SDL_SCANCODE_S]) ? MATCH_DOWN : 0) |
           ((k[SDL_SCANCODE_LEFT] || k[SDL_SCANCODE_A]) ? MATCH_LEFT : 0) |
           ((k[SDL_SCANCODE_RIGHT] || k[SDL_SCANCODE_D]) ? MATCH_RIGHT : 0) |
           ((k[SDL_SCANCODE_SPACE] || k[SDL_SCANCODE_LCTRL] || k[SDL_SCANCODE_RETURN]) ? MATCH_FIRE : 0);
}

/* Latch short button presses just like keystrokes. Held actions and the
 * stick are sampled independently at each simulation step. */
static SDL_Keycode drillButton(int button)
{
    switch (button) {
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return SDLK_z;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return SDLK_v;
    case SDL_CONTROLLER_BUTTON_A: return SDLK_SPACE;
    case SDL_CONTROLLER_BUTTON_B: return SDLK_x;
    case SDL_CONTROLLER_BUTTON_START: return SDLK_p;
    case SDL_CONTROLLER_BUTTON_X: return SDLK_b;
    case SDL_CONTROLLER_BUTTON_BACK: return SDLK_r;
    case SDL_CONTROLLER_BUTTON_LEFTSTICK: return SDLK_TAB;
    case SDL_CONTROLLER_BUTTON_Y: return SDLK_g;
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return SDLK_UP;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return SDLK_DOWN;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return SDLK_LEFT;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return SDLK_RIGHT;
    default: return SDLK_UNKNOWN;
    }
}

static void drill(void)
{
    int pressure = 1, paused = 0, ended = 0, ready = 1, count = 0, best[2] = {0};
    int passSetting = DrillPower;
    int pending = 0, pendingShot = 0, pendingCommand = 0, lastPad = -1;
    int pendingCross = 0, pendingThrough = 0;
    Sprite *passer = NULL;
    startDrill(pressure);
    tick(0);
    Uint32 next = SDL_GetTicks();
    for (;;) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) return;
            if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_MINIMIZED) paused = 1;
#ifdef SWOS_WASM_BUILD
            if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_FOCUS_LOST && !ready)
                paused = 1;
#endif
            if (e.type == SDL_JOYDEVICEADDED || e.type == SDL_JOYDEVICEREMOVED) {
                InputSDL_HandleEvent(&e);
                continue;
            }
            SDL_Keycode k;
            if (e.type == SDL_CONTROLLERBUTTONDOWN && InputSDL_DrillDevice(e.cbutton.which))
                k = drillButton(InputSDL_DrillButton(e.cbutton.which, e.cbutton.button));
            else if (e.type == SDL_JOYBUTTONDOWN && InputSDL_DrillDevice(e.jbutton.which) &&
                     !SDL_GameControllerFromInstanceID(e.jbutton.which))
                k = drillButton(InputSDL_DrillButton(e.jbutton.which, e.jbutton.button));
            else if (e.type == SDL_KEYDOWN && !e.key.repeat)
                k = e.key.keysym.sym;
            else
                continue;
            if (k == SDLK_UNKNOWN) continue;
#ifdef SWOS_WASM_BUILD
            if (k == SDLK_ESCAPE || k == SDLK_f) continue;
#else
            if (k == SDLK_ESCAPE) return;
#endif
            if (k == SDLK_TAB || k == SDLK_r) {
                if (k == SDLK_TAB) pressure = !pressure;
                startDrill(pressure);
                tick(0);
                passer = NULL;
                ready = 1;
                pending = pendingCross = pendingThrough = pendingShot = pendingCommand = paused = ended = count = 0;
            } else if (k == SDLK_p) {
                paused = !paused;
                pending = pendingCross = pendingThrough = pendingShot = pendingCommand = 0;
                Realistic_CancelInput(1);
            } else if (paused && e.type == SDL_KEYDOWN) {
                if (k == SDLK_UP || k == SDLK_w) adjustPassSettings(&passSetting, MATCH_UP);
                if (k == SDLK_DOWN || k == SDLK_s) adjustPassSettings(&passSetting, MATCH_DOWN);
                if (k == SDLK_LEFT || k == SDLK_a) adjustPassSettings(&passSetting, MATCH_LEFT);
                if (k == SDLK_RIGHT || k == SDLK_d) adjustPassSettings(&passSetting, MATCH_RIGHT);
            } else if (!paused) {
                if (k == SDLK_SPACE || k == SDLK_LCTRL || k == SDLK_RETURN) pending |= MATCH_FIRE;
                if (k == SDLK_x) pendingShot = 1;
                if (k == SDLK_b) pendingCross = 1;
                if (k == SDLK_g) pendingThrough = 1;
                if (k == SDLK_z) pendingCommand |= REAL_LB;
                if (k == SDLK_v) pendingCommand |= REAL_RB;
                if (k == SDLK_UP || k == SDLK_w) pending |= MATCH_UP;
                if (k == SDLK_DOWN || k == SDLK_s) pending |= MATCH_DOWN;
                if (k == SDLK_LEFT || k == SDLK_a) pending |= MATCH_LEFT;
                if (k == SDLK_RIGHT || k == SDLK_d) pending |= MATCH_RIGHT;
            }
        }
        Uint32 now = SDL_GetTicks();
        if ((Sint32)(now - next) < 0) {
#ifdef SWOS_WASM_BUILD
            /* Yield to painting and keyboard events between simulation steps. */
            emscripten_sleep(next - now);
#else
            SDL_Delay(1);
#endif
            continue;
        }
        next = (now - next > 100 ? now : next) + 20;
        RealisticInput input;
        int pad = InputSDL_AnyPadControls(&input);
        int hasPad = pad >= 0;
        if (lastPad >= 0 && !hasPad && !ready && !ended) paused = 1;
        int pressed = pad > 0 ? pad & ~(lastPad > 0 ? lastPad : 0) : 0;
        if (paused) adjustPassSettings(&passSetting, pressed);
        /* A latched analog direction becomes a full digital step if the
         * stick returns to neutral before the next team poll. */
        if (paused || ended) {
            pending = pendingCross = pendingThrough = pendingShot = pendingCommand = 0;
            Realistic_CancelInput(1);
        } else if (input.travel) pending |= pressed & MATCH_FIRE;
        else pending |= pressed;
        lastPad = pad;
        InputSDL_RealisticKeys(&input, 1);
        input.shoulders |= pendingCommand;
        input.shot |= pendingShot;
        input.cross |= pendingCross;
        input.through |= pendingThrough;
        int keys = controls();
        input.pass |= !!(keys & MATCH_FIRE) || ((pending & MATCH_FIRE) && !input.shot);
        if (!paused && (pending || input.shot || input.through || input.cross || input.travel || input.shoulders)) ready = 0;
        if (!paused && !ended && !ready) {
            tickInput(keys | pending | (input.shot ? MATCH_FIRE : 0) | (hasPad ? pad : 0), input);
            /* Passes and shots have their own latch. Holding a tap through
             * the next poll would sample the stick again after release. */
            pendingCross = pendingThrough = pendingShot = pendingCommand = 0;
            pending &= ~MATCH_FIRE;
            if (_frameCount & 1) pending = 0;
            ended = _gameStatePl != ST_GAME_IN_PROGRESS || _ballSprite.x.s.i < Left ||
                    _ballSprite.x.s.i > Right || _ballSprite.y.s.i < Top || _ballSprite.y.s.i > Bottom;
        }
        Sprite *owner = Realistic_Owner();
        /* Count a completed blue pass even when the receiver plays it
         * first time and never spends a frame carrying the ball. */
        Sprite *kicker = _topTeamData.passingKickingPlayer;
        if (owner && owner->teamNumber == 2) {
            count = 0;
            passer = NULL;
        } else if (passer && ((owner && owner != passer) || (kicker && kicker != passer))) {
            if (++count > best[pressure]) best[pressure] = count;
            passer = NULL;
        }
        if (owner)
            passer = NULL;
        else if (_topTeamData.passInProgress && kicker)
            passer = kicker;
        static const char *const touches[] = {NULL, "AMORTECEU", "BOM DOMINIO", "SEGUNDO TOQUE",
                                              "ESCAPOU", "TOQUE LONGO"};
        const char *touch = touches[Realistic_LastTouch()];
        static const char *const kicks[] = {NULL, "PASSE", "PASSE FORTE", "PROFUNDIDADE", "BOLA ALTA",
            "CRUZAMENTO", "CRUZAMENTO RASTEIRO", "CHUTE", "COLOCADO", "CAVADINHA", "CHUTE FORTE", "RASTEIRO"};
        const char *kick = !owner && _lastTeamPlayed == teams[0] &&
                           (teams[0]->passInProgress || teams[0]->shooting)
                               ? kicks[Real_LastKick(teams[0])] : NULL;
        Sprite *called;
        const char *cue = Attack_Feedback(&called);
        const char *status = paused                       ? (hasPad ? "START   CONTINUAR" : "P   CONTINUAR")
                             : ended                      ? (hasPad ? "BACK   NOVA JOGADA" : "R   NOVA JOGADA")
                             : ready                      ? (hasPad ? "MOVA PARA INICIAR" : "SETAS PARA INICIAR")
                             : cue                        ? cue
                             : kick                       ? kick
                             : touch && _lastPlayerPlayed && _lastPlayerPlayed->teamNumber == 1 ? touch
                             : !owner                     ? "BOLA LIVRE"
                             : owner->teamNumber == 2     ? "RECUPERE A BOLA"
                             : input.contain              ? (input.trigger > 0.25 ? "CONDUCAO TECNICA" : "PROTECAO")
                             : Realistic_Sprinting(owner) ? "ARRANCADA"
                             : owner->isMoving            ? "CONDUCAO"
                                                          : "DOMINIO";
        drawDrill(pressure, count, best[pressure], status, hasPad, paused, passSetting);
    }
}

int Realistic_Training(int test)
{
    Gameplay_SetStyle(GAMEPLAY_REALISTIC);
    if (test) return selftest();
    SDL_Window *w = NULL;
    if (SDL_Init(SDL_INIT_VIDEO) == 0) {
#ifdef SWOS_WASM_BUILD
        /* CSS handles scaling. A software canvas also works without WebGL. */
        w = SDL_CreateWindow("OpenSWOS  /  Treino de posse", 0, 0, 360, 286, 0);
        if (w) renderer = SDL_CreateRenderer(w, -1, SDL_RENDERER_SOFTWARE);
#else
        w = SDL_CreateWindow("OpenSWOS  /  Treino de posse", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                             1080, 858, SDL_WINDOW_RESIZABLE);
        if (w) renderer = SDL_CreateRenderer(w, -1, 0);
#endif
    }
    if (renderer) {
        SDL_RenderSetLogicalSize(renderer, 360, 286);
        int padsAvailable = 1;
#ifdef SWOS_WASM_BUILD
        padsAvailable = EM_ASM_INT({
            try { return navigator.getGamepads && navigator.getGamepads() ? 1 : 0; }
            catch (error) { return 0; }
        });
#endif
        if (padsAvailable && SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) == 0)
            InputSDL_Init();
        drill();
        InputSDL_Shutdown();
        SDL_DestroyRenderer(renderer);
    } else {
        fprintf(stderr, "Training: %s\n", SDL_GetError());
    }
    if (w) SDL_DestroyWindow(w);
    SDL_Quit();
    return renderer ? 0 : 1;
}
#endif
