# for agents

chicago is a rewrite of webfishing in c++20. `Chicago/` is the engine, `WEBFISHING/` is the game, the engine never includes game stuff. map is in [ARCHITECTURE.md](ARCHITECTURE.md), how to build in [BUILDING.md](BUILDING.md).

## building and testing

    cmake --build build
    CHICAGO_MUTE=1 ctest --test-dir build
    CHICAGO_MUTE=1 CHICAGO_OPENGL=1 ctest --test-dir build

- always `CHICAGO_MUTE=1`, nobody wants to be jumpscared by noises
- dont use ports 47770-47777 in tests, someone might be playing. use 48790
- dont write to real saves, point `XDG_DATA_HOME` somewhere else

## rules

- never commit webfishing's art, sounds, scenes or saves
- dont edit the extracted game, only our stuff
- the server decides anything a player could do
- keep it optimized, weak laptops and phones play this
- act like the orignal unless youre changing it on purpose
- change in `Chicago/` or `WEBFISHING/` = server and clients both need the new build
- UncNet is its own repo, push there first then update the link here
