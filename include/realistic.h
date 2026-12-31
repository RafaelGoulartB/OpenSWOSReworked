/* Optional, offline match rules. Keep the original packed simulation structs intact. */
#ifndef SWOS_REALISTIC_H
#define SWOS_REALISTIC_H
#include "game_types.h"

/* Extra local controls never enter MatchPlayerInput or the replay/netplay wire format. */
typedef struct {
    int32_t x, y;
    int shot;
    double travel, trigger; /* 0..1 after calibration. Zero travel leaves the D-pad available. */
    int shoulders, device; /* Local action bits and SDL instance + 1, or zero. */
    int contain, rush;
    int32_t rightX, rightY;
    int pass, through, cross; /* Separate physical buttons for feints and combinations. */
} RealisticInput;

enum { REAL_LB = 1, REAL_RB = 2 };

enum { REAL_PASS_DEFAULT = 8, REAL_PASS_MAX_TICKS = 15 };
enum { REAL_PASS_POWER_MIN = 80, REAL_PASS_POWER_DEFAULT = 110, REAL_PASS_POWER_MAX = 140,
       REAL_PASS_POWER_STEP = 5 };
static inline int Realistic_PassPowerOffset(int percent, int width)
{
    return (percent - REAL_PASS_POWER_MIN) * width / (REAL_PASS_POWER_MAX - REAL_PASS_POWER_MIN);
}

void Realistic_Sample(int player, RealisticInput input, int controls);
void Realistic_CancelInput(int player);
int Realistic_Defending(int player);
Sprite *Realistic_Defender(TeamGeneralInfo *team);
int Realistic_WasRushing(TeamGeneralInfo *team);
int Realistic_Rush(TeamGeneralInfo *team, Sprite *keeper);
int Realistic_Fire(TeamGeneralInfo *team, int16_t *counter);
int Realistic_Pass(TeamGeneralInfo *team, Sprite *player);
int Realistic_Shot(TeamGeneralInfo *team, Sprite *player);
void Realistic_LeadReceiver(TeamGeneralInfo *team);
int Realistic_PassMotion(Sprite *ball, int32_t *dx, int32_t *dy);
void Realistic_GroundMotion(Sprite *ball);

enum { REAL_TOUCH_NONE, REAL_TOUCH_CLOSE, REAL_TOUCH_GOOD, REAL_TOUCH_SECOND,
       REAL_TOUCH_LOOSE, REAL_TOUCH_HEAVY };
int Realistic_LastTouch(void);

#if defined(SWOS_SDL_BUILD) && !defined(SWOS_DET_PROBE)
void Realistic_DrawPassLine(int bx, int by, void (*dot)(int, int));
int Realistic_Training(int test);
int Realistic_Simulate(int seconds);
void Realistic_Begin(void);
void Realistic_Stop(void);
int Realistic_Live(void);
#else
#define Realistic_Begin() ((void)0)
#define Realistic_Stop() ((void)0)
#define Realistic_Live() 0
#endif

void Realistic_Prepare(TeamGeneralInfo *team);
int Realistic_AI(TeamGeneralInfo *team, Sprite *player);
enum { REAL_ORIGINAL, REAL_MOVE, REAL_DESTINATION, REAL_SLIDE, REAL_RELEASE };
int Realistic_Control(TeamGeneralInfo *team, Sprite *player);
void Realistic_OffBall(TeamGeneralInfo *team, Sprite *player);
int Realistic_Run(TeamGeneralInfo *team, Sprite *player, int32_t *dx, int32_t *dy);
void Realistic_Motion(TeamGeneralInfo *team, Sprite *player, int32_t *dx, int32_t *dy);
void Realistic_Separate(void);
void Realistic_SlideBall(TeamGeneralInfo *team, Sprite *player);
int Realistic_Slide(TeamGeneralInfo *team, Sprite *player);
Sprite *Realistic_Owner(void);
int Realistic_Sprinting(const Sprite *player);

#endif
