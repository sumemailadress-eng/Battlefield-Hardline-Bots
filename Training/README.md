# Training data for V0.6.1

Use the main setup program for normal play. The files here are a record of training. Installing the mod does not start a training server.

## What setup uses

The Data folder contains 286 navigation grids, 178 learned data files, 54 route files, 28 door files and one mode profile. Setup installs the profile for Museum Conquest Large only when the map learning matches the bundled baseline and no custom profile exists. It passed the additional confirmation runs. The other candidate files remain available for review. To return to map-wide learning, stop the server and move the Museum file out of Thugbot_profiles. Keep a backup of any later learning before running setup again.

## Finding a run

- [Sessions.csv](Sessions.csv) lists nine sessions and 108 map and mode entries, including partial runs and repeat trials. The latest campaign is [Run-All-20261230-1637](Run-All-20261230-1637). Its plan includes 240 possible pairs. At the pause it had 25 reviews and 26 candidate folders. Chinatown validation was interrupted. The plan includes work still to do.
- [Catalog.csv](Catalog.csv) maps each recorded path to a file relative to the package root with its size and SHA-256. Identical grids share a single copy in Data or Training/ExtraGrids. ServerBackups holds inactive route and learning variants and is excluded from setup.
- Base holds the starting data. Candidate holds training output, including map learning, aim and vehicle data when saved. A review recommendation is a preliminary result. Where present, confirmation.json records the additional check. Only the Museum candidate passed that check.
- [Replays.csv](Replays.csv) lists 395 complete and 36 partial captures. Each gzip file contains one JSON object per recorded frame. Match by session, bot ID and life. Player names, chat, computer settings, worker installations and private server logs are excluded.
- A pass summary records movement and activity. A ten-second active window with less than two metres of travel counts as a stall. More than ten metres of travel ending within three metres of the start counts as a loop. Combat can produce similar movement. Match results vary across spawns and opponents.

## Running more training

See [Training.txt](../Training.txt) for the controls. New sessions are written under the current Windows user's local application data folder. The archived sessions are reference data. The profile tool reads your local sessions and checks that their baseline still matches before activation.
