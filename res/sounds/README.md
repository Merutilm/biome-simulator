# sounds

Recordings put here are played instead of the computed sounds. Animal calls and footsteps stay silent until they have one.

- `.ogg` (Vorbis) or `.wav`. Convert others: `ffmpeg -i wolf.mp3 -c:a libvorbis animal/wolf_howl.ogg`
- Several takes of a sound: `animal/wolf_howl_1.ogg`, `animal/wolf_howl_2.ogg`, ... One is drawn each time, never the last one again.
- Steps on one ground: `step/boot/snow_1.ogg` (snow, sand, grass, leaves, rock, water; the same for `step/hoof` and `step/paw`).
  `step/boot_1.ogg` counts for every ground without files of its own.
- One call or one step per file, without silence at the beginning. The loudness is evened out, stereo becomes mono.
- Files with other names are left out and named on stderr. Notes on sources and licences: `.md` or `.txt`.

The names stand in `src/audio/SoundKey.hpp`. In the code: `sounds.play(SoundKey::WOLF, place)`.

| folder | names |
|---|---|
| animal | songbird goose gull eagle owl cuckoo crow dove frog bat woodpecker wolf_howl wolf_growl deer_alarm deer_roar reindeer antelope_alarm antelope_roar boar boar_alarm bear ibex elephant_trumpet elephant_rumble giraffe camel |
| step | boot hoof paw reindeer_click |
| nature | splash tree_creak pebbles ice_crack |
| weather | thunder |
