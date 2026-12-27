# texture packs and mods

both go in folders next to the program, as a folder or a `.zip`. restart the game after you add or remove one. if two change the same file, the later name wins.

## texture packs: `texturepacks/`

a pack looks like the `content/` folder. put a file at the same path and it replaces the games one:

    mypack.zip
      Assets/Textures/shadow.png
      Assets/Textures/Particles/sparkle1.png
      Sounds/guitar_out.ogg

- pics have to be `.png`, sounds `.ogg` or `.wav`, same name as the orignal
- use the path under `Assets/` or `Sounds/`. map and character textures are numbered copies inside the game, we match them to the real names for you (the list is in `content/.chicago_export/names.txt`)
- anything else in `content/.chicago_export/` you can replace with its own path
- only you see your packs, your freinds dont need them

## mods: `mods/`

a mod is a folder (or zip) with a `main.lua` in it. it can bring textures and sounds too, just like a pack. mods run in the game and on `webfishing_ds`.

theyre locked in a box: no files, no network, no processes, no loading other code. you get 32 MB of memory and a call cant run forever.

| call | what it does |
|---|---|
| `webfishing.on(event, fn)` | listen for the events below |
| `webfishing.say(text)` | chat line everyone sees, max 5 a second |
| `webfishing.notify(text)` | little notice on your screen (goes to the log on a server) |
| `webfishing.players()` | the names |
| `webfishing.me()` | `{name, zone, x, y, z}`, `nil` on a server or in menus |
| `webfishing.kick(name)` | host or server only |
| `webfishing.server` | `true` on a dedicated server |
| `print(...)` | writes to the log |

| event | you get | return |
|---|---|---|
| `update` | seconds since last time | |
| `chat` | name, text | `false` hides the line (game only) |
| `command` | word, rest, name: any line starting with `/` | `true` if you took it |
| `join`, `leave` | name | |

a server sees the commands players type, but a mod in someones own game gets theirs first. look in `examples/` if youre stuck.
