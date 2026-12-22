# Touch button icons

The action icons on the on-screen touch buttons come from [game-icons.net](https://game-icons.net), licensed under
[CC BY 3.0](https://creativecommons.org/licenses/by/3.0/).
Changes: recoloured, resized, drawn from their paths at run time (`look_l` is mirrored).

| Button job (file) | Icon on game-icons.net | Author |
|---|---|---|
| enter | car-door | Delapouite |
| exit | exit-door | Delapouite |
| fire | punch | Lorc |
| sprint | sprint | Lorc |
| jump | drawn for this project | - |
| gas | speedometer | Delapouite |
| brake | stop-sign | Delapouite |
| thrust | afterburn | Lorc |
| h_brake | gear-stick | Delapouite |
| aim | reticule | Lorc |
| behind | anticlockwise-rotation | Delapouite |
| crouch | drawn for this project | - |
| horn | megaphone | Delapouite |
| action | histogram | Delapouite |
| weapon | pistol-gun | John Colburn |
| look_l | look-at | Delapouite |
| look_r | look-at | Delapouite |
| mission | flag-objective | Delapouite |
| camera | video-camera | Delapouite |
| pause | pause-button | Guard13007 |
| radio | radio-tower | Delapouite |
| fire_melee | baseball-bat | Delapouite |
| fire_gun | pistol-gun | John Colburn |
| fire_smg | uzi | Delapouite |
| fire_shotgun | sawed-off-shotgun | Delapouite |
| fire_rifle | ak47 | Skoll |
| fire_sniper | winchester-rifle | Skoll |
| fire_heavy | rocket-flight | Lorc |
| fire_thrown | grenade | Lorc |
| fire_spray | aerosol | Lorc |
| grab | grab | Lorc |
| get_off | walk | Delapouite |
| pedal | cycling | Delapouite |
| map | treasure-map | Lorc |
| tasks | checklist | Delapouite |
| items | school-bag | Delapouite |
| skateboard | skateboard | Delapouite |
| fire_knuckles | brass-knuckles | Delapouite |
| fire_knife | bowie-knife | Lorc |
| fire_cleaver | meat-cleaver | Lorc |
| fire_machete | machete | Lorc |
| fire_katana | katana | Delapouite |
| fire_axe | wood-axe | Lorc |
| fire_hammer | flat-hammer | Lorc |
| fire_shovel | trench-spade | Skoll |
| fire_baton | baton | Skoll |
| fire_chainsaw | chainsaw | Delapouite |
| fire_screwdriver | screwdriver | Lorc |
| fire_hook | meat-hook | Lorc |
| fire_flowers | rose | Lorc |
| fire_minigun | minigun | Lorc |
| fire_machinegun | machine-gun | Skoll |
| fire_flame | flamethrower | Delapouite |
| fire_molotov | molotov | Lorc |
| fire_gas | stun-grenade | Delapouite |
| fire_mine | land-mine | Lorc |
| fire_dynamite | dynamite | Delapouite |
| fire_detonator | detonator | Delapouite |
| fire_extinguisher | fire-extinguisher | Delapouite |
| fire_camera | photo-camera | Delapouite |
| fire_goggles | steampunk-goggles | Delapouite |
| fire_parachute | parachute | Lorc |
| fire_slingshot | slingshot | Delapouite |
| fire_egg | big-egg | Sbed |
| fire_marbles | marbles | Delapouite |
| fire_stink | smoke-bomb | DarkZaitzev |
| fire_powder | powder-bag | Delapouite |
| fire_potato | potato | Delapouite |
| fire_firework | firework-rocket | Lorc |
| fire_cricket | cricket-bat | Delapouite |
| fire_pipe | lead-pipe | Delapouite |
| fire_broom | broom | Delapouite |
| fire_pitchfork | pitchfork | Delapouite |
| fire_umbrella | umbrella | Lorc |
| fire_lid | trash-can | Delapouite |
| fire_flashlight | flashlight | Delapouite |
| fire_brick | clay-brick | Delapouite |
| fire_ball | throwing-ball | Delapouite |
| fire_football | american-football-ball | Delapouite |
| fire_soccer | soccer-ball | Delapouite |
| fire_frisbee | frisbee | Delapouite |
| fire_apple | shiny-apple | Lorc |
| fire_banana | banana | Delapouite |

## Swapping an icon

- Without building: put `<job>.svg` in a `touch_icons` folder beside `touch_controls.json` and restart the game.
- In the source: replace the file in this folder, update the table above and build.

Only `<path>` shapes are drawn, in one colour; transforms are ignored. game-icons.net SVGs work as they are
(take the version with no background square).
