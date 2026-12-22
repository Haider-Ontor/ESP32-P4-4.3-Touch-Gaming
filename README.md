# Gaming on ESP32-P4 4.3" Touch

A touch-screen arcade for the **Waveshare ESP32-P4-WIFI6-Touch-LCD-4.3**. It runs a launcher with seven games, all written from scratch in C on ESP-IDF, with no game engine.

![Desktop](docs/desktop.png)

| Touch Cricket: bowling (800×480) | Touch Cricket: batting |
|---|---|
| ![Cricket bowling](docs/cricket_bowling.png) | ![Cricket batting](docs/cricket_batting.png) |
| **Touch Cricket: field editor** | **Touch Cricket: pick your XI** |
| ![Field editor](docs/cricket_field_editor.png) | ![Squad](docs/cricket_squad.png) |

| Iron Bastion: a wave (800×480) | Iron Bastion: upgraded towers |
|---|---|
| ![Tower wave](docs/tower_wave.png) | ![Tower upgrades](docs/tower_upgrades.png) |
| **Iron Bastion: world map** | **Brawlers '87** |
| ![Tower map](docs/tower_map.png) | ![Brawlers](docs/brawlers.png) |
| **Tic-Tac-Toe** | |
| ![Tic-Tac-Toe](docs/tictactoe.png) | ![Cricket field view](docs/cricket_field_view.png) |
| ![Starfall](docs/starfall.png) | |

| Hollowroot: by day | Hollowroot: dusk |
|---|---|
| ![Hollowroot day](docs/hollowroot_day.png) | ![Hollowroot dusk](docs/hollowroot_dusk.png) |
| **Hollowroot: night** | **Hollowroot: crafting** |
| ![Hollowroot night](docs/hollowroot_night.png) | ![Hollowroot crafting](docs/hollowroot_craft.png) |

*These screenshots are real frames captured from the board over USB serial (see [Debug console](#debug-console)).*

## Hardware

| Part | Detail |
|---|---|
| Board | Waveshare ESP32-P4-WIFI6-Touch-LCD-4.3 |
| SoC | ESP32-P4, dual-core RISC-V at 360 MHz |
| Memory | 32 MB PSRAM, 32 MB flash |
| Display | 4.3" 480×800 MIPI-DSI LCD (ST7701), used in landscape |
| Touch | GT911 capacitive, up to 5 points |
| Audio | ES8311 codec and the on-board speaker |

## What's done

All of the following was built, flashed and tested on the real board, except the Iron Bastion 62-level update, which is marked separately.

### Launcher ("ARCADE P4")
- A retro synthwave desktop with a game icon for each app, a status bar (volume, uptime) and a settings page.
- Games draw to a 400×240 RGB565 screen that is scaled 2× and rotated onto the panel. It runs at about **60 fps**.
- Multi-touch input, a small sound synthesiser (tones and noise through the ES8311), and save data in NVS.
- **Hi-res desktop** (built, not yet checked on the board): the launcher now renders at the panel's native 800×480 with a starry synthwave wallpaper, and lays six games out in two rows (TOWER, CRICKET, BRAWLERS, CHESS / TIC TAC TOE, SETTINGS).

### TOWER: *Iron Bastion* (tower defense)
- **12 levels** on 6 maps: Green Meadow, Twin Bends, Serpent Vale, Long Road, Frost Pass and The Spiral.
- **3 bosses**: Ogre King, Bone Dragon and Dark Lord.
- **6 turret types**: Machine Gun, Saw, Flamer, Bomb, Laser and Rocket. Each has its own upgrades and its own rules for hitting air or ground targets and for ignoring armor.
- **Enemies**: Goblin, Skeleton, Wolf, Bat (flying), Orc and Knight (armored).
- Credits are earned during a level. Gold is earned by winning levels and spent in the **Armory** to unlock turrets and buy perks (Sharper Ammo, War Chest, Thick Walls).
- A world map with a 3-star rating per level, a pause menu (resume, restart, quit) and a saved game.

#### 62-level update (flashed, gameplay not yet tested on the board)
This update compiles for the ESP32-P4 with zero warnings. It has been flashed, and the board boots to the desktop with all three games at 59.9 fps. **The new levels and features have not been played or self-tested on the board yet.** See [Hardware QC checklist](#hardware-qc-checklist-for-the-62-level-update).

- **50 new levels in 3 biomes**, on a world map split into 4 pages (Classic, Snow, Jungle, Dune):
  - **Snow (13–28):** Frost Pass, Glacier Ridge, Ice Caverns and Frozen Outpost, with frozen lakes. Tanks drive slower on ice.
  - **Jungle (29–45):** Canopy Trail, Temple Ruins and Viper Marsh, with dense trees, ruins and many bends.
  - **Dune (46–62):** Scorpion Pass, Mirage Valley and Sun Citadel, with long sightlines, cacti and an oasis.
  - Maps repeat within a biome, and every second pass through them is mirrored left-to-right. Biomes are colour palettes plus decorations drawn by code, so no image data is stored.
- **Difficulty scaling:** enemy HP grows by `1 + (L−1)·0.08 + ⌊L/10⌋·0.15` for level L. Later levels add more armored enemies and spawn them about 1.5% faster for every 5 levels. Kill rewards grow at 60% of the HP rate.
- **Difficulty tiers** (tap the button on the world map):
  - Standard: 1.0× HP, 1.0× speed, 1.0× gold
  - Veteran: 1.35× HP, 1.12× speed, 1.25× gold
  - Iron: 1.75× HP, 1.2× speed, 1.5× gold
- **Combat Drone** (200 credits to build; unlock for 250 gold in the Armory). It hits air and ground targets.
  - Weapons: twin incendiary machine guns (small blast plus burning) and an armor-piercing rocket.
  - Flight cycle: launches, fights for 20 s, flies home, refuels for 5 s. A fuel bar shows while it flies, and a ring on the pad shows refuelling.
  - Level 2: +25% blast radius and 24 s of flight. Level 3: faster rocket reload, 3.5 s refuel and +20% burn damage.
- **Overcharge:** after 59 s of play, every turret (the drone included) does +20% damage for 10 s, then the cycle repeats. Turrets glow amber during it, and the HUD shows a countdown badge. Timings are constants in `main/td_data.h`.
- **4 semi-bosses** on every 4th level and at each region finale:
  - **Magma Golem:** takes 30% less fire damage and leaves a smoking trail.
  - **Frost Yeti:** heavily armored; a roar every 6 s and on death halves nearby turrets' fire rate.
  - **Thorn Treant:** regenerates unless it was burned in the last 3 s.
  - **Storm Harpy:** a fast flyer that ground-only turrets can't hit.
- **Region finales:**
  - L28: Ogre King and a Yeti.
  - L45: Bone Dragon and a Treant.
  - L62: Dark Lord, a Magma Golem and a Harpy.
- **Command tent and allied tank:**
  - A tent beside the path, just before the gate, sends a tank back down the path to crush ground monsters.
  - Each wave gets one free tank when the base is threatened. More can be bought by tapping the tent (150 credits, 12 s cooldown, at most 2 out at once).
  - A boss or semi-boss in contact holds the tank in place and takes a crushing hit every 0.6 s until the tank explodes.
  - Leaking enemies cost 1 life, semi-bosses 5 and bosses 10.
- **Save v2:** existing 12-level saves are migrated (gold, stars, unlocked levels, turrets and perks). If Level 12 was beaten, the Snow region opens. Stars use 2 bits per level (16 bytes for all 62 levels). The old v1 record is never overwritten, so it remains as a backup.

#### Tank, traps and 2.5D update (flashed, self-test passes)
Built with zero warnings and flashed to the board; the on-board self-test passes 15/15. Status of each check is listed under [Verified on hardware](#verified-on-hardware).

- **Higher resolution:** the tower game now draws at the panel's native **800×480** instead of 400×240 scaled 2×. Game code keeps its 400×240 coordinates; the drawing library (`gfx.c`) rasterises shapes, the ground and the map at full resolution. Other games are unchanged.
  - Frames are rotated onto the portrait panel by the ESP32-P4's **PPA** (pixel-processing accelerator, DMA) instead of the CPU. On first use the firmware rotates a test pattern both on the CPU and on the PPA, compares every pixel and picks the matching angle; if none matches it falls back to the CPU.
  - Memory: two 768 KB render buffers in PSRAM plus a 768 KB background, about 2.3 MB of the 32 MB PSRAM.
- **2.5D look:** turrets stand on raised stone pillars with a lit edge, shaded side and long shadow; build spots are raised slabs; the path is a sunken trench with a shadowed wall and a lit wall. The tank has tracks, road wheels and a rotating turret.
- **Tank (weaker, but now fires):**
  - Armour 320 → 200 HP, ramming 140 → 50 (bosses 500 → 120), knockback halved, and it takes more damage per hit.
  - A **cannon fires one shell per second** at the enemy furthest along the path within 64 px (24 damage × level scale × tank level, small blast).
  - The free emergency tank is now **once per level** instead of once per wave.
- **Trap launcher (+100 credits):** tap the tent and choose **TANK (150)** or **+TRAPS (250)**. A tank with the launcher lays a trap every 34 px for as far as it drives:
  - Level 1 **bear trap:** 50 damage to one enemy and holds it for 1.2 s.
  - Level 2 **land mine:** 80 damage blast, radius 14.
  - Level 3 **wide mine:** 80 damage blast, radius 26.
  - Trap damage scales with the level the same way the tank does. Up to 32 traps on the map.
- **Armory upgrades (gold):**
  - **Tank level 1–3:** 250 G and 450 G. Level 2 is ×1.35 armour and ×1.4 cannon damage; level 3 is ×1.8 and ×2.
  - **Traps level 1–3:** 300 G and 500 G (bear trap → mine → wide mine).
  - **Weapon levels for every turret type:** 4 levels, +15% damage each, 150/300/450 G. Shown as pips on each card.
- **Waves:** each level rolls **6–12 waves at random** on every attempt. Enemies get **stronger every wave** (+7% HP per wave for normal enemies, +3% for bosses, +1.2% speed), on top of the per-level scaling.
- **Central inventory:** after a **won** level, all unused credits are added to your gold (`BANK_RATE` in `td_data.h`, currently 1:1). The victory screen shows how much was banked.
- Save format unchanged in size (48 bytes): tank level, trap level and turret ranks use the save's spare bytes, so existing saves load as they are.
- All new numbers are `#define`s in `main/td_data.h`.

#### Options menu (built, not yet checked on the board)
- **OPTIONS** on the world map: difficulty, sound effects on/off, starting speed X1/X2, first wave on tap or automatic, enemy health bars (when hurt / always / off) and the break between waves (12 / 6 / 3 s). Saved with the game.

#### Polish update

![Upgraded towers: level 2 blue pennants, level 3 gold trim and red banner](docs/tower_upgrades.png)
- **Sound:** the tower game made sound all along, but most effects (explosions, cannon, tank, bombs) were 30–150 Hz, below what the board's small speaker can play. They are now lifted into the audible range and 40% louder; the whole mixer is about twice as loud with a soft clipper; Settings has a **TEST** button.
- **Waves:** 4–8 per level (random), down from 6–12.
- **Upgrade levels are visible:** level 2 towers get steel bands, an armoured collar and a blue pennant; level 3 get gold trim, a red banner and glowing gems. Weapons change too: longer and extra barrels, a bigger laser crystal, extra fuel tanks, a wider mortar, a third rocket pod.
- **Enemies redrawn** with shading and detail (goblin, skeleton, wolf, bat, orc, knight); health bars only appear once an enemy is hurt and change colour as it weakens.
- **Level 3 tank** drops **4 riflemen** who advance down the path: 30-round magazine, 4 rounds per second, 2.5 s reload; enemies in contact hurt them.
- **Bigger build and upgrade windows** in the middle of the screen, with turret names, prices, damage and range before → after the upgrade.

- **Tank poison gas, wall builder and mech** (built, not yet checked on the board):
  - **Poison gas:** every tank now rolls inside a green toxic cloud. It does **300 damage a second** to every ground enemy inside, ignoring armour, on top of the cannon and ramming.
  - **Wall builder:** a new 8th turret, 140 credits, with no Armory unlock needed. It raises a wall across the nearest stretch of path, which ground enemies pile up against and batter. The wall has **400 HP at level 1, 880 at level 2 and 1,500 at level 3**. It stands until the monsters beat it down and is rebuilt **25 seconds** later; a countdown shows over the rubble.
  - **Mech:** a third choice in the tent's tank menu, for 300 credits, which walks down the path.
    - **Twin machine guns:** **50 damage a bullet** at **8 bullets a second**, then a **2-second reload**.
    - **Shoulder rocket:** **1,500 damage** a shot, sets the target **burning for 3 seconds**, and takes **15 seconds** to reload.

#### Wall update (flashed, not yet play-tested)
- Walls no longer time out: they stand on the path until the monsters break them, then rebuild after 25 s.
- A level 3 wall carries two mini turrets (50 damage a round, 2 rounds a second each).

### CRICKET: *Touch Cricket* (limited-overs cricket)
An original cricket game built around the classic mobile-cricket feel: a TV-style broadcast view from behind the bowler for every delivery, then an overhead view of the whole ground for running and fielding. All art is drawn in code.

- **Teams:** 15 nations, 375 players from `tools/cricket_roster.csv` (ratings are subjective estimates from the CSV, not official stats). `tools/gen_roster.py` turns the CSV into `main/cricket_roster.h` and picks a default XI per team; **EDIT XI** swaps in bench players.
- **Batting:** joystick = where you want to hit it; **HIT** (along the ground), **LOFT** (in the air), **DEF** (block). Timing decides power: PERFECT / EARLY / LATE / TOO EARLY / TOO LATE. Early shots go round to the leg side, late ones squirt to the off side. Playing across the line, mistimed shots, bouncers and mystery spin bring edges, which keepers and slips can catch.
- **Bowling:** joystick moves the pitch marker (yorker to bouncer, any line); choose **INSWINGER / OUTSWINGER / CUTTER** for pace or **OFF SPIN / LEG SPIN / DOOSRA / GOOGLY** for spin; stop the pace needle in the green. The red zone is a **no-ball** and the next ball is a **free hit**. Bowlers bowl their stock ball best; variations they rarely bowl are less accurate.
- **Dismissals:** bowled (stumps and bails fly), LBW (pitched outside leg is not out), caught (in the deep, keeper, slips; catches can be dropped), run out (fielders throw to the end where a runner is in danger).
- **Field editor:** drag the 9 fielders anywhere; presets ATTACK / BALANCED / DEFENSIVE / SPIN; SAVE keeps your own field. Tap the mini-map to change it between balls while you bowl. The CPU captain sets fields for powerplay, spin and the death overs.
- **Match setup:** 1/2/3/5/10/20/50 overs, EASY / MEDIUM / HARD, GREEN (swing and bounce) / DRY (big turn) / FLAT (batting) pitches, tap-to-run or auto running, pitch spot on/off, the toss, bowler selection each over (max overs per bowler), powerplay, required run rate panel, innings break and full scorecards.

#### Realism update (flashed; not yet play-tested on the board)
- **Deliveries as icon buttons:** pace bowlers get INSWING, OUTSWING, OFF CUTTER, LEG CUTTER, SLOWER and STRAIGHT; spinners get their stock ball, variations (doosra, googly, flipper, top-spinner, drifter) and the ARM BALL. Over or round the wicket, left- and right-arm bowlers.
- **Batting by line and length:** a bouncer can't be driven in the air, yorkers are hard to loft, and the batter can step across the crease with the MOVE buttons. Left- and right-handed batters come from the roster (`Batting_Hand` / `Bowling_Hand` columns).
- **3D skeleton animation** for batter, bowler, fielders, keeper and umpire; at most 3 fielders chase a ball, and any fielder in reach can stop or catch it (with dives).
- **Bowling aids:** the aim marker shows from the start of the run-up, a trajectory guide while aiming, and the CPU bowler waits 3 s (or TAP TO BOWL).
- **One famous ground per nation** with its own boundary size (Lord's, Eden Gardens, SCG, Sylhet International and others), and a separate cricket **SETTINGS** screen (running, pitch marker, movement hint, bowling guide). Compact, flat HUD.

#### Broadcast update (built, not yet checked on the board)
- **Ball from the hand:** every bowler has his own arm height and width (high-arm quicks, a few low slingers, spinners lower with more loop), and the drawn hand is exactly where the ball leaves from. Over or round the wicket and left or right arm set the angle. Stock off and leg breaks drift before they turn, and spinners turn less when they bowl quicker. The CPU bowler picks a length for his type and aims so the ball arrives on the right line for a right- or left-handed batter.
- **Real ground sizes:** the field view and mini-map use one scale for every ground, so Eden Park looks short straight and the VRA Ground looks small. The 30-yard circle has its real shape (two semicircles joined by straight lines), and deep fielders move out or in with each boundary.
- **Top-down field editor:** a fielding chart of the actual ground (its shape, pitch, circle and named positions) with a side panel showing the ground size, fielders outside the circle against the powerplay limit, a right- or left-hand batter toggle that mirrors the field, presets, SAVE and DONE. Tap the **mini-map** while bowling to open it; the FIELD button is gone.
- **Pitch and stadium:** grassy, dry and cracked, or hard and shiny pitches with worn ends and footmarks; mown outfield stripes with worn run-ups; LED boards, black sightscreens at both ends, and floodlight towers in the field view.
- **Players:** outlined, tapered limbs with a lit edge, knee rolls on the pads, helmets with a peak and grille, team-trim shoulders, the bowler's shirt number on his back, and sun-angled shadows.
- **Camera and effects:** a closer TV camera that eases in on the batter during the run-up, a ball trail and spinning seam, and dust where the ball pitches (most on dry pitches).
- **Ball-tracking replay** after LBW appeals and close calls: the real path, the projection on to the stumps, and PITCHING / IMPACT / WICKETS verdicts, including umpire's call.

#### Match rules update (built, not yet checked on the board)
- **In-match menu:** the pause menu has **SCORECARD** (batting and bowling cards, both innings in the chase, the target, and the rules in force) and **SETTINGS**. Tapping the score strip between balls also opens the scorecard.
- **Fielding restrictions:** at most 2 fielders outside the 30-yard circle in the powerplay, 4 in the middle overs of a 50-over game, 5 otherwise, and no more than 2 behind square on the leg side. The field editor shows both counts; an illegal field is corrected when you press DONE, and the CPU captain's fields obey the same rules.
- **Pitches redrawn from real ones:** GREEN is a mottled live-grass strip with straw patches, DRY is baked brown cracked into plates with dusty patches, FLAT is bare, smooth sandy earth; all fade into the outfield at the edges. Green bounces most (and quicks hit the deck harder), dry turns most and bounces unevenly.
- **RUN and CANCEL RUN:** CANCEL turns the batsmen back at any point before they reach the far end; RUN again changes your mind back.
- **A smarter CPU captain when you bat:** every over he picks a bowling plan (outside off, attack the stumps, short ball, wide yorkers, or flight-and-turn / tie-him-down for spinners), sets the field to match and bowls to it most of the time. He avoids repeating himself, favours plans that have cost few runs, notes where you score and moves a fielder there (onto the rope after boundaries), and re-sets the field straight after a four or six. The plan shows at the top as the over starts.
- **Field view = field editor:** the running and fielding view is now the same straight-down chart as the editor, at the same scale, so each ground's shape and size match exactly in both. Players there get fine outlines, and the ball leaves a trail, casts a shadow and grows as it climbs.
- **Animations:** the bowling arm now turns over like a real windmill (gather at the chin, down and back, over the top to this bowler's own release point, then down across the body); batters tap the bat while waiting and make a back-and-across trigger movement; the keeper's gloves go to the ball; fielders dive, land and get up, and throw with a follow-through.
- **Bowling actions by type** (on the board, not yet play-tested): each kind of bowler now moves like the real thing. Left-armers are mirrored, and the release, angle across the batsman and follow-through all come from his side.
  - **Pace:** a long accelerating run at a slight angle, a high leap, a side-on coil and a high windmill arm. He then runs on, slowing, and veers off the pitch.
  - **Slingers:** chest-on, with a low round arm.
  - **Part-timers:** a shorter, flatter run and a small leap.
  - **Finger spinners** (off-spin, left-arm orthodox): a few angled walk-jog steps with the ball cupped at the chest, then a small hop. They are very side-on, with the front arm high and pointing and a tall high arm, and pivot over the front leg and stop after a couple of steps.
  - **Wrist spinners** (leg-spin, left-arm wrist): a short, bouncy approach with the chest open. A big wrist flick drags the arm hard across the body, then they fall away and turn.
- **Spin types play differently:** wrist spin is slower and loopier, with more turn, drift, dip and bounce, but less accuracy. Finger spin is flatter, quicker and tighter.
- **Footwork:**
  - **Reading the length:** the batsman reads the length off the hand and commits, forward to the full ones and back and across to the short ones. His feet move, and that moves where bat meets ball, so you time it to where he is.
  - **Misreads:** weaker batsmen misread more, and so does anyone facing flight, top-spin, the flipper, the arm ball or a slower ball. A misread leaves him on the wrong foot, which costs power and brings more edges.
  - **ADVANCE:** this comes down the pitch, turning a good length into a half-volley. Miss it and he is likely to be stumped, especially against spin with the keeper up. CPU batsmen use it against spinners when chasing.
- **Broadcast-style captions:** results like FOUR, WICKET and BEATEN now slide in as a slim caption with a coloured tab above the batsmen strip, instead of a big centred banner. Timing shows as a small read-out ("TIMING ● PERFECT · FRONT FOOT"), and the ball-tracking verdict is smaller.- **Bowling restrictions:** one bouncer per over in games of up to 20 overs, two in longer games, and the next one is called a no-ball (a counter shows while you aim). The overs quota per bowler and no two overs in a row are shown when you pick a bowler.

### BRAWLERS '87 (1-on-1 fighter)
An original fighting game in the style of late-80s arcade fighters.
- You play **KAI** through a ladder of four opponents, each with a different fighting style and AI:
  - **TORA** in the Dojo
  - **BRUNO** at the Harbor
  - **LIN** at the Night Market
  - **KHAN** (boss) at the Mountain Temple
- **Moves**: walk, crouch, jump, punch, kick, low sweep (knocks the opponent down), jump kick, blocking (high, low and air rules), and a ki-blast special that costs meter.
- Each match is best of 3 rounds with a 99-second timer. Announcements include ROUND / FIGHT! / K.O. / TIME / DOUBLE K.O., with hit-stop, sparks and slow motion on the K.O.
- Also includes a versus screen, a continue countdown, a champion ending and your best stage saved in NVS.
- **Touch controls**: an analog joystick on the left and P / K / SP buttons on the right (pressing several at once works), plus a pause button.
- **Dojo shop and weapons** (built, not yet checked on the board): health is now 1000 points. Wins earn coins (40 per round, more per stage, 600 for the title) to buy **HEALTH**, **POWER**, **SPEED** and **KI FOCUS** upgrades, which also move KAI up the belt ranks from white to black. Buy a **KNIFE (120 damage)** or a **KATANA (200 damage, knocks down)** and equip it; the **W** button slashes, and a blocked blade still does a tenth of its damage.
- **Smoother fighting** (built, not yet checked on the board): attacks have wind-up and recovery keyframes instead of snapping between poses, poses blend at a fixed 60 Hz, recovery is a little shorter, button presses are remembered for 10 frames, a punch or kick that lands can chain into the next attack (up to three hits), and fighters bounce on their knees while idle.
- **New fighter: HAIDER, "Circuit Breaker"** (built, not yet checked on the board): curly black hair, glasses and a beard, in a black T-shirt and jeans; a little quicker than KAI. Pick KAI or HAIDER on the title screen (saved); the shop upgrades apply to whichever you play.

- **HAIDER's zap** (built, not yet checked on the board): he is an electrical engineer, so his special is not a fireball. He pulls a soldering iron from his trouser pocket, cord trailing and tip glowing with a wisp of solder smoke. Sparks crawl from the tip as he charges, then a forked lightning arc leaps from the iron instantly to the opponent up to half the screen away for 110 damage. It leaves them locked up, buzzing and lit by arcs between their joints for about half a second. Blocking it still gives them a jolt. HAIDER fights bare-handed: shop weapons are never drawn or used for him.

- **New fighter: SHOWAIB, "Iron Fist"** (built, not yet checked on the board): thick swept-up dark quiff, a trimmed beard and moustache, a dark shirt and cargo trousers, and a **robotic right arm**: a steel upper arm, a telescoping forearm with a glowing power line, and a heavy steel fist. He is a little slower than KAI and hits harder. His special is the **rocket arm punch**: the fist glows as he winds up, then the forearm fires out on its piston, up to almost half the screen, with exhaust at the elbow. It lands for 130 damage and knocks the opponent flying, then reels back in. Pick him with the fighter button on the title screen, which cycles KAI, HAIDER and SHOWAIB.
- **New fighter: MASH, "Energy Gunner"** (built, not yet checked on the board): cropped hair, a cyan targeting visor, an olive tactical vest, and an **energy blaster** in his hand from the start of every fight; shop weapons never replace it. His special fires a **three-round burst** of energy bolts. Each round hits for 30% of a standard ki blast, and every burst he fires adds 5% to that for the rest of the match (35%, 40%, and so on, up to 100%). The bolts visibly grow bigger as they get stronger. Pick him with the fighter button on the title screen, which cycles KAI, HAIDER, SHOWAIB and MASH.
- **MASH's energy shield** (built, not yet checked on the board): only MASH has it, on his **SH** button, which sits where the weapon button is for the others. The shield is a glowing bubble that soaks every hit for 0.75 seconds. Anyone in close range when it goes up is **launched right across the stage**. It takes **10 seconds** to recharge, with a countdown on the button.
- **Ten more levels:** the ladder now has 14 opponents instead of 4. After KHAN come ten new challengers, each tougher than the last, with faster reactions, more blocking and harder hits: JIN, MEI, OKAFOR, SAYA, DRAKO, VALKA, BRICK, SHEN, TEMPEST and finally MASTER RO.

### STARFALL (vertical space shooter, built, not yet checked on the board)
An original vertical-scrolling shooter at the native 800×480. The play column runs down the middle, with instrument panels either side.
- **Controls:** drag anywhere to fly. The ship moves with your finger without sitting under it, and fire is automatic. Tap the big **BOMB** button (a second finger works while you steer) to clear every enemy bullet and blast everything on screen. **PAUSE** is top right.
- **Five sectors**, each with its own procedurally drawn scrolling backdrop and enemy mix:
  - Outer Rim: nebula.
  - Asteroid Belt: dust lanes and asteroids.
  - Gas Giant: cloud bands.
  - Frost Moons: ice plates.
  - Hive Core: living cells.
- **Enemies:**
  - Darts in V formations and snaking swoopers.
  - Gunships that hover and fire aimed bursts, spinners that spray rotating streams, and mines that burst into rings.
  - Asteroids that split, and kamikazes that lock on and dive.
- **Bosses:** a boss ends each sector after a siren and a WARNING banner, and each has a different silhouette.
  - Its 2 to 4 turrets must be destroyed before the core can be hurt.
  - Phases: aimed bursts and spreads, then a spiral stream, then bullet rings.
  - A health bar sits across the top.
- **Drops:** coins and gems, plus P (weapon power, up to 5 levels of spread), S (shield bubble), B (extra bomb), + (hull repair) and R (rapid fire and faster flying).
- **Hangar:** between sectors (or from the title), coins buy permanent upgrades, saved to flash:
  - Main gun: start with more shots.
  - Side gun pods.
  - Homing missiles.
  - Armour.
  - A pickup magnet.
  - More bombs.
- **Feel:**
  - Three-layer parallax starfield and screen shake.
  - Explosions with flash, shock ring, sparks, tumbling debris and smoke.
  - Hit flashes and engine trails.
  - A white-out on bombs and boss kills.
  - Synthesised bass-and-lead music that speeds up for bosses.
- Best score, coins, upgrades and the furthest sector reached are saved. **SECTOR n** on the title continues from there.
### HOLLOWROOT (jungle survival, checked with a short scripted run on the board)
Gather by day, build a house, and survive what comes out of an old abandoned jungle at night.
- **World:** 1200x960 units, generated from a seed and drawn at 800x480. It has giant vine-hung trees, a river with a broken stone bridge, an overgrown temple, a lost camp and a rusted jeep. Mist drifts through it by day; fireflies and watching eyes come out at night.
- **Resources:** wood, stone, iron, fiber, hide, berries, meat and glowshards. Trees and rocks grow back after a few days.
- **Swords:** bare hands 1 damage, wood 2, stone 5, iron 10, and the Glowblade 16.
- **Shields** block part of every hit: wood 20%, stone 35%, iron 50%. **Armor:** hide 10%, wood 15%, stone 25%, iron 35%. An axe, a pick and a healing salve can also be made.
- **Building:** log and stone walls, doors, floors, campfire, torch, spikes, workbench, forge, bed, and a ready-made 5x4 hut. A closed room gets a thatched roof. Monsters break walls; tap a damaged piece with the same tool to repair it.
- **Night:** shades, walking dead trees, moss-backed brutes and drifting wisps, with more each night. Campfires burn them.
- **Goal:** five torn pages are hidden in crates. They lead to a rite at the temple altar and the Hollow King.
- **Health** is 10 bars. If you fall, you wake at your bed (or the clearing) with half of your materials. The game saves at dusk, at dawn, after building and on quit.
- **Speed:** about 30 fps by day on the board. The scene is composed in strips of internal RAM, and the ground copy and light pass are split over both cores.

### CHESS (built, not yet checked on the board)
- Full rules: castling, en passant, promotion with a piece picker, check, checkmate, stalemate, the 50-move rule and bare-king draws.
- A built-in alpha-beta engine with six levels: **EASY** (~200), **MEDIUM** (500–700), **HARD** (700–1200), **HARDCORE** (1200–1500), **PRO** (1500–2000) and **MASTER** (2000+). Each level is a target set by search depth, random error and occasional blunders, not a measured rating.
- Play white, black or random; tap a piece to see its legal moves; NEW, UNDO, FLIP and captured-piece trays. Drawn at the native 800×480 on a green-and-cream board, with smooth outlined pieces (anti-aliased sprites rendered by `tools/gen_chess_pieces.py` into `main/chess_pieces.h`), last-move and check highlights, and sliding moves.

### TIC TAC TOE
- Play against the CPU on **Easy** (makes random mistakes) or **Hard** (minimax, can't be beaten), or 2 players on one screen.
- Keeps a running score, alternates who starts, and highlights the winning line.

### Verified on hardware
- The launcher boots from flash and all icons and menus respond to touch.
- Tower defense: boots from the desktop and plays (turrets placed and firing at waves).
- Fighter: hits on both sides take health, knockdowns happen, the CPU attacks and wins rounds.
- Tic-Tac-Toe: moves for both sides and the CPU's replies.
- **Not yet tested**: a full 4-opponent fighter run from start to finish, so the difficulty curve is unchecked.
- **On-board self-test (2026-12-19), latest firmware: 15 of 15 pass** (`SELFTEST DONE fails=0`): save migration, 62-level table, overcharge timing, drone cycle, tank vs semi-boss, tank vs pack, leak scoring, wave count 6–12, per-wave scaling, tank cannon (5 shells in 5 s), trap laying (21 traps over 718 px), bear trap, mines, turret ranks, semi-boss abilities.
  - The self-test found a real bug, now fixed: a tank and a boss it was holding back settled exactly 9 px apart and never touched, so neither took damage.
- **Full resolution confirmed on the board:** the PPA calibration matched the CPU rotation with 0 mismatching pixels at 270° (7.4 ms per frame). The tower game renders at 800×480 and runs at **52–56 fps** on the world map and in a level with a wave in progress (it was 40 fps when the CPU did the rotation). The other games still run at 59.9 fps.
- **Not yet run**: the full 62-level bot soak (`XF`); the board was in a game when it was sent.
- **Not yet played by hand**: the new levels, the tent menu, the armory upgrades and the look of the 2.5D graphics.

### Hardware QC checklist for the 62-level update
Offline checks already done:
- The firmware builds for the ESP32-P4 with zero warnings.
- The app is 582 KB of its 4 MB slot (86% free). On-chip RAM is 30% used with 311 KB free.
- `python tools/check_maps.py` confirms that every level has at least 15 build spots, that no tent sits on a path or build spot, and that no path crosses itself.

With the board connected:
1. **Flash:** run `release/iron-bastion-62/flash_release.ps1` (or `flash_arcade.ps1`). It checks the checksum, saves an NVS backup, then writes only the app slot. On first open, confirm the old 12-level save has migrated.
2. **Self-test:** from the desktop, run `python tools/selftest.py COM12`. It runs on the chip and checks:
   - Save migration and star packing.
   - All 62 level layouts.
   - Overcharge timing (59 s on, 10 s off) and how it stacks with Sharper Ammo.
   - The drone cycle (20 s / 24 s flight, 5 s / 3.5 s refuel), including a "pause" during refuel.
   - Tank against a semi-boss (no double hits), tank against a pack of enemies, and base-leak scoring.
   - The semi-boss abilities.

   Add `full` for a bot playthrough of all 62 levels that also reports frame times. The self-test never writes the save.
3. **By hand:**
   - Check the Snow, Jungle and Dune colours on the panel.
   - Time the drone and Overcharge with a stopwatch at X1 speed.
   - Play a dense level 50+ wave with the drone, tank, Overcharge and a semi-boss all active.
   - Play one level per biome on Standard and Veteran.

### Explored earlier (not in this repo)
- **Doom** with touch controls ran on this board. It was dropped to free flash and isn't included here because it needs the id Software WAD.
- **A J2ME (Java ME) runtime** (miniJVM with MIDP, M3G 3D and audio APIs) was built to run an old phone `.jar` game. The game started and its menus worked, but the 3D race never displayed, so the effort was shelved. It isn't published because it was built around a commercial game.

## What else this board can do

The ESP32-P4 is much stronger than older ESP32 chips. These ideas look realistic with this code base:

| Idea | Notes |
|---|---|
| More 2D arcade games (shmup, platformer, puzzle, breakout, snake, 2048) | They fit the existing 400×240 platform layer directly. |
| Simple 3D (raycaster, low-poly racer) | The P4 can software-render a low-poly 3D scene at playable frame rates. |
| Emulators (NES, Game Boy, Master System, Game Gear) | Well within reach. Several open-source ESP32 emulators already exist. You must supply your own ROMs. |
| Doom and other source ports (Wolfenstein 3D, Quake at low resolution) | Doom has been proven on this board. |
| Two-player over Wi-Fi 6 | The on-board ESP32-C6 provides Wi-Fi and BLE, which could connect two boards or use BLE gamepads. |
| Bluetooth or USB gamepads | The P4 has USB OTG, and BLE is available through the C6. |
| Loading games from a microSD card | The board has a TF card slot. |
| Camera games (motion or AR) | The board has a MIPI-CSI camera connector. |
| Higher-resolution rendering | The current 2× scale is a style choice. Drawing natively at 800×480 costs about 4× the fill rate. |

## Build and flash

You need **ESP-IDF v5.4 or newer** (developed with v5.5.7). The board support package and codec driver are fetched automatically by the IDF Component Manager.

```powershell
idf.py set-target esp32p4      # first build only
idf.py build
idf.py -p COM12 flash          # full flash: bootloader, partition table, app
```

`flash_arcade.ps1` is a faster script for later updates. It rebuilds and writes only the app image to the `ota_1` slot at 0x420000:

```powershell
.\flash_arcade.ps1 -Port COM12
```

### Partition layout (`partitions.csv`)

| Name | Offset | Size | Use |
|---|---|---|---|
| nvs | 0x9000 | 24 KB | Settings and save games |
| ota_0 | 0x20000 | 4 MB | Spare app slot |
| ota_1 | 0x420000 | 4 MB | Arcade launcher |
| j2me (0x40) | 0x820000 | 6 MB | Spare data partition |

All partitions sit below 16 MB because the bootloader can't address flash above that.

## Debug console

The firmware listens on the USB serial port at 115200 baud. This makes it possible to test the games automatically without touching the screen.

| Command | Action |
|---|---|
| `T x y ms` | Tap at (x, y) in 400×240 coordinates |
| `H x y ms` | Hold at (x, y) for `ms` milliseconds |
| `S` | Dump the current frame as hex at 400×240 (about 35 s) |
| `SF` | Dump the frame at full 800×480 in the tower game |
| `M` | Print render scale and free memory |

Self-test commands: `X` (quick) and `XF` (full), sent from the desktop screen; see `tools/selftest.py`.

Helper scripts in `tools/`:
- `tools/selftest.py PORT [full]` runs the Iron Bastion self-test on the board and saves the log.
- `tools/check_maps.py` checks the map layouts offline.
- `tools/shot.py PORT out.hex [tap:x,y] [hold:x,y,ms] [wait:s]` runs a sequence of inputs, then captures the frame.
- `tools/hex2png.py out.hex out.png` turns that capture into a PNG.

## Source layout

```
main/
  main.c        board init, display scale and rotate, touch, audio, NVS, debug console
  platform.h    API the games use (touch, present, sound, save)
  gfx.c/.h      2D drawing: rects, discs, lines, triangles, blending, bitmap font
  launcher.c    desktop, icons, settings
  td.c          TOWER / Iron Bastion (game, drone, tank, overcharge, self-test)
  td_data.h     Iron Bastion maps, regions, level plan and tuning constants
  cricket.c     Touch Cricket
  cricket_roster.h  teams and players (generated by tools/gen_roster.py)
  fighter.c     BRAWLERS '87
  shooter.c     STARFALL (space shooter)
  jungle.c      HOLLOWROOT (jungle survival)
  chess.c       CHESS (rules and engine)
  chess_pieces.h  piece sprites (generated by tools/gen_chess_pieces.py)
  ttt.c         TIC TAC TOE
  app_switch.c  boot the other app slot
tools/          screenshot capture scripts, cricket roster CSV and generator, chess piece generator
BACKLOG.md      requested features not built yet
docs/           screenshots
```

## License

MIT. See [LICENSE](LICENSE).
