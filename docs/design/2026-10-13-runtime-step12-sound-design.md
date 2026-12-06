# Runtime plan step 12: sound

Date: 2026-10-13. Status: approved by the owner on 2026-10-13.

Basis: roadmap, stage 8, second half (the first half is
[step 11](2026-10-13-runtime-step11-sky-time-design.md): time, sky, weather). Reference behavior - OpenMW
(`apps/openmw/mwsound`, `mwworld/weather.cpp`, `mwclass/door.cpp`, `mwclass/light.cpp`).

## 1. Goal and scope

Right now the game is silent. After this step the world sounds with the game's own sounds: files from `Data Files/Sound` and `Music`, SOUN records (file, volume, audibility range), region sounds, weather, doors, light sources, and player footsteps.

Included in the step:

- reading the game's sound files at runtime: WAV (per the inventory all 599 found files are PCM 16-bit) and MP3 (music);
- SOUN records: identifier, file, volume, near and far audibility bounds;
- region ambient sounds (SNAM subrecords of REGN records with probabilities), random, with pauses from the settings
  `Weather_Minimum_Time_Between_Environmental_Sounds` and `Weather_Maximum_Time_Between_Environmental_Sounds`;
- background weather sound (`Ambient_Loop_Sound_ID`, for rain and thunderstorms - `Rain_Loop_Sound_ID`), with fading
  in and out on weather change, as in OpenMW;
- door sounds: opening and closing (SNAM and ANAM subrecords of DOOR records) for swing doors and transition doors;
- light source sounds (SNAM subrecord of LIGH records: campfires, torches) - looped, at the source's position;
- player footsteps on land and in water (sounds `FootBareLeft`, `FootBareRight`, `FootWaterLeft`, `FootWaterRight`,
  swimming - `Swim Left`, `Swim Right`);
- music: random tracks from `Music/Explore` one after another;
- thunderstorm thunder and a light flash following OpenMW rules (frequency, threshold, flash decay, four thunder sounds);
- underwater the ambient sound is muffled (as in OpenMW: background weather sounds are not audible);
- commands: `mw.sound <id>` (play a sound), `mw.sounds` (what is playing now), `mw.verify_sounds` (all SOUN
  are found and decode), `mw.volume <fraction>`;
- a log line when each ambient, weather, and music sound starts (for acceptance runs without a human).

Not included in the step: voices and greetings (they need characters - stages 1 and 4), creature sounds (SNDG), item,
container, and interface sounds, combat music, volume settings in the UI,
interior reverberation, saving.

## 2. Owner decisions (2026-10-13)

| Question | Decision |
|---|---|
| Music | In this step: random tracks from `Music/Explore`; for MP3 the minimp3 decoder is added to the repository (a single header file, CC0 license) |
| Distance attenuation | As in OpenMW: audibility bounds from SOUN, silence beyond the far bound; verified against the reference |
| Thunderstorm thunder and lightning | In this step, following OpenMW rules |
| Acceptance | Automated checks via log and decoding, plus the owner listens to a short list of places himself |

## 3. Design

### 3.1. Data

- `MwContent`: SOUN records; DOOR - opening and closing sounds; LIGH - sound.
- `Data/MwWav`: WAV parsing into PCM 16-bit; `Data/MwMp3`: MP3 to PCM via minimp3.
- `Data/MwSoundRules`: pure functions - volume and audibility bounds from SOUN, attenuation by distance,
  region sound selection by probabilities and pauses between them, background weather sound volume on transition,
  footstep sound selection, music track order.
- The rules reference is Python (`tools/tes3tool/sound_rules.py`) based on the OpenMW sources; fixtures come from it.

### 3.2. World

- Sound is decoded in memory and played through a procedural Unreal audio wave (no assets); decoded
  sounds are cached, music is read as a stream.
- The sound manager lives in `UMwGameInstance`: it survives map changes (music and weather sound do not cut off at doors).
- Light sources and doors get their sound when the cell is built; a source's sound lives while the cell is loaded.
- Footsteps - from the distance walked on foot.

### 3.3. Performance

Decoding happens off the game thread. The `mw.fly` flight and `mw.crawl` traversal must not get worse.

## 4. Verification

### 4.1. Automated tests

- WAV and MP3: synthetic files from Python (plus one real file of each encountered kind, if the owner
  allows keeping them outside the repository) - sample count, sample rate, channels, first samples.
- Rules - via fixtures from Python, as in step 11.

### 4.2. Acceptance run

1. `mw.verify_sounds`: all SOUN with a file decode; the list of missing files matches the Python inventory.
2. Run on the island with accelerated time: the log shows region sounds with pauses within the given bounds, background
   sound changes on weather change, music switches tracks.
3. `mw.door_swing_test`: the log shows door opening and closing sounds.
4. `mw.walk`: the log shows footsteps on land and in water.
5. `mw.walk`, `mw.crawl`, `mw.fly`: no worse than step 11, accounting for variance.
6. Python and C++ tests pass.
7. The owner listens himself: Seyda Neen (ambient, footsteps, the office door, a campfire or torch), rain, music.

## 5. Risks

- MP3 without assets. Mitigation: minimp3; if it does not fit - music is dropped from the step, world sounds remain.
- There are no compressed WAVs in the data (inventory: 599 PCM 16-bit files; 526 mono 22050 Hz, 69 mono 44100 Hz, 3 mono 11025 Hz,
  1 stereo 22050 Hz); an ADPCM decoder is not needed. Two SOUN records have no file (`Sound Test`, `spriggan resurrect`).
- Automated sound checking without a human is limited to the log and decoding: "sounds correct" is decided by the owner.
- Packaged builds without a sound device in runs (`-nullrhi` is not used, sound is present) - runs go with sound.

## 6. Data inventory (Muse, verified by Opus)

601 SOUN records, 599 files found, all WAV. 267 DOOR records: 246 with an opening sound, 244 with a closing sound.
676 LIGH records, 101 with a sound. Regions use 42 distinct sounds. There are no sound identifiers without a SOUN record.

## 7. Execution

Local model window of 32768 tokens: Muse tasks - one file with its test at a time, Python first, then C++.

| Part | Executor |
|---|---|
| Sound inventory (SOUN and files, WAV kinds, door and light source sounds) | Muse, verified by Opus |
| `sound_rules.py` (reference) and fixtures | Opus; individual functions - Muse |
| `Data/MwWav`, `Data/MwSoundRules`, SOUN/DOOR/LIGH in the parser, and tests | Muse, verified by Opus |
| `Data/MwMp3` (minimp3 wrapper) | Opus |
| Sound manager, world sources, footsteps, music, commands | Opus; commands and argument parsing - Muse |
| Runs; report - Muse based on facts, verified by Opus | Opus |
