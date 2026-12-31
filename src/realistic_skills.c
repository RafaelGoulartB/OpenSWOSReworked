/* Derive a profile from the current squad, including career transfers and
 * substitutions. Nothing is written into player records or save files. */
#if defined(SWOS_SDL_BUILD) && !defined(SWOS_DET_PROBE)
#include "realistic_v2.h"
#include "ball_physics.h"

static int rating(int n) { return n < 0 ? 0 : n > 7 ? 7 : n; }
static int blend(int primary, int secondary) { return (2 * primary + secondary + 1) / 3; }

RealSkills Real_Skills(TeamGeneralInfo *team, Sprite *p)
{
    if (!team || !team->inGameTeamPtr || !p || p->playerOrdinal < 1 || p->playerOrdinal > 11)
        return (RealSkills){0};
    const PlayerInfo *info = GetPlayerPointerFromShirtNumber(p, team);
    int pass = rating(info->passing), touch = rating(info->ballControl), speed = rating(info->speed);
    int tackle = rating(info->tackling), power = rating(info->shooting), aerial = rating(info->heading);
    int finish = rating(info->finishing), pos = info->position;
    int back = pos == POS_DEFENDER || pos == POS_LEFT_BACK || pos == POS_RIGHT_BACK;
    int wide = pos == POS_LEFT_WING || pos == POS_RIGHT_WING;
    /* No preferred foot in the legacy database. Favour the natural side,
     * then a stable name-based choice independent of shirt and lineup order. */
    unsigned name = 0;
    for (unsigned i = 0; i < sizeof info->fullName && info->fullName[i]; i++)
        name = name * 31 + (unsigned char)info->fullName[i];
    int left = pos == POS_LEFT_BACK || pos == POS_LEFT_WING ||
               (pos != POS_RIGHT_BACK && pos != POS_RIGHT_WING && name && name % 4 == 0);
    return (RealSkills){
        .shortPass = blend(pass, touch), .longPass = blend(pass, power), .control = touch,
        .dribble = blend(touch, speed), .finish = blend(finish, power),
        .crossing = rating(blend(pass, touch) + wide), .tackle = tackle,
        .accel = blend(speed, touch), .speed = speed, .agility = blend(touch, speed),
        .strength = (aerial + tackle + power + 1) / 3, .balance = blend(touch, aerial),
        .stamina = blend(speed, tackle), .jump = blend(aerial, speed),
        .vision = rating(blend(pass, touch) + (pos == POS_MIDFIELDER)),
        .anticipation = blend(back ? tackle : finish, speed),
        .positioning = blend(back ? tackle : pos == POS_ATTACKER ? finish : pass, aerial),
        .decisions = blend(pass, back ? tackle : touch),
        .composure = blend(touch, finish), .aggression = blend(tackle, power),
        .focus = (pass + touch + (back ? tackle : finish) + 1) / 3,
        .leftFoot = left, .specialist = pass >= 6 && power >= 5,
        .playmaker = pass >= 6 && touch >= 5, .targetMan = pos == POS_ATTACKER && aerial >= 5,
        .interceptor = tackle >= 6 && speed >= 4
    };
}
#endif
