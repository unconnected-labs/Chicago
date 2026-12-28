![Chicago](assets/banner.png)

Chicago is a rewrite of WEBFISHING, designed to be more server-authoritative and performative while making it cross-platform. We currently support Windows, Linux and Android.

## what's in it

basically webfishing but without godot. c++20, vulkan (with opengl for the older stuff), fmod and our own fork of raknet called UncNet.

- server authority (movement, punches, props, fish spots, fishing and chances, weather, chalk)
- dedicated server, admins and bans
- voice chat
- skateboarding
- day and night cycle
- light tools (flashlight and oil lantern)
- scary nights
- more quests and daily quests
- more cosmetics, rabbits too
- new drinks
- trash cans that work
- a metal detector that beeps
- better movement on slopes
- first person and freecam
- touch controls for android
- controller support (the original has none)
- imports your orignal saves
- vulkan and opengl
- texture packs and lua mods, see [modding/MODDING.md](modding/MODDING.md)

## controller

sticks walk and look. in menus, while reeling and on scratch offs the left one is a mouse (hold A to scratch) and the right one scrolls.

push the left stick the same way twice to sprint, like minecraft. on a skateboard the left stick steers and picks the trick. if your controller has a gyro (playstation, switch) you can tilt it to move your head, and click the left stick to swap to your hips and back, like littlebigplanet. turn it off with Gyro Look in the settings.

| button | walking | menus |
|---|---|---|
| A | jump | click |
| B | sneak | back |
| X (square) | interact, hold it and meow to purr | right click |
| Y | backpack | close backpack |
| RT | cast | click |
| LT | sprint | right click |
| left stick click | gyro: neck or hips | |
| LB / RB | hotbar | scroll |
| right stick click | first person | |
| d-pad | up: emotes, down: tacklebox, left: bark, right: props | |
| start | pause | back |
| back | push to talk | |

there's no on screen keyboard, so typing still needs a real one.

phones with a gyroscope do the neck and hips too, tilt the phone and tap the NECK/HIPS button to swap.

## you need the game

we don't ship webfishing's art or sounds, so you gotta own [WEBFISHING](https://store.steampowered.com/app/3146520/WEBFISHING/) and bring your own copy. go buy it, it's really good.

## building it

check [BUILDING.md](BUILDING.md). wanna help out? [CONTRIBUTING.md](CONTRIBUTING.md).

## credits

webfishing is made by lamedeveloper. all of this is their game, we just rebuilt the stuff under it. this is unofficial and they're not involved.

these are the mods we ported over, go give them love:

| mod | what we took from it |
| --- | --- |
| Lez.SkateFishing by Lez | skateboards and the skate park |
| eng.rabbit by eng | the rabbit species |
| twi.IVoated by twi | the siamese fur and the fishing cap |
| NexusAccessoryPack by Nexus | earrings and collars |
| PennysCosmetics by Penny | sweaters, tails, eyes and mouths |
| Guinsoft.Wizardhat by Guinsoft | the wizard hat |
| HENESSY | the hoodies |
| Lights n' Stuff by trixxedheart | the flashlight and lantern |

if we got your name wrong or you want your stuff out, open an issue and we'll sort it.

and the stuff we stand on: [UncNet](https://github.com/unconnected-labs/UncNet) (from [RakNet](https://github.com/facebookarchive/RakNet)), [Lua](https://github.com/lua/lua), [Opus](https://github.com/xiph/opus), SDL3, FreeType and FMOD.

sound is played by FMOD Engine, Copyright (c) Firelight Technologies Pty Ltd.

## license

our code is [MIT](LICENSE). that doesnt cover webfishing's stuff, the mods, or the libraries, those belong to thier owners.
