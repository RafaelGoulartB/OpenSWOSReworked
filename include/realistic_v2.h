/* Offline REALISTIC only. No extra fields in saves, sprites or network inputs. */
#ifndef SWOS_REALISTIC_V2_H
#define SWOS_REALISTIC_V2_H
#include "realistic.h"

typedef struct {
    /* Attributes use the original 0..7 range. */
    int shortPass, longPass, control, dribble, finish, crossing, tackle;
    int accel, speed, agility, strength, balance, stamina, jump;
    int vision, anticipation, positioning, decisions, composure, aggression, focus;
    int leftFoot, specialist, playmaker, targetMan, interceptor;
} RealSkills;
RealSkills Real_Skills(TeamGeneralInfo *team, Sprite *p);

enum RealStyle { STYLE_AUTO, STYLE_POSSESSION, STYLE_COUNTER, STYLE_DIRECT, STYLE_PRESS, STYLE_LOW, STYLE_WIDE };
enum RealOrder { ORDER_AUTO, ORDER_HOLD, ORDER_SUPPORT, ORDER_RUN, ORDER_WIDE, ORDER_MARK };
typedef struct {
    int style, attackShape, defenseShape; /* Shape 0 follows team, 1..12 selects tactic index + 1. */
    int line, pressure, compact, width, tempo, runs, freedom, transition; /* 0..4, neutral 2 */
    int order[11]; /* indexed by playerOrdinal - 1 */
} RealPlan;
typedef struct {
    int shotAssist; /* degrees, zero means manual */
    int offside, zoom, radar, indicators, lead; /* zoom 0 classic, 1 wide, 2 wider */
    RealPlan plan[2];
} RealOptions;
extern RealOptions realOptions;
int Realistic_Enabled(void);
RealPlan *Real_Plan(TeamGeneralInfo *team);

enum RealKind {
    K_NONE, K_GROUND, K_DRIVEN, K_THROUGH, K_LOFT, K_CROSS, K_LOW_CROSS,
    K_SHOT, K_PLACED, K_CHIP, K_POWER, K_LOW
};
typedef struct {
    enum RealKind kind;
    double x, y;   /* direction, not a location */
    int ticks;     /* 1..15 team ticks */
    Sprite *target; /* optional explicit CPU receiver */
} RealKick;
enum RealKind Real_LastKick(TeamGeneralInfo *team);
void Real_SimKick(TeamGeneralInfo *team, Sprite *p, enum RealKind kind, Sprite *target);
void Real_SimTackle(TeamGeneralInfo *team);
typedef struct {
    double x, y; /* unit launch vector */
    int speed, dz; /* speed units and deltaZ.raw */
    Sprite *target;
} RealLaunch;

RealKick Real_Decide(TeamGeneralInfo *team, Sprite *p, int age, int *direction);
void Real_Shape(TeamGeneralInfo *team, Sprite *p, int attacking);
int Real_Style(TeamGeneralInfo *team);
RealLaunch Real_Ballistics(TeamGeneralInfo *team, Sprite *p, RealKick kick);
double Real_Energy(const Sprite *p); /* 0..1 */
double Real_Charge(TeamGeneralInfo *team, int *shot); /* 0..1 */
Sprite *Real_NextDefender(TeamGeneralInfo *team);
#endif
