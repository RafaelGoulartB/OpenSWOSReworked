/* Asset-free CPU match. Keep the engine's restart state machine, swapping
 * ends, referee, scorer and clock. Only the presentation is left out. */
#include "game_state.h"
#include "game_timers.h"
#include "player_looks.h"
#include "realistic_v2.h"
#include "referee.h"

extern uint8_t *_spriteGraphicsPtr, _gameTime[4], _seed, _randXorIndex, _randXorKey;
extern uint16_t _gameState, _halfNumber, _teamStarting, _pl1Tactics, _pl2Tactics;
extern uint16_t _timeDelta, _gameSeconds, _endGameCounter, _breakCameraMode, _initialKickWriteOnlyTicks;
extern uint16_t _statsTeam1Goals, _statsTeam2Goals, _team1TotalGoals, _team2TotalGoals;
extern uint16_t _team1GoalsDigit1, _team1GoalsDigit2, _team2GoalsDigit1, _team2GoalsDigit2;
extern uint16_t _pitchNumberAndType;
extern int16_t _gsFramesPerGameSecond;
extern Sprite _team1ScorerSprite[], _team2ScorerSprite[];
extern TeamGame _topTeamInGame, _bottomTeamInGame;
extern TeamGeneralInfo *_lastTeamPlayedBeforeBreak;

enum { SimHz = 50 };
typedef struct {
    int carries, held, pressured, waiting, options;
    int sequences, losses, tackles, interceptions, shots[K_LOW + 1], untargeted;
    int attempts[3], completed[3], unfinished;
    double distance;
} SimTeam;

typedef struct {
    SimTeam team[2]; /* by teamNumber, independent of the end defended */
    Sprite *owner, *passer;
    int sequence, band, age, pressed;
    int live, elapsed, dead, restartWait, longestBreak, restarts[ST_THROW_IN_BACK_LEFT + 1];
    int still, stalls, longestStill, loose, longestLoose, longestCarry;
    int halftime[2], halves;
    uint8_t *graphics;
} SimMatch;

static SimMatch *sim;

static void simControl(Sprite *p)
{
    int number = p->teamNumber;
    if (sim->passer) {
        int from = sim->passer->teamNumber;
        if (number != from)
            sim->team[number - 1].interceptions++;
        else if (p != sim->passer)
            sim->team[from - 1].completed[sim->band]++;
        sim->passer = NULL;
    }
    if (sim->sequence != number) {
        if (sim->sequence) sim->team[sim->sequence - 1].losses++;
        if (p->playerOrdinal == 1) return; /* a keeper catch stops play */
        sim->team[number - 1].sequences++;
        sim->sequence = number;
    }
}

/* Observe releases in the engine, including a first-time ball that never
 * has a carrier at the end of a frame. No inference from speed or height. */
void Real_SimKick(TeamGeneralInfo *team, Sprite *p, enum RealKind kind, Sprite *target)
{
    if (!sim || kind == K_NONE) return;
    SimTeam *stats = &sim->team[team->teamNumber - 1];
    simControl(p);
    if (kind >= K_SHOT) {
        stats->shots[kind]++;
        sim->sequence = 0;
    } else if (!target) {
        stats->untargeted++;
    } else {
        double d = hypot(target->x.raw - _ballSprite.x.raw, target->y.raw - _ballSprite.y.raw) / 65536.;
        sim->band = d < 70 ? 0 : d < 130 ? 1 : 2;
        stats->attempts[sim->band]++;
        sim->passer = p;
    }
}

void Real_SimTackle(TeamGeneralInfo *team)
{
    if (sim) sim->team[team->teamNumber - 1].tackles++;
}

static void simPossession(Sprite *p)
{
    if (!p) {
        sim->owner = NULL;
        if (++sim->loose > sim->longestLoose) sim->longestLoose = sim->loose;
        return;
    }
    sim->loose = 0;
    simControl(p);
    SimTeam *stats = &sim->team[p->teamNumber - 1];
    if (sim->owner != p) {
        sim->owner = p;
        sim->age = sim->pressed = 0;
        stats->carries++;
    }
    TeamGeneralInfo *team = teams[0]->teamNumber == p->teamNumber ? teams[0] : teams[1];
    for (int i = 0; i < 11; i++) {
        Sprite *q = team->opponentsTeam->spritesTable[i];
        if (!sim->pressed && !q->sentAway && q->playerState == PL_NORMAL &&
            hypot(q->x.raw - p->x.raw, q->y.raw - p->y.raw) < 24 * 65536.) {
            sim->pressed = 1;
            stats->pressured++;
            stats->waiting += sim->age;
        }
        Sprite *mate = team->spritesTable[i];
        if (i && mate != p && !mate->sentAway && mate->playerState == PL_NORMAL && openLane(team, mate))
            stats->options++;
    }
    stats->held++;
    if (++sim->age > sim->longestCarry) sim->longestCarry = sim->age;
}

/* The scorer writes text into eight sprite rows. Empty headers with no
 * scanlines suffice for those and the clock. The legacy diving keeper
 * also reads the width of his animation frame for the penalty hit test. */
static void simGraphics(void)
{
    static uint8_t scratch[16];
    static SpriteGraphics blank = {.pixWidth = 16, .sprData = scratch}, row = {.pixWidth = 1024};
    static SpriteGraphics *table[SPRITE_TABLE_SLOTS];
    for (int i = 0; i < SPRITE_TABLE_SLOTS; i++) table[i] = &blank;
    for (int i = 0; i < 8; i++) {
        table[_team1ScorerSprite[i].imageIndex] = &row;
        table[_team2ScorerSprite[i].imageIndex] = &row;
    }
    _spriteGraphicsPtr = (uint8_t *)table;
}

static void simStart(SimMatch *match)
{
    static const int pos[] = {POS_GOALKEEPER, POS_LEFT_BACK, POS_DEFENDER, POS_DEFENDER, POS_RIGHT_BACK,
                              POS_LEFT_WING, POS_MIDFIELDER, POS_MIDFIELDER, POS_RIGHT_WING,
                              POS_ATTACKER, POS_ATTACKER};
    *match = (SimMatch){.graphics = _spriteGraphicsPtr};
    simGraphics();
    _seed = _randXorIndex = _randXorKey = 0;
    startEleven(0);
    _trainingGame = _topTeamPlayerNo = _bottomTeamPlayerNo = 0;
    _pl1Tactics = _pl2Tactics = TACTIC_DEFAULT; /* 4-4-2 */
    _teamStarting = 1;
    _pitchNumberAndType = 4; /* normal */
    ApplyPitchPaletteAndFactors();
    for (int t = 0; t < 2; t++) {
        *teams[t]->teamStatsPtr = (TeamStatisticsData){0};
        for (int i = 0; i < 11; i++) {
            PlayerInfo *p = &squads[t].players[i];
            p->position = pos[i];
            p->playerIndex = i;
            p->shirtNumber = i + 1;
            p->heading = p->finishing = 4;
        }
    }
    /* The clock and scorer also look these up directly by address. */
    _topTeamInGame = squads[0];
    _bottomTeamInGame = squads[1];
    _topTeamPtr = &_topTeamInGame;
    _bottomTeamPtr = &_bottomTeamInGame;
    _statsTeam1Goals = _statsTeam2Goals = _team1TotalGoals = _team2TotalGoals = 0;
    _team1GoalsDigit1 = _team1GoalsDigit2 = _team2GoalsDigit1 = _team2GoalsDigit2 = 0;
    _initialKickWriteOnlyTicks = 0;
    ResetResultSprites();
    ResetTime();
    StartingMatch();
    _timeDelta = _gsFramesPerGameSecond;
    sim = match;
}

static void simEnd(void)
{
    _spriteGraphicsPtr = sim->graphics;
    sim = NULL;
    Realistic_Stop();
}

static int simStep(void)
{
    int live = _gameStatePl == ST_GAME_IN_PROGRESS;
    int state = _gameState;
    int x = _ballSprite.x.s.i, y = _ballSprite.y.s.i;
    int32_t coords[2][11][2];
    if (live) {
        for (int t = 0; t < 2; t++)
            for (int i = 0; i < 11; i++) {
                Sprite *p = teams[t]->spritesTable[i];
                coords[t][i][0] = p->x.raw;
                coords[t][i][1] = p->y.raw;
            }
    }

    tick(0);
    UpdateReferee();
    InjuryUpdateTickGuard();
    sim->elapsed++;
    if (!live) {
        /* Bound the wait even if the ref or a runner never becomes ready. */
        if (++sim->dead >= 60 * SimHz) return 0;
        if (state <= ST_THROW_IN_BACK_LEFT && ++sim->restartWait > sim->longestBreak)
            sim->longestBreak = sim->restartWait;
        if (_gameStatePl == ST_GAME_IN_PROGRESS) {
            if (state <= ST_THROW_IN_BACK_LEFT) sim->restarts[state]++;
            if (!Realistic_Live()) return 0;
            sim->dead = sim->restartWait = 0;
        }
        return 1;
    }

    sim->live++;
    for (int t = 0; t < 2; t++) {
        SimTeam *stats = &sim->team[teams[t]->teamNumber - 1];
        for (int i = 0; i < 11; i++) {
            Sprite *p = teams[t]->spritesTable[i];
            if (!p->sentAway)
                stats->distance += hypot(p->x.raw - coords[t][i][0], p->y.raw - coords[t][i][1]) / 65536.;
        }
    }
    if (_gameStatePl != ST_GAME_IN_PROGRESS) {
        if (_gameState == ST_KEEPER_HOLDS_BALL)
            simControl(_lastTeamPlayedBeforeBreak->spritesTable[0]);
        sim->owner = sim->passer = NULL;
        sim->sequence = sim->still = sim->loose = 0;
    } else {
        simPossession(Realistic_Owner());
        if (x != _ballSprite.x.s.i || y != _ballSprite.y.s.i) sim->still = 0;
        else if (++sim->still == 5 * SimHz) sim->stalls++;
        if (sim->still > sim->longestStill) sim->longestStill = sim->still;
    }
    return 1;
}

/* Advance the normal BCD clock by whole match seconds. Integer division
 * maps even a one-second sample onto two equal halves without drift.
 * End exactly on the requested frame budget instead of extending an
 * attack. The engine still blows both whistles and runs the interval. */
static int simPlay(SimMatch *match, int seconds)
{
    simStart(match);
    int clock = 0, frames = seconds * SimHz;
    for (int half = 1; half <= 2; half++) {
        for (;;) {
            if (_gameStatePl == ST_GAME_IN_PROGRESS) {
                int due = sim->live * 5400 / frames;
                while (clock < due) {
                    UpdateTime();
                    clock++;
                }
                if (sim->live == half * frames / 2) break;
            }
            if (!simStep()) goto done;
        }
        if (sim->passer) {
            SimTeam *stats = &sim->team[sim->passer->teamNumber - 1];
            stats->attempts[sim->band]--;
            stats->unfinished++;
        }
        sim->owner = sim->passer = NULL;
        sim->sequence = sim->still = sim->loose = 0;
        _endGameCounter = 0;
        UpdateTime();
        if (_gameState != (half == 1 ? ST_FIRST_HALF_ENDED : ST_GAME_ENDED)) goto done;
        if (half == 1) {
            sim->halftime[0] = _statsTeam1Goals;
            sim->halftime[1] = _statsTeam2Goals;
        }
        sim->halves++;
    }
done:
    simEnd();
    return match->halves == 2;
}

static void simMean(const char *label, double total, int samples, const char *unit)
{
    printf("  %s=", label);
    if (samples) printf("%.2f%s", total / samples, unit);
    else printf("n/a");
}

static void simReportTeam(const SimTeam *s, int number)
{
    const char *bands[] = {"<70", "70-129", "130+"};
    int completed = 0, shots = 0;
    printf("CPU %d  possessions=%d", number, s->carries);
    simMean("mean_hold", s->held / (double)SimHz, s->carries, "s");
    printf("  sequences=%d", s->sequences);
    for (int i = 0; i < 3; i++) completed += s->completed[i];
    simMean("completed_per_sequence", completed, s->sequences, "");
    printf("\n  passes");
    for (int i = 0; i < 3; i++) {
        printf("  %s=%d/%d", bands[i], s->completed[i], s->attempts[i]);
        if (s->attempts[i]) printf(" (%.1f%%)", 100. * s->completed[i] / s->attempts[i]);
    }
    printf("  unfinished=%d  untargeted=%d\n", s->unfinished, s->untargeted);
    for (int i = K_SHOT; i <= K_LOW; i++) shots += s->shots[i];
    printf("  shots=%d (normal=%d placed=%d chip=%d power=%d low=%d)\n", shots, s->shots[K_SHOT],
           s->shots[K_PLACED], s->shots[K_CHIP], s->shots[K_POWER], s->shots[K_LOW]);
    printf("  tackles_won=%d  turnovers=%d  distance=%.1fu (%.1fu/player)\n",
           s->tackles, s->losses, s->distance, s->distance / 11);
    printf("  estimates  interceptions=%d", s->interceptions);
    simMean("time_to_pressure", s->waiting / (double)SimHz, s->pressured, "s");
    printf(" (%d/%d)", s->pressured, s->carries);
    simMean("open_options", s->options, s->held, "");
    printf("\n");
}

int Realistic_Simulate(int seconds)
{
    if (seconds < 1 || seconds > 5400) return 2;
    SimMatch match;
    Gameplay_SetStyle(GAMEPLAY_REALISTIC);
    int ok = simPlay(&match, seconds);
    const int *r = match.restarts;
    int throws = 0, freeKicks = 0;
    for (int i = ST_THROW_IN_FORWARD_RIGHT; i <= ST_THROW_IN_BACK_LEFT; i++) throws += r[i];
    for (int i = ST_FREE_KICK_LEFT1; i <= ST_FOUL; i++) freeKicks += r[i];
    printf("REALISTIC CPU 11v11  synthetic 4-4-2  50 Hz  two equal halves  no added time\n");
    printf("  styles=%d/%d  offside=%s\n", realOptions.plan[0].style, realOptions.plan[1].style,
           realOptions.offside ? "on" : "off");
    printf("  %s %d%d:%02d  score=%d-%d", ok ? "FT" : "INCOMPLETE", _gameTime[2], _gameTime[3],
           _gameSeconds < 60 ? _gameSeconds : 0, _statsTeam1Goals, _statsTeam2Goals);
    if (match.halves) printf("  HT=%d-%d", match.halftime[0], match.halftime[1]);
    printf("  live=%.2fs  stopped=%.2fs\n", match.live / (double)SimHz, (match.elapsed - match.live) / (double)SimHz);
    printf("  restarts  kickoffs=%d  throws=%d  goal_kicks=%d  corners=%d  keeper_releases=%d"
           "  free_kicks=%d  penalties=%d\n", r[ST_PLAYERS_TO_INITIAL_POSITIONS], throws,
           r[ST_GOAL_OUT_LEFT] + r[ST_GOAL_OUT_RIGHT], r[ST_CORNER_LEFT] + r[ST_CORNER_RIGHT],
           r[ST_KEEPER_HOLDS_BALL], freeKicks, r[ST_PENALTY]);
    for (int i = 0; i < 2; i++) simReportTeam(&match.team[i], i + 1);
    printf("Stall checks  ball_static_5s=%d  max_static=%.2fs  max_without_carrier=%.2fs"
           "  max_hold=%.2fs  max_restart=%.2fs  CPU_timeouts=%d\n", match.stalls,
           match.longestStill / (double)SimHz, match.longestLoose / (double)SimHz,
           match.longestCarry / (double)SimHz, match.longestBreak / (double)SimHz, _initialKickWriteOnlyTicks);
    printf("Live play only. All 22 players stay visible to the CPU. Distances use pitch units.\n"
           "Possession is continuous outfield control. Static ball means unchanged integer X and Y.\n"
           "Sequences include zero passes and end on a shot, stoppage or change of control (turnover).\n"
           "Shots and passes use REALISTIC releases only (no headers or set pieces). Range is to target at release.\n"
           "A teammate taking next control completes a pass. Passes in flight at the whistle are excluded.\n"
           "Estimates use next opposing control for interceptions and open lanes per held frame (30-125u, 10u clearance).\n"
           "Pressure uses the first opponent within 24u, averaged over pressured possessions. Legacy dive width assumed 16u.\n");
    if (!ok)
        fprintf(stderr, "REALISTIC simulation stopped at frame %d, state %d/%d, break %d, ball (%d,%d)\n",
                match.elapsed, _gameState, _gameStatePl, _breakCameraMode, _ballSprite.x.s.i, _ballSprite.y.s.i);
    return !ok;
}

static int simWaitForPlay(void)
{
    while (_gameStatePl != ST_GAME_IN_PROGRESS)
        if (!simStep()) return 0;
    return 1;
}

static int simulationTests(void)
{
    int failures = 0;
    SimMatch match;
    /* Deliberately cross each boundary in this test only. Both the call
     * and the subsequent restart must come from the match engine. */
    static const int cases[][4] = {
        {80, 449, ST_THROW_IN_CENTER_RIGHT, 0}, {420, 128, ST_CORNER_RIGHT, 0},
        {420, 128, ST_GOAL_OUT_LEFT, 1}, {336, 770, ST_PLAYERS_TO_INITIAL_POSITIONS, 0}
    };
    simStart(&match);
    CHECK(simWaitForPlay());
    for (unsigned i = 0; !failures && i < sizeof cases / sizeof *cases; i++) {
        int state = cases[i][2], t = cases[i][3];
        int before = match.restarts[state];
        _lastTeamPlayed = teams[t];
        _lastPlayerPlayed = teams[t]->spritesTable[9];
        SetBallPosition(cases[i][0], cases[i][1]);
        CheckIfBallOutOfPlay();
        CHECK(_gameState == state && _lastTeamPlayedBeforeBreak == teams[!t]);
        CHECK(simWaitForPlay() && match.restarts[state] == before + 1);
    }
    CHECK(_statsTeam1Goals == 1 && !_statsTeam2Goals);

    /* A teammate can take a pass first time. Resolve the previous
     * attempt before replacing it, and attribute the interception once. */
    Sprite *a = teams[0]->spritesTable[6], *b = teams[0]->spritesTable[7];
    place(&_ballSprite, 336, 449);
    place(a, 296, 449);
    place(b, 486, 449);
    Real_SimKick(teams[0], a, K_LOFT, b);
    Real_SimKick(teams[0], b, K_GROUND, a);
    simControl(teams[1]->spritesTable[2]);
    simControl(teams[1]->spritesTable[2]);
    CHECK(match.team[0].attempts[2] == 1 && match.team[0].completed[2] == 1);
    CHECK(match.team[0].attempts[0] == 1 && !match.team[0].completed[0]);
    CHECK(match.team[0].losses == 1 && match.team[1].interceptions == 1);
    simEnd();

    /* No injected events, inputs or artificial restarts. */
    CHECK(simPlay(&match, 60));
    CHECK(match.live == 60 * SimHz && _halfNumber == 2 && teams[0]->teamNumber == 2);
    CHECK(_gameTime[2] == 9 && !_gameTime[3] && _gameState == ST_GAME_ENDED);
    CHECK(match.restarts[ST_PLAYERS_TO_INITIAL_POSITIONS] == 2 + _statsTeam1Goals + _statsTeam2Goals);
    CHECK(!_initialKickWriteOnlyTicks && !match.stalls);
    int attempts = 0;
    for (int t = 0; t < 2; t++) {
        SimTeam *stats = &match.team[t];
        CHECK(stats->distance > 0 && stats->pressured <= stats->carries);
        for (int i = 0; i < 3; i++) {
            CHECK(stats->completed[i] <= stats->attempts[i]);
            attempts += stats->attempts[i];
        }
    }
    CHECK(attempts > 0);
    printf("CPU match and restarts: %s\n", failures ? "FAIL" : "PASS");
    return failures;
}
