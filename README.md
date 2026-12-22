# fooyin-plex

Browse and play the music on your [Plex Media Server](https://www.plex.tv) from
[fooyin](https://github.com/fooyin/fooyin). You sign in with a short code at **plex.tv/link**,
so your Plex password never goes through fooyin.

## Features

- **Sign in with plex.tv/link.** The plugin shows a 4-character code. Enter it at
  [plex.tv/link](https://plex.tv/link) and you're signed in. Sign-in survives restarts.
- **All your servers.** Owned and shared servers are found through your Plex account. For each one the
  plugin tries the local address first, then remote, then Plex's relay, and uses the first that answers.
- **Plex Browser.** Browse each music library by artist, album or playlist (smart playlists included),
  with a filter box. Use it in its own window (*Library → Plex Browser*) or add it to your layout
  (*Layout → Edit Layout*, then *Library → Plex Browser*).
- **Play like local files.** Double-click a track to play its album or playlist from that track. Or
  right-click to *Play*, *Add to current playlist*, *Send to new playlist* or *Add to playback queue*.
  You can also drag rows onto any fooyin playlist.
- **Original quality.** Files stream as they are on the server (FLAC stays FLAC) and are decoded by
  fooyin's own decoder, with seeking.
- **Artwork and tags.** Album art and artist images come from Plex. Title, artists, album, track and
  disc numbers, year, genres and your Plex star rating are filled in.
- **Play counts.** Tracks are marked played on Plex once 90% has been heard. You can turn this off in
  the settings.

## Getting started

1. Install the plugin (below) and restart fooyin.
2. Open **Library → Plex Settings…** and click **Sign in with plex.tv/link…**.
3. Go to [plex.tv/link](https://plex.tv/link), sign in to Plex if asked, and enter the code shown.
   Your servers appear in the dialog within a few seconds.
4. Open **Library → Plex Browser**.

## Install

`dist/fooyin-plex-linux-x64.fyplugin` is built for fooyin **0.16.x** on Linux x64. Install it from
fooyin's plugin settings (*Settings → Plugins → Install*). You can also unpack the `.so` inside it into
`~/.local/lib/fooyin/plugins/`. For the Flatpak version, use
`~/.var/app/org.fooyin.fooyin/.local/lib/fooyin/plugins/`.

fooyin only loads plugins built for the same plugin interface version (`org.fooyin.fooyin.plugin/2`
for 0.16), so rebuild the plugin for other fooyin versions.

## How it works

Tracks from Plex are added to playlists with addresses like:

```
plex://<server id>/library/parts/1234/1600000000/file.flac?track=5678&album=5677&artist=5600
```

These name the server and the file, not a network address or a password. When a track plays, the plugin
looks up the server's current address and your access token, then hands the stream to fooyin's normal
HTTP playback. So playlists keep working when the server's address changes, and they contain no
credentials.

The sign-in token is kept in fooyin's account store. Plex needs the token in the stream URL, so if a
stream fails, fooyin's log line about it will include the token. Don't paste those log lines publicly.

## Limitations

- No transcoding yet: files stream in their original format, which needs enough bandwidth for lossless
  files over remote or relay connections.
- Large lists load in full when opened (for example 40,000 tracks in an "All Music" playlist). This
  works, but it takes a moment.
- Tracks are not added to fooyin's own library, so fooyin's library tree and search don't show them.
  Use the Plex Browser instead.

## Building

The release build uses Ubuntu 24.04 in Docker, the same environment fooyin's Linux packages and SDK are
built in:

```sh
tools/docker-build.sh   # downloads the fooyin 0.16.2 SDK, builds, runs tests, packages
```

The result is `build-docker/fooyin-plex-linux-x64.fyplugin`. To build against a local SDK instead:

```sh
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=/path/to/fooyin-sdk
cmake --build build && ctest --test-dir build && cmake --build build --target package_plugin
```

## License

GPL-3.0-or-later, like fooyin. See [COPYING](COPYING).

Not affiliated with or endorsed by Plex, Inc.
