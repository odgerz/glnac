# GLNAC NEO 3D

A top-down cel-shaded 3D OpenGL vertical shmup built in C11 + SDL2/OpenGL, powered by an ALC (Automatic Level Control) aggression engine.

The title screen features an endless seamless parallax hexagonal circuit backdrop, an icy-cyan **GLNAC** emblem, a crimson **NEO 3D** badge, a front-and-center 3D ship showcase, and **PRODUCED BY GROK** / **PRESENTED BY ODGERZ** credits.

## Screenshots

![Title screen](screenshots/title.png)

*Title screen: icy-cyan GLNAC emblem, crimson NEO 3D badge, and the selected ship showcased front and center.*

![2P co-op gameplay](screenshots/gameplay.png)

*Stage 1 Orbital Trench in 2P co-op: P1's Bending Plasma MAX and P2's Turbo Laser MAX, each with its own CAP duty-cycle bar.*

![Stage 1 fortress boss](screenshots/boss.png)

*Stage 1 fortress boss firing its telegraphed crimson turbo laser sweep.*

![Options menu](screenshots/options.png)

*OPTIONS: keyboard, gamepad, and arcade stick remapping, with the cheats tucked at the bottom.*

## Build

```sh
make
./glnac
```

Dependencies: `gcc`, SDL2 (window, keyboard/gamepad/joystick input, audio), libGL, libm, zlib (PNG screenshots). Audio falls back to silence if no audio device is available.

## Controls & Remapping

Every action for P1 and P2 can be remapped for keyboard, SDL2 gamepads, or USB arcade sticks inside **OPTIONS** (saved to `~/.config/glnac/controls.cfg`).

| Action | P1 Default | P2 Default | Gamepad / Stick Default |
| --- | --- | --- | --- |
| Move | WASD / Arrows (1P) | Arrows | Stick / D-Pad / Hat |
| Main cannon | Z / F (Space in 1P) | , / N | BTN 0 |
| Sub-weapon | X / G (Shift in 1P) | . / M | BTN 1 |
| Cycle weapon (Max Power) | C / Tab | / / RShift | BTN 2 |
| Pause / Back | P / Esc | P / Esc | BTN 7 |
| Fullscreen | F11 | F11 | — |
| Quit | Q | Q | — |

## Ships

| Ship | Role | Traits |
| --- | --- | --- |
| AFX-01 VALKYRIE | Balanced fighter | Twin-wing orbital fighter, twin pulse cannon, balanced speed and hitbox |
| VX-9 DART | High-speed interceptor | Twin-boom forward-prong interceptor, fastest, tightest hitbox, faster sub-weapon recharge |
| HV-4 BASTION | Heavy armored gunship | Twin-sponson gunship, wide triple spread, 1-hit regenerating bumper per life |

In 2P co-op P1 flies a blue/white livery and P2 a magenta/amber livery, and each player picks their own ship.

## Difficulty

| Level | ALC floor | ALC ceiling | Bullet speed | Enemy HP | Lives | Credits |
| --- | --- | --- | --- | --- | --- | --- |
| KITTEN | 0 | 55 | x0.72 | x0.70 | 5 | 5 |
| HUMAN | 0 | 80 | x1.00 | x1.00 | 3 | 3 |
| MANIAC | 18 | 99 | x1.25 | x1.35 | 3 | 2 |
| ULTRA | 38 | 99 | x1.55 | x1.80 | 2 | 1 |

Difficulty can also be switched live mid-run from the Pause menu.

## ALC, Weapons & Stages

ALC combines hidden EXPERIENCE, AIM, and SCRIPT values (0-255) into a 0-99 aggression gauge on the HUD. Rapid fire, kills, spawns, and escaping fortresses raise it; beating fortresses, breaking ground targets, shooting Sarts, switching weapons, restraint, and dying lower it.

Sub-weapons come from numbered capsules dropped by ground Weapon Distros (shooting a distro cycles its number):

| # | Weapon |
| --- | --- |
| 0 | All-Dir Vulcan (8-way spread plus forward burst) |
| 1 | Turbo Laser (continuous cobalt beam with white core) |
| 2 | Orbital Shield (passive orbiting pods that block bullets and shred close foes) |
| 3 | Homing Missiles (rapid tracking micro-missiles with exhaust trails) |
| 4 | Bending Plasma (purple lightning that bends and latches onto targets) |
| 5 | Twin Flank+ (angled flank cannons plus forward side-pod streams) |
| 6 | Plasma Wave (wide piercing crescent with per-enemy hit cooldown) |
| 7 | Nova Bomb (expanding shockwave ring, clears bullets, screen-wide burst) |

Eight stages, each on a pure-black background with a distinct per-stage neon grid, lethal interior playfield hazard blocks, and a multi-part circuitboard fortress boss: Orbital Trench, Cyber Grid, Reactor Canyon, Asteroid Belt, Carrier Deck, Monolith Core, Ion Storm, Omega Citadel.

## v1.1 Highlights

- **On-screen damage gate:** enemies can only be targeted or damaged once they are visibly inside the playfield.
- **Progressive MAX visuals:** every sub-weapon's look scales up with its tier, up to full MAX.
- **CAP duty-cycle bar:** a separate capacitor bar under each player's weapon meter. Sub-weapons drain it, and overheating locks the sub-weapon until it recovers; the main cannon is never affected.
- **Signature boss weapons:** stages 1-7 each have their own telegraphed signature boss weapon, and the Stage 8 OMEGA CITADEL cycles through all 7.
- **Gentle 3D wobble:** pickups, interior hazards, and static ground units rock gently in 3D.
- **Live difficulty switch:** the Pause menu has a DIFFICULTY row that changes KITTEN / HUMAN / MANIAC / ULTRA mid-run.

## Options & Cheats

Cheats are tucked at the bottom of the **OPTIONS** menu (and also accessible from the Pause menu):

- **INFINITE CREDITS** (default OFF)
- **INFINITE LIVES**
- **INVINCIBILITY**
- **MAX POWER** — locks weapon pickups so they never swap you out, and enables the **CYCLE WEAPON** key/button (`C` / `Tab` / `BTN 2` by default) to scroll through all 8 sub-weapons at max tier
- **ALC LOCK** (OFF / LOW / MID / MAX)
- **STAGE SELECT** (1–8)

Legitimate high scores and cheated high scores are tracked separately in `~/.config/glnac/scores.cfg`.

## CLI & Netplay

```sh
./glnac --help
./glnac --self-test
./glnac --fullscreen --mute --difficulty maniac
./glnac --host 47077
./glnac --join 127.0.0.1:47077
./glnac --2p-bridge /tmp/glnac-p2.sock
```
