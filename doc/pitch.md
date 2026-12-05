# pirr -- Pitch

## In one sentence

A survival and rebuilding roguelike set in a rural world emptied of its
people, where a few simple rules let the player and the world write the
story.

## Setting

A rural region, close to our own, now empty of people. What remains:
abandoned farms slowly decaying, nature reclaiming its rights, and rare
humans, elsewhere. Nature is neither hostile nor
benevolent: it is simply there. The game tells no plot; it simulates
conditions.

## Gameplay

The player embodies a survivor. First they must hold on (feed themselves,
drink, keep warm, rest, heal), then settle, build, farm, learn, and little by
little rebuild something that resembles a community.

There are no levels and no progression tree. Knowledge comes from practice,
from remnants, and from other characters.

## Game frame

pirr is a solo, desktop game. One game lasts one character's life: it ends
at death, without an heir. The world, however, persists.

Once basic needs are met, activity becomes settling, farming, exploring
remnants, learning, and meeting the rare other characters -- the first ones
appear before the full community. Variety comes from the world (random
events, ecology, decay), never from quests to repeat.

## Design principles

- **Minimal rules**: few systems, but interacting ones. Richness comes from
  combinations.
- **Physics before content**: the world and objects are described by
  properties (altitude, water, fertility, hardness, flammability...) from
  which biomes, resources, and construction possibilities derive.
- **Recipes with physical prerequisites**: crafting through an explicit list
  of recipes whose conditions check the properties of materials and tools --
  no emergent composition, no tree.
- **The world lives without the player**: seasons, weather, ecological
  succession, decay of ruins, including during their absence.
- **No artificial progression**: what is passed on goes through people and
  things.

## Death, bond, and inheritance

Death is final for a character, but not for the world. Characters are linked
by a bond of proximity, born of blood, time spent together, shared tasks, and
teaching. When the survivor dies, the player can take over a bonded character.
Knowledge, objects, and rights to a place are transmitted in proportion to
the bond. Without an heir, only what the world has kept remains:
constructions, tools, traces.

## Memory

The game distinguishes three memories, and their separation is a design
principle. The player has no memory: no codex, no unlock, no knowledge bank --
what the software would accumulate in place of the character would neither be
transmitted nor lost. The character carries knowledge in their body, acquired
through practice, never in levels or sheets. The world is the record:
logbooks and books as objects -- the logbook is filled by hand, and its
sketches make the game's map --, graves, constructions, wear of time. A
writing transmits the fact, never the gesture. (The replay file used by
headless is an action log, a technical artifact, not this object: see
doc/concepts.md.)

## The world

Generated in chunks with rlk, from a seed:
- a coarse macro layer (relief, watersheds, climate);
- fine chunks refined as the player approaches (soil, vegetation, ruins);
- player modifications stored as diffs;
- an aggregate summary per chunk, the sole support of distant simulation:
  ecology, decay, and persistence during the player's absence. It also
  prepares a future larger scale.

Remnants are obtained by generating a simplified pre-world, emptied by
abandonment, then applying several decades of decay according to materials.
They provide material and knowledge, never ready-made work.

## Scale

At the start, the human scale: a 1 m tile, time in actions, a territory of a
few km2. Semantic zoom (territory-scale management, time in days or seasons)
is a considered extension, not an initial goal.

## References

Games:
- UnReal World (genre reference: roguelike survival, skills through use,
  a world without zombies)
- NEO Scavenger (needs, wounds and diseases with very few systems)
- Vintage Story (crafting with concrete prerequisites, seasons, temperature)
- The Wild Darkness (free-form building and graphic atmosphere)
- Project Zomboid (knowledge through practice and through books)

Books and ideas:
- Lewis Dartnell, *The Knowledge* (dependency graph between knowledges)
- Open Source Ecology (machines, a community on the order of 200 people)
- Alan Weisman, *The World Without Us* (decay of ruins)
- Elinor Ostrom, Marshall Sahlins, Robin Dunbar (communities, for later)
- Dr. Stone and Eco (dependency chains and collective management)
