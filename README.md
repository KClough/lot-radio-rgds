# The Lot Radio for the RG DS Plus

An unofficial app for BananaOS that plays [The Lot Radio](https://www.thelotradio.com/): the live video on the top screen, and the archive of DJ sets on the bottom one. It is not made or endorsed by The Lot Radio.

- **Live:** the video stream, what is on air and what comes next.
- **Sets:** the whole archive, newest or oldest first. Pause, jump by 30 seconds, drag the bar, or go from track to track.
- **Shows, Artists:** the names from A to Z, and the sets of each. Drag along the letters at the side to get far quickly.
- **Staff picks:** in Sets, hold Y or tap **Staff picks** to see only the sets the station picked. The same works on the page of a show or artist. In Shows, Y keeps the shows that have picks, with their number.
- **Search:** sets, shows and artists, with a keyboard on the bottom screen for touch or buttons. X opens it from any list. The numbers next to Sets, Shows and Artists appear while typing.
- **Star tab:** what you heard and your favorites, to the left of Live.
  - **Recent:** the last 100 sets you played for 30 seconds or more, with the time left. Each set goes on where you left it, also after Live or a restart. On Live, the bar at the bottom holds the last unfinished set.
  - **Favorites:** sets, shows and artists. Hold A, or a finger, on one in a list; or tap the star in a set and on the page of a show or artist.
  - **Removing:** hold A on a set in Recent. A removed row can be put back until you leave the list. Clearing all asks first.
- **Visuals:** MilkDrop visuals that move with the music instead of the video, for Live and for sets. A new one comes every 25 seconds. Only the sound is fetched while they are on, which saves data and battery; when the video is turned on again the sound goes on, and the picture follows after a few seconds. The choice is remembered.
- **Sound output:** this device, an AirPlay speaker on the same Wi-Fi, or Bluetooth. X on the Live tab or in a set opens the choice. Left, Right or the volume buttons set the volume of the speaker or headphones.
  - **AirPlay:** the choice is kept for each Wi-Fi network, and a speaker is never tried on another one. If a speaker drops out, the sound goes on here until you choose the speaker again. The picture waits for the speaker, so sound and picture start about three seconds after Play. The volume is the speaker's own, up to 100%. Speakers that ask for a code, such as Apple TV, do not work.
  - **Bluetooth:** headphones and speakers are found, paired and connected from the list; put a new one in pairing mode first. If Bluetooth is off, the app asks before turning it on, and it then stays on in BananaOS. The picture waits for the headphones' delay. Their own buttons work too: play and pause, and in a set the next and previous track. "This device's speaker" disconnects them.
- **Calendar:** the programme day by day, about two weeks back and two ahead, in New York time.

| Button | Lists | A set |
| --- | --- | --- |
| A | Open or play (Live: play or stop) | Pause, play |
| Hold A | A set: favorite, play from the start, remove from Recent. A show or artist: favorite | The same page |
| B | Back, or close (asks first) | Back to the list |
| Up, Down | Move | Scroll the tracks |
| Left, Right | Sets: move five. Names: letter. Calendar: day. Star tab, results: kind | 30 seconds back, on |
| L, R | Previous, next tab | Previous, next track (5 minutes without a track list) |
| Y | Sets: order. Shows: staff picks or all. Live: fill the screen | Fill the screen |
| Hold Y | Sets, a show, an artist: staff picks or all | |
| L2 | Visuals or video, while something plays | The same |
| R2 | Next visual | The same |
| X | Lists: search. Live: sound output | Sound output |
| Start | Pause or play what is on | Pause, play |
| Home | Close the app (asks first; Home again to stay) | The same |
| Select | Go to the set that is on. While Live is on: continue the last unfinished set | Back to the list |

Everything also works by touch. The accent color is the one picked in BananaOS (Settings, or its theme), read when the app starts. The log is `banana/lotradio/log.txt` on the card.

The site has no public API: the app sends the same requests as its pages (see `src/core/lot.h`). A redesign of the site can stop the archive from loading.

Favorites and places are kept on the card, in `banana/lotradio/library.json` and `place.json`. The site marks only sets as staff picks, so the app counts them for each show, which takes a few seconds, and keeps the numbers for a day in `picks.json`. Accounts are not supported. The site gives only the first 1,000 names of its list of artists; the app adds the residents and the artists with the most sets, so some names late in the alphabet are missing. Their sets are still in the archive and under their shows.

## Install

You need an RG DS Plus with BananaOS, Wi-Fi, and about 60 MB free on the card. The original RG DS may work too, but nobody has tried it.

1. Download the file ending in `-rgds.zip` from the [latest release](https://github.com/KClough/lot-radio-rgds/releases/latest).
2. Unzip it into the top folder of the SD card that holds BananaOS, the one with the `roms` and `banana` folders in it. To update, close the app first and let it replace the files.
3. Open **The Lot Radio** from **Apps**.

## Building

GitHub builds, tests and packages every change (`.github/workflows/build.yml`). The ZIP of each build is kept for 30 days under **Actions**.

To make a release: put the new number into `VERSION`, write `docs/releases/<version>.md`, and push a tag such as `v0.3.0`.

To build it yourself: everything runs in Docker on an arm64 computer, such as a Mac with Apple silicon.

1. `docker/run.sh scripts/get-deps.sh` downloads the sources of SDL2, FFmpeg, Mbed TLS and projectM, and checks them against `scripts/deps.sha256`.
2. `docker/run.sh scripts/build-deps.sh aarch64` builds them into `.deps/aarch64`.
3. `docker/run.sh scripts/build-sender.sh` builds `cliairplay`, the AirPlay sender.
4. `docker/run.sh` builds the app and runs its tests.
5. `docker/run.sh scripts/package.sh` makes the ZIP in `dist/`.

## Credits

Built on the player, drawing and platform code of [Banana Air](https://github.com/ievy3/Banana-Air) by Noctil Patchworks (MIT License). Included software and fonts: `packaging/licenses/NOTICE.txt`.
