# contributing

wanna help? cool. here's the deal.

## the rules

- **don't commit webfishing's stuff.** no art, sounds, scenes or saves.
- **the server has the last word.** if a player could cheat with it, the server has to check it. don't just trust the client.
- **keep it optimized.** people play this on weak laptops and phones.
- if it's something the original does, make it act like the original. if you're changing it on purpose, say so in a comment.

## where things live

`Chicago/` is the engine, `WEBFISHING/` is the game on top of it. more in [ARCHITECTURE.md](ARCHITECTURE.md).

## versions

a client and a server only talk if they're built from the same code. change anything in `Chicago/` or `WEBFISHING/` and both sides need the new build.

## UncNet

it's its own repo. commit and push your change there first, then update the link here.

## pull requests

keep them small, say what you changed and what you tested. if you didn't test something just say that, it's fine.

found a bug? open an issue with what you did, what happened and a screenshot if you got one. don't post server chat logs.
