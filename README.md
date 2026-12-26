# The Lot Radio for the RG DS Plus

An unofficial app for BananaOS that plays [The Lot Radio](https://www.thelotradio.com/): the live video on the top screen, and the archive of DJ sets on the bottom one. It is not made or endorsed by The Lot Radio.

- **Live:** the video stream, what is on air and what comes next.
- **Sets:** the whole archive, newest or oldest first. Pause, jump by 30 seconds, drag the bar, or go from track to track.
- **Shows, Artists:** the names from A to Z, and the sets of each. Drag along the letters at the side to get far quickly.
- **Search:** sets, shows and artists, with a keyboard on the bottom screen for touch or buttons. X opens it from any list. The numbers next to Sets, Shows and Artists appear while typing.
- **Visuals:** MilkDrop visuals that move with the music instead of the video, for Live and for sets. A new one comes every 25 seconds. Only the sound is fetched while they are on, which saves data and battery; when the video is turned on again the sound goes on, and the picture follows after a few seconds. The choice is remembered.
- **Sound output:** this device, an AirPlay speaker on the same Wi-Fi, or Bluetooth. X on the Live tab or in a set opens the choice. Left, Right or the volume buttons set the volume of the speaker or headphones.
  - **AirPlay:** the choice is kept. The picture waits for the speaker, so sound and picture start about three seconds after Play. The volume is the speaker's own, up to 100%. Speakers that ask for a code, such as Apple TV, do not work.
  - **Bluetooth:** headphones and speakers are found, paired and connected from the list; put a new one in pairing mode first. If Bluetooth is off, the app asks before turning it on, and it then stays on in BananaOS. The picture waits for the headphones' delay. Their own buttons work too: play and pause, and in a set the next and previous track. "This device's speaker" disconnects them.
- **Calendar:** the programme day by day, about two weeks back and two ahead, in New York time.

| Button | Lists | A set |
| --- | --- | --- |
| A | Open or play (Live: play or stop) | Pause, play |
| B | Back, or close (asks first) | Back to the list |
| Up, Down | Move | Scroll the tracks |
| Left, Right | Sets: move five. Names: letter. Calendar: day | 30 seconds back, on |
| L, R | Previous, next tab | Previous, next track (5 minutes without a track list) |
| Y | Sets: order. Live: fill the screen | Fill the screen |
| L2 | Visuals or video, while something plays | The same |
| R2 | Next visual | The same |
| X | Lists: search. Live: sound output | Sound output |
| Start | Pause or play what is on | Pause, play |
| Home | Close the app (asks first; Home again to stay) | The same |
| Select | Go to the set that is on | Back to the list |

Everything also works by touch. The accent color is the one picked in BananaOS (Settings, or its theme), read when the app starts. The log is `banana/lotradio/log.txt` on the card.

The site has no public API: the app sends the same requests as its pages (see `src/core/lot.h`). A redesign of the site can stop the archive from loading.

Not in this version: favorites and accounts. The site gives only the first 1,000 names of its list of artists; the app adds the residents and the artists with the most sets, so some names late in the alphabet are missing. Their sets are still in the archive and under their shows.

## Building

Everything runs in Docker on an arm64 computer, such as a Mac with Apple silicon.

1. Put these files into `.deps/dl`. Their hashes are in `scripts/deps.sha256`.
   - [SDL2 2.32.10](https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.tar.gz) (for linking only)
   - [FFmpeg 7.1.3](https://ffmpeg.org/releases/ffmpeg-7.1.3.tar.xz)
   - [Mbed TLS 3.6.8](https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2)
   - [projectM 4.1.8](https://github.com/projectM-visualizer/projectm/releases/download/v4.1.8/libprojectM-4.1.8.tar.gz)
2. `docker/run.sh scripts/build-deps.sh aarch64` builds the libraries into `.deps/aarch64`.
3. Build `cliairplay`, the AirPlay sender, as described in `packaging/licenses/cliairplay-build.sh`, and put it into `.deps/aarch64/bin`.
4. `docker/run.sh` builds the app and runs its tests.
5. `docker/run.sh scripts/package.sh` makes the ZIP in `dist/`. Unzip it into the top folder of the BananaOS card.

## Credits

Built on the player, drawing and platform code of [Banana Air](https://github.com/ievy3/Banana-Air) by Noctil Patchworks (MIT License). Included software and fonts: `packaging/licenses/NOTICE.txt`.
