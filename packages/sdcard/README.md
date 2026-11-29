# sdcard

```text
vendor/                 pinned prebuilt files (tracked)
  hbmenu.nro            ounce-hbmenu (kaiHEN 20261128.1)
  game/main             ounce-hbloader (kaiHEN 20261128.1)
  hen/main              kaiHEN HEN (Switch 1 titles)
  ro/main               kaiHEN RO
  bootstrap.bin         kaiHEN bootstrap
  lib/*.so              kaiHEN 20261128.1 shared libraries
  system.json           kaiHEN library versions
  hen-options.txt       kaiHEN options
  ounceshell/ounceshell.nro  OunceShell app (kaiHEN 20261128.1)
  plugins/ftpd.nso      optional local FTP plugin (not in the release zip)
licenses/               third-party license texts
contents/               generated staging (gitignored)
```

Stage and copy:

```sh
python3 packages/sdcard/stage.py
cp -R packages/sdcard/contents/* /Volumes/<SD>/
```

The resulting SD layout:

```text
/hbmenu.nro
/kaihen/bootstrap.bin
/kaihen/bin/game/main
/kaihen/bin/hen/main
/kaihen/bin/ro/main
/kaihen/lib/...
/kaihen/system.json
/kaihen/hen-options.txt
/switch/ounceshell/ounceshell.nro
/kaihen/plugins/ftpd.nso   (optional, local test only)
/licenses/...
```

## hbloader and fsp-ldr

`game/main` is the kaiHEN 20261128.1 `nx-hbloader`. It passes HEN's fsp-ldr
root to launched NROs. Older hbloaders do not, so KaiDump reports
"ExeFS access is unavailable" even when the kaiHEN protocol is current.
Update `game/main` from the release SD zip when this changes.

## Switch 1 titles

`hen/main` carries the [kaihen-switch1-titles][s1] change: holding R on a
Switch 1 game opens hbmenu in that game's process, without needing a Switch 2
game first. Stock HEN only armed Switch 2 content attributes, so an R-held
Switch 1 launch just started the game.

The first R-launch of a Switch 1 game builds the shared donor package on the
console (`/kaihen/bin/s1/default.nsp`, about 15 seconds, the game starts
normally while it is written). Every R-launch after that opens hbmenu. The
package contains that game's own code, so it is built from your copy and is
not something to share. A game can also have its own package at
`/kaihen/bin/s1/<program ID>.nsp`, which HEN prefers. HEN records the
hbloader's hash in `/kaihen/bin/s1/default.stamp`; when `game/main` changes,
it clears every donor on the next boot so the next R-launch rebuilds them.
Delete a donor file yourself to force a rebuild for the same hbloader.

[s1]: https://github.com/ignotusbucius/kaihen-switch1-titles

## LayeredFS

`hen/main` also carries the upstream LayeredFS support added in 20261128.1.
Game mods go in `/kaihen/contents/<folder ID>/`, in the same layout as
Atmosphère. A Switch 2 game uses its `04` program ID with the last three
digits set to `000`; a Switch 1 game without a Switch 2 Edition uses its
`01` title ID. See the kaiHEN `layeredfs/README.md` for `romfs/`, `exefs/`,
`exefs.nsp`, and IPS/NRO patch details.

`kaihen/system.json` lists the shared libraries in `kaihen/lib` with their
versions and SHA-256. Keep it with the libraries it describes.

## hbmenu version

`hbmenu.nro` is from the **kaiHEN 20261128.1** release. It includes the
language fix introduced in 20261116 (no `setMakeLanguage` lookup) and the
load-failure explanations added for the 20261127 release.

If you replace the file yourself, take it from a kaiHEN release, not from a
raw ounce-hbmenu checkout: the Switch 2 build needs portlibs that the plain
devkitPro image does not ship.

OunceShell is included as `/switch/ounceshell/ounceshell.nro`; it is a hbmenu
app, not a background service. The separate `kaihen/plugins/ftpd.nso` is the
background FTP plugin and stays local-test-only; the release SD zip excludes
it.
