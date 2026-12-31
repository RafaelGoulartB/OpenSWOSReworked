#ifdef SWOS_SDL_BUILD
#include "realistic_options.h"

/* The simulator and self-tests can start before Settings_Load. The classic
 * zoom also works on renderers that cannot draw a larger viewport. */
#define NEUTRAL_PLAN { .line = 2, .pressure = 2, .compact = 2, .width = 2, \
                       .tempo = 2, .runs = 2, .freedom = 2, .transition = 2 }
#define REAL_DEFAULTS { .shotAssist = 6, .radar = 1, .indicators = 1, .lead = 1, \
                        .plan = { NEUTRAL_PLAN, NEUTRAL_PLAN } }
const RealOptions realDefaults = REAL_DEFAULTS;
RealOptions realOptions = REAL_DEFAULTS;

/* The top and bottom structures exchange teams at half-time. */
RealPlan *Real_Plan(TeamGeneralInfo *team)
{
    return &realOptions.plan[team->teamNumber == 2];
}

const int realFieldMax[] = {
    [REAL_BOOL] = 1, [REAL_DEGREES] = 12, [REAL_ZOOM] = 2, [REAL_STYLE] = STYLE_WIDE,
    [REAL_SHAPE] = TACTIC_DEFEND + 1, [REAL_LEVEL] = 4, [REAL_ORDER] = ORDER_MARK
};

const RealField realMatchFields[] = {
    { "shot_assist", "SHOT ASSIST", REAL_DEGREES, offsetof(RealOptions, shotAssist) },
    { "offside", "OFFSIDE", REAL_BOOL, offsetof(RealOptions, offside) },
    { "zoom", "CAMERA ZOOM", REAL_ZOOM, offsetof(RealOptions, zoom) },
    { "lead", "CAMERA LEAD", REAL_BOOL, offsetof(RealOptions, lead),
      "LOOK AHEAD IN THE DIRECTION OF PLAY" },
    { "radar", "RADAR", REAL_BOOL, offsetof(RealOptions, radar) },
    { "indicators", "PLAYER INDICATORS", REAL_BOOL, offsetof(RealOptions, indicators),
      "ENERGY, KICK POWER AND NEXT DEFENDER" }
};

const RealField realPlanFields[] = {
    { "style", "PLAY STYLE", REAL_STYLE, offsetof(RealPlan, style), "AUTO USES YOUR TEAM TACTIC" },
    { "attack_shape", "WITH THE BALL", REAL_SHAPE, offsetof(RealPlan, attackShape),
      "TEAM TACTIC FOLLOWS YOUR FORMATION" },
    { "defense_shape", "WITHOUT THE BALL", REAL_SHAPE, offsetof(RealPlan, defenseShape),
      "TEAM TACTIC FOLLOWS YOUR FORMATION" },
    { "line", "DEFENSIVE LINE", REAL_LEVEL, offsetof(RealPlan, line) },
    { "pressure", "PRESSURE", REAL_LEVEL, offsetof(RealPlan, pressure) },
    { "compact", "COMPACTNESS", REAL_LEVEL, offsetof(RealPlan, compact) },
    { "width", "WIDTH", REAL_LEVEL, offsetof(RealPlan, width) },
    { "tempo", "TEMPO", REAL_LEVEL, offsetof(RealPlan, tempo) },
    { "runs", "FORWARD RUNS", REAL_LEVEL, offsetof(RealPlan, runs) },
    { "freedom", "FREEDOM", REAL_LEVEL, offsetof(RealPlan, freedom) },
    { "transition", "TRANSITION", REAL_LEVEL, offsetof(RealPlan, transition) }
};

#define POSITION(n) { "order" #n, "POSITION " #n, REAL_ORDER, offsetof(RealPlan, order[(n) - 1]) }
const RealField realOrderFields[] = {
    POSITION(2), POSITION(3), POSITION(4), POSITION(5), POSITION(6),
    POSITION(7), POSITION(8), POSITION(9), POSITION(10), POSITION(11)
};
#endif
