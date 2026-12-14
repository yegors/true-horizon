# Versions and releases

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

Every build of the panel and the pod names itself: a version, and the commit it was built from. This page says how the name is made, where to read it, and how to cut a release. No release has been tagged yet.

## The name

~~~text
0.1.0-dev+a1b2c3d4.dirty
~~~

| Part | Means |
| --- | --- |
| `0.1.0` | The version, as [semantic versioning](https://semver.org) writes it. The panel and the pod share one, because they are flashed together. It is kept by hand on one line of [FirmwareVersion.h](../../firmware/libraries/PodLink/src/FirmwareVersion.h) and nowhere else. |
| `-dev` | Work towards that version, after the release before it. A release has no suffix. |
| `+a1b2c3d4` | The first eight characters of the Git commit the build was made from. |
| `.dirty` | `firmware/` held changes that were not committed when the build was made. |
| `+unknown` | The build was not stamped (below), so it cannot say which commit it is. |
| `+simulated` | Not a board: the desktop checks and the panel in a browser say this, so they come out the same every time. |

The numbers move like this:

- **The third number** for a fix that changes nothing a pilot or an installer was told.
- **The second number** for a new or changed function, and for any change that needs both boards flashed together or a card rebuilt.
- **The first number** stays 0 until the display has flown and stage 1 of [the certification track](../certification/README.md) is finished.

## Where to read it

| Where | What it shows |
| --- | --- |
| The panel | **Settings → Blackbox → This session**, the **Firmware** row: `0.1.0-dev · a1b2c3d4`. [Blackbox](../systems/blackbox.md#on-the-panel) |
| The panel's USB port | The first line of the [start-up report](diagnostics.md#start-up-report), printed when start-up ends and again on `b`. |
| A blackbox log | The `BOOT` record of every session. `python tools/blackbox.py info <log>` prints it on the log's first line. [Blackbox](../systems/blackbox.md) |
| The pod's USB port | A `# True Horizon pod` line when the pod starts. |

## Stamp a build

The commit is not in any committed file. Just before a build, write it down for the compiler:

~~~text
python tools/version.py --stamp
~~~

This writes `FirmwareStamp.h` beside the version header. Git ignores it. Then compile within ten minutes, as [Getting started](getting-started.md#flash-both-together) shows.

The firmware believes a stamp for ten minutes only. A stamp left from an earlier build would name a commit the code no longer is, so a file compiled later than that says `unknown`. So does a build made with no stamp, or outside a Git checkout. `python tools/version.py` alone prints the name a build made now would carry.

A stamp describes the checkout at the moment it is written. Edit a file after stamping and build without stamping again, and the build can still carry the old name: within the ten minutes, or for longer when the edit does not make the compiler read the stamp again. So stamp before every build, and build a release with `--clean`.

## Cut a release

A release is a commit on `main` with a tag, built from a clean checkout.

1. **Check the commit.** Run the [full checks](testing.md#repository-checks) on the commit you are releasing and record the results.
2. **Set the version.** In `FirmwareVersion.h`, remove `-dev` from the version. Commit that change alone.
3. **Tag it.** `git tag -a true-horizon-v0.1.0 -m "True Horizon 0.1.0"`, with the version you set.
4. **Check it is a release.** `python tools/version.py --release` fails unless the version has no suffix, nothing in `firmware/` is uncommitted, and the tag is on this commit.
5. **Build and flash both boards.** `python tools/version.py --stamp`, then compile both sketches with `--clean` added and flash them. **Settings → Blackbox → This session** must read the version and the commit, with no `dirty` and no `unknown`.
6. **Keep the build.** Keep `.build/panel` and `.build/pod` with the tag's name: `tools/blackbox.py crash` needs that build's `.elf` to turn a recorded crash into a source line.
7. **Open the next version.** Set the version to the next one with `-dev`, commit, and push the commits and the tag.

## Checks

The desktop checks hold the version to its form, and read the blackbox log they record: its `BOOT` record and its start-up report line must carry the version in `FirmwareVersion.h` (`tools/version.py --check`). The GitHub Actions workflow stamps the firmware before compiling each board.
