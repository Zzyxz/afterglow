# Afterglow 0.9.0

(draft: not released)

### New

- **Much less mouse delay.** From moving the mouse to the finished picture: 15 ms instead of 35 to 39 ms with low latency off, or 29 to 30 ms with it on, at the same frame rate. It works with and without frame generation, on every make of card.
- **Low latency on cards and drivers that bring none of their own.** Afterglow then times the frames itself, also without frame generation. In our test it did as well as AMD Anti-Lag 2.
- **Doors take half the time.** The game keeps the screen black for 1.5 s and fades for another second after every door, however fast it loaded. F10, *Performance*, *Time at doors*: about 1.6 s instead of 3.3 s, or 1.1 s with the fastest choice.
- **Saving freezes the game for a shorter time**: about 70 ms instead of 115 to 120 ms. Saves work without Afterglow as before.
- **Neural rendering (DLSS 5) on NVIDIA cards (experimental, not tested by us).** With DLSS on, NVIDIA's own software runs its own network, on the cards NVIDIA allows. F10 says so if it does not run on yours. You add NVIDIA's file yourself, as on AMD cards. If you have such a card, please tell us how it goes.
- **Highlights** (F10, *Reflections*): switch to the game's own highlights. All metal then looks exactly as the game and your mods draw it.

### Fixed

- **Metal from mods looked wrong**, above all on 1.11.240 since 0.8.3, such as dpillari's power armors and weapons and PrincessAries' Mechanist armor.
  - Reflections had lost the strength their authors gave them and looked dull, even with *Metal surfaces* off. They are back.
  - With *Metal surfaces* on, patinated armor turned nearly white. Armor, weapons, robots and everything from mods now shine as much as their own textures say, and keep their colour.
  - Under path tracing such metal was brightened twice, which could turn weapons white.
- *Full size after upscaling* stood on the Reflections page; it is on Neural Rendering.
