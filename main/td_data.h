#pragma once
/*
 * IRON BASTION content tables: maps, regions, level plan and tuning constants.
 * Everything here is const data in flash; nothing is allocated per level.
 */
#include <stdint.h>

/* ---------------------------------------------------------------- regions / levels */
#define NLEVELS 62
#define NREGIONS 4

enum { BIOME_MEADOW, BIOME_AUTUMN, BIOME_SNOW, BIOME_JUNGLE, BIOME_DUNE, BIOME_COUNT };

typedef struct { int16_t x, y; } pt_t;
typedef struct {
    const char *name;
    int n;
    pt_t p[10];
    int theme;   /* BIOME_* */
} map_t;

static const map_t MAPS[] = {
    /* classic (levels 1-12) */
    { "GREEN MEADOW", 8, {{-20,62},{90,62},{90,172},{220,172},{220,82},{320,82},{320,192},{420,192}}, BIOME_MEADOW },
    { "TWIN BENDS",   8, {{-20,204},{70,204},{70,52},{170,52},{170,190},{270,190},{270,64},{420,64}}, BIOME_MEADOW },
    { "SERPENT VALE", 8, {{200,-20},{200,52},{60,52},{60,122},{340,122},{340,196},{130,196},{130,260}}, BIOME_AUTUMN },
    { "LONG ROAD",    6, {{-20,44},{350,44},{350,114},{50,114},{50,194},{420,194}}, BIOME_AUTUMN },
    { "FROST PASS",   7, {{-20,132},{100,132},{100,44},{300,44},{300,200},{180,200},{180,260}}, BIOME_SNOW },
    { "THE SPIRAL",   8, {{420,36},{40,36},{40,210},{360,210},{360,96},{120,96},{120,156},{272,156}}, BIOME_SNOW },
    /* snow (levels 13-28) */
    { "GLACIER RIDGE", 10, {{-20,180},{60,180},{60,60},{150,60},{150,200},{250,200},{250,60},{340,60},{340,150},{420,150}}, BIOME_SNOW },
    { "ICE CAVERNS",    9, {{150,-20},{150,70},{40,70},{40,190},{180,190},{180,120},{300,120},{300,190},{420,190}}, BIOME_SNOW },
    { "FROZEN OUTPOST", 8, {{-20,100},{110,100},{110,44},{280,44},{280,120},{170,120},{170,200},{420,200}}, BIOME_SNOW },
    /* jungle (levels 29-45): many bends, close quarters */
    { "CANOPY TRAIL", 10, {{-20,40},{60,40},{60,120},{130,120},{130,50},{200,50},{200,200},{280,200},{280,90},{420,90}}, BIOME_JUNGLE },
    { "TEMPLE RUINS",  9, {{200,260},{200,196},{50,196},{50,110},{140,110},{140,44},{340,44},{340,196},{420,196}}, BIOME_JUNGLE },
    { "VIPER MARSH",  10, {{-20,200},{50,200},{50,50},{120,50},{120,180},{190,180},{190,50},{260,50},{260,180},{420,180}}, BIOME_JUNGLE },
    /* dune (levels 46-62): long open sightlines */
    { "SCORPION PASS", 6, {{-20,190},{330,190},{330,110},{60,110},{60,40},{420,40}}, BIOME_DUNE },
    { "MIRAGE VALLEY", 5, {{-20,200},{100,60},{200,190},{300,60},{420,180}}, BIOME_DUNE },
    { "SUN CITADEL",   8, {{-20,38},{370,38},{370,212},{36,212},{36,98},{300,98},{300,156},{150,156}}, BIOME_DUNE },
};
#define NMAPS ((int)(sizeof(MAPS) / sizeof(MAPS[0])))

typedef struct {
    const char *name;
    int first, count;      /* level indices */
    int maps[4], nmaps;    /* map rotation (unused for the classic region) */
    int biome;
} region_t;

static const region_t REGIONS[NREGIONS] = {
    { "CLASSIC", 0,  12, {0},              0, BIOME_MEADOW },
    { "SNOW",    12, 16, {4, 6, 7, 8},     4, BIOME_SNOW },
    { "JUNGLE",  28, 17, {9, 10, 11},      3, BIOME_JUNGLE },
    { "DUNE",    45, 17, {12, 14, 13},     3, BIOME_DUNE },   /* finale on Sun Citadel */
};

static const char *CLASSIC_NAMES[12] = {
    "THE FIRST NIGHT", "GOBLIN RUSH", "WINGS AT DUSK", "OGRE KING",
    "AUTUMN RAID", "IRON KNIGHTS", "THE LONG MARCH", "BONE DRAGON",
    "FROSTBITE", "NO RETREAT", "LAST LIGHT", "DARK LORD",
};

static int level_region(int l)
{
    for (int r = NREGIONS - 1; r > 0; r--) if (l >= REGIONS[r].first) return r;
    return 0;
}

/* kind of final wave */
enum { LK_NORMAL, LK_SEMI, LK_BOSS };
static int level_kind(int l)
{
    if (l < 12) return (l + 1) % 4 == 0 ? LK_BOSS : LK_NORMAL;
    const region_t *r = &REGIONS[level_region(l)];
    if (l == r->first + r->count - 1) return LK_BOSS;     /* region finale */
    return (l + 1) % 4 == 0 ? LK_SEMI : LK_NORMAL;
}

/* map index and mirror flag for a level (new regions cycle their maps, mirrored every other lap) */
static int level_map(int l, int *mirror)
{
    if (l < 12) { *mirror = 0; return l % 6; }
    const region_t *r = &REGIONS[level_region(l)];
    int i = l - r->first;
    *mirror = (i / r->nmaps) & 1;
    return r->maps[i % r->nmaps];
}

static const char *ROMAN[8] = { "I", "II", "III", "IV", "V", "VI", "VII", "VIII" };

/* ---------------------------------------------------------------- difficulty */
/* HP multiplier for level index l (0-based): 1 + (L-1)*0.08 + floor(L/10)*0.15, L = l+1 */
static float level_hp_mult(int l)
{
    int L = l + 1;
    return 1.0f + (L - 1) * 0.08f + (L / 10) * 0.15f;
}

typedef struct { const char *name; float hp, speed, gold; } tier_t;
static const tier_t TIERS[3] = {
    { "STANDARD", 1.00f, 1.00f, 1.00f },
    { "VETERAN",  1.35f, 1.12f, 1.25f },
    { "IRON",     1.75f, 1.20f, 1.50f },
};

/* ---------------------------------------------------------------- overcharge */
#define OC_INTERVAL 59.0f          /* seconds of normal fire before each overcharge */
#define OC_DURATION 10.0f          /* length of the +20% window */
#define OC_INSIDE_INTERVAL 0       /* 0: 59 s then 10 s (69 s cycle); 1: 49 s + 10 s inside a 59 s cycle */
#define OC_MULT 1.20f

/* ---------------------------------------------------------------- combat drone */
#define DRONE_FLIGHT     20.0f     /* L1 flight time */
#define DRONE_FLIGHT_L2  24.0f     /* L2+ */
#define DRONE_REFUEL      5.0f
#define DRONE_REFUEL_L3   3.5f
#define DRONE_LEASH     170.0f     /* how far from its pad it hunts */
#define DRONE_SPEED      75.0f
#define DRONE_GUN_RANGE  56.0f
#define DRONE_SPLASH     10.0f     /* incendiary blast radius (L2: +25%) */
#define DRONE_BURN_DPS    6.0f     /* L3: +20% */
#define DRONE_ROCKET_CD   3.0f     /* L3: 2.0 */
#define DRONE_ROCKET_DMG 110.0f

/* ---------------------------------------------------------------- finish-line tank */
#define TANK_COST        150       /* credits, manual deploy from the tent */
#define TANK_TRAPS_COST  100       /* extra: the tank lays traps along its route */
#define TANK_COOLDOWN    12.0f     /* between manual deploys */
#define TANK_MAX         2
#define TANK_SPEED       28.0f     /* x0.85 on snow maps (ice) */
#define TANK_HP          200.0f    /* scaled by 1 + 0.5*(hp_mult-1) and the tank's armory level */
#define TANK_CRUSH       50.0f     /* ramming damage (was 140: the tank was too strong) */
#define TANK_CRUSH_BIG   120.0f    /* against bosses and semi-bosses */
#define TANK_HIT_CD      0.6f      /* per-enemy contact cooldown (no double hits) */
#define TANK_FREE_AT     0.75f     /* one free tank per level when an enemy passes 75% of the path */
#define TANK_GUN_RATE    1.0f      /* cannon: one shell per second */
#define TANK_GUN_RANGE   64.0f
#define TANK_GUN_DMG     24.0f     /* x level scale x armory level */
#define TANK_GUN_SPLASH  10.0f

/* tank poison gas */
#define TANK_GAS_DPS     300.0f    /* per second to every ground enemy in the cloud, ignores armour */
#define TANK_GAS_R       20.0f
/* mech: deployed from the tent */
#define MECH_COST        300
#define MECH_HP          420.0f    /* scaled like the tank */
#define MECH_GUN_DMG     50.0f     /* per bullet */
#define MECH_GUN_RATE    8.0f      /* bullets per second from the twin guns */
#define MECH_MAG         8         /* then a reload */
#define MECH_RELOAD      2.0f
#define MECH_GUN_RANGE   70.0f
#define MECH_RK_DMG      1500.0f   /* shoulder rocket */
#define MECH_RK_RELOAD   15.0f
#define MECH_RK_RANGE    110.0f
#define MECH_BURN_T      3.0f      /* rocket sets the target burning */
#define MECH_BURN_DPS    120.0f
/* wall builder */
#define WALL_HP1         400.0f
#define WALL_HP2         880.0f
#define WALL_HP3         1500.0f
#define WALL_GUN_DMG     50.0f     /* level-3 wall: each mini turret round */
#define WALL_GUN_RATE    2.0f      /* rounds a second per mini turret */
#define WALL_GUN_RANGE   55.0f
#define WALL_DOWN        25.0f     /* rebuilt 25 s after it breaks */
#define WALL_HIT         30.0f     /* damage per second each blocked enemy does to it */
#define WALL_HIT_BIG     250.0f    /* bosses and semi-bosses */
/* level-3 tank: deploys 4 riflemen who advance down the path */
#define SOLDIERS_PER_TANK 4
#define SOLDIER_MAX      8
#define SOLDIER_HP       70.0f     /* x tank scale */
#define SOLDIER_SPEED    20.0f
#define SOLDIER_RANGE    58.0f
#define SOLDIER_MAG      30        /* rounds per magazine */
#define SOLDIER_RATE     4.0f      /* rounds per second */
#define SOLDIER_RELOAD   2.5f      /* seconds */
#define SOLDIER_DMG      7.0f      /* per round, x tank scale */
/* traps laid by a tank with the trap launcher, every TRAP_GAP px of its route */
#define TRAP_GAP         34.0f
#define TRAP_MAX         32
#define TRAP_BEAR_DMG    50.0f     /* level 1: bear trap, one enemy, holds it 1.2 s */
#define TRAP_BEAR_HOLD   1.2f
#define TRAP_MINE_DMG    80.0f     /* level 2: mine, small blast */
#define TRAP_MINE_R      14.0f
#define TRAP_MINE3_R     26.0f     /* level 3: wider blast */
/* enemies get tougher with every wave of a level, on top of the per-level scaling */
#define WAVE_HP_STEP     0.07f     /* normal enemies +7% HP per wave */
#define WAVE_HP_STEP_BIG 0.03f     /* bosses +3% per wave */
#define WAVE_SPEED_STEP  0.012f    /* +1.2% speed per wave */
#define WAVES_MIN        4         /* each level rolls 4..8 waves */
#define WAVES_MAX        8
#define BANK_RATE        1.0f      /* leftover credits added to central gold on a win */
