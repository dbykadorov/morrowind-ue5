# Runtime plan step 12: report

Date: 2026-10-14. Status: accepted by the owner on 2026-10-16. Specification: [2026-10-13-runtime-step12-sound-design.md](../design/2026-10-13-runtime-step12-sound-design.md).

The game now plays sounds from Morrowind's own files: region sounds, background weather sound, thunder with a light flash, doors, light sources with sound, player footsteps, and music; nobody has checked it by ear yet - all checks so far are by log and by decoding.

## What plays

- A sound is played by SOUN record identifier; volume, near and far audibility bounds are taken from the record by the OpenMW rule (volume byte 255 means 1.0; the bounds are multiplied by the game settings 20 and 50; if both bounds are 0, the default values 5 and 40 are used).
- A sound with a position in the world attenuates the way OpenAL is configured in OpenMW: full volume inside the near bound, beyond that the near bound divided by distance, silence past the far bound. Unreal only spreads the sound across the sides; the volume is set every frame by this rule.
- Region sounds: a timer with a random pause from 1.0 to 5.0 seconds (settings), then a roll by the probabilities of the region's sound list (if the probabilities sum to less than 100, there is often no sound - as in OpenMW).
- Background weather sound (looped): for Rain it is "Rain", for Thunderstorm - "rain heavy", for Blizzard - "Blizzard"; the other weathers have none. When the weather changes, the current sound fades to the rain threshold, then the next one rises.
- Thunder: strikes happen by the OpenMW probability rule (frequency 0.4, threshold 0.6); a strike plays one of the sounds Thunder0-Thunder3 and adds a flash to the fog, scattered light and sun colors; the flash fades at a rate of 4 per second.
- Doors: a swinging door plays the opening or closing sound at its own point, starting from the fraction of the sound that corresponds to its angle; the reverse-direction sound is stopped. A travel door plays the opening sound without a position in the world, so it does not cut off when the map changes.
- Light sources with sound (campfires, torches): a looped sound at the source's point; past the far bound it stops and starts again when the listener returns.
- Player footsteps: FootBareLeft / FootBareRight on the ground, FootWaterLeft / FootWaterRight when the feet are in water, Swim Left / Swim Right while swimming.
- Music: the Music/Explore files one after another, a new random order each round, no track twice in a row; MP3 is decoded as it plays.
- Underwater: the looped "Underwater" sound, and world sounds play at volume 0.9 and pitch 0.7.
- Interiors have no background weather sound and no thunder; music does not cut off when the map changes.
- Console commands: mw.sound <id> [volume=<0..1>], mw.sounds, mw.volume [<0..1>], mw.verify_sounds.

## Data

- All three ESMs: 601 SOUN records, 599 files found, all PCM WAV 16-bit (526 mono 22050 Hz, 69 mono 44100 Hz, 3 mono 11025 Hz, 1 stereo 22050 Hz); 2 records without a file ("Sound Test", "spriggan resurrect").
- 267 DOOR records: 246 with an opening sound, 244 with a closing sound. 676 LIGH records, 101 with sound.
- Regions use 42 distinct sounds. There are no sound identifiers without a SOUN record.
- wav.py was run over all 709 WAV files in the owner's Sound folder: the channel count, sample rate and number of samples per channel of each file matched Python's standard wave module.
- MP3: the minimp3 decoder (a single header file, public domain, CC0), in unreal/Source/MorrowindUE/ThirdParty/minimp3, by the owner's decision.

## Differences from OpenMW and simplifications

- Footsteps are counted by distance traveled (one step per 64 Morrowind units), because there is no walk animation yet; OpenMW counts them by animation keys.
- Sounds are decoded on the game thread at first use (WAV files are small); the music file is read from disk on the game thread at the start of a track. The specification required decoding off the game thread.
- Sound stops immediately: there is no half-second fade for the reverse-direction door sound, and no music fade.
- Volume fractions: music 0.5, footsteps 0.2, the rest 1.0 - from memory of the OpenMW default settings; not verified against the OpenMW settings file.
- Reverberation, voices, creature, item and interface sounds, combat music: not part of this step.

## Comparison with the reference

- Reference: tools/tes3tool/sound_rules.py and wav.py, written from the OpenMW sources (tag openmw-0.48.0: soundmanagerimp.cpp, openal_output.cpp, regionsoundselector.cpp, sound_buffer.cpp, door.cpp, light.cpp, npc.cpp, weather.cpp).
- C++ against Python by fixtures: EsmSound (SOUN, DOOR, LIGH), Wav (19 files: 10 parse, 9 give an error with the same text), SoundRules (12 groups, tolerance 1e-9), SoundArgs.
- mw.verify_sounds on the run's content (Morrowind.esm): sounds=430 decoded=429 failed=1; "sound test" was not decoded (the file Sound/Fx/Jetsons Doorbell.wav was not found) - the same single identifier that the Python survey gives for Morrowind.esm (430 SOUN, 429 found). Music: 8 files, all decoded to the end, 1469 seconds total, stereo 44100 Hz; the whole check took 1112 ms.
- MP3 decoding has no automated test (there is no MP3 encoder to make a synthetic file); it was checked only by the mw.verify_sounds command on the owner's 8 files.

## Runs

- Thunderstorm, hour 12, 7000 frames (about 60 real seconds), time not accelerated: "sound weather id=rain heavy volume=1.00"; 3 thunder strikes (Thunder3 flash 0.25, Thunder2 flash 0.50, Thunder0 flash 1.00); 11 region sounds, pauses between 1.33 and 4.86 seconds (settings 1.0-5.0); music started (mx_explore_3.mp3); exit code 0.
- mw.door_swing_test: passed; log "sound door id=Door Latched Two Open open offset=0.00" and "sound door id=Door Latched One Close close offset=0.00".
- mw.walk: passed; the log shows footsteps on the ground (FootBare) and in water (FootWater), the opening sound of travel doors ("Door Latched One Open travel", 4 times), and the fading of the background weather sound when it changes (rain heavy at volume 0.45, then 0.26, then no sound).
- mw.fly, 3 runs: hitches 0, 0, 0; mem_peak_mb 1795-1804 (step 11: 1782-1800); GPU averaged over the segment (over the segments included in the saved output) 5.35-9.09 ms (step 11: 5.5-9.8).
- mw.crawl: cells=1134 failed=2 (ken's test hole, Magas Volar - the same two as in steps 5-11), no crash; median_ms=239 max_ms=484 (step 11: 257 / 475).
- The mw.crawl log has no "not loaded" warnings about sounds; there are no sound system errors or warnings in the logs.
- pytest: 335 passed. UE MorrowindUE tests: 50 tests, 0 failed (new in this step: EsmSound, Wav, SoundRules, SoundArgs).
- Not confirmed by any run: light source sounds (they do not write a line to the log), footsteps while swimming (only ground and water footsteps made it into the log on the mw.walk route), the underwater sound and pitch change, music track change at the end of a track (no run lasted 3 minutes on a single track).
- Nobody has checked anything by ear.

## Step acceptance (section 4.2 of the specification)

| Item | Status |
|---|---|
| 1. mw.verify_sounds: every SOUN record with a file is decoded; the list of missing ones matches the Python survey | done - 429 of 430, the single missing identifier is the same one |
| 2. Run on the island with accelerated time: region sounds with pauses within the given bounds, background sound changes with the weather, music changes tracks | partially done - region sounds and pauses confirmed, background weather sound confirmed (run in a thunderstorm and its fading in the mw.walk run); there was no music track change |
| 3. mw.door_swing_test: opening and closing sounds in the log | done |
| 4. mw.walk: footsteps on the ground and in water in the log | done |
| 5. mw.walk, mw.crawl, mw.fly no worse than step 11 | done - mw.walk passed; mw.fly hitches 0, 0, 0; mw.crawl median 239 ms against 257 ms, the same 2 failed interiors, no crash |
| 6. Python and C++ tests pass | done - pytest 335 passed, UE tests 50 tests 0 failed |
| 7. The owner listens himself | accepted by the owner on 2026-10-16 - Seyda Neen (environment, footsteps, the office door, a campfire or torch), rain, music |

## What remains open

- Acceptance item 7 is closed: the owner listened to the game, the step was accepted on 2026-10-16.
- Not confirmed by a run: light source sounds, footsteps while swimming, the underwater sound and pitch, music track change.
- Sound decoding and music reading on the game thread (the specification required off the game thread).
- There is no fade when a sound stops.
- The volume fractions were taken from memory of the OpenMW default settings, not verified against the file.
- MP3 decoding has no automated test.
- The run's content is only Morrowind.esm (430 of the 601 sounds).

## Tech debt

- From step 11, unchanged: Ashstorm and Blight have no settings, they look like Overcast; they also have no background weather sound.
