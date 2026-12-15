## Summary

_What does this pull request change, and why?_


## Type of change

- [ ] Bug fix
- [ ] New feature

## Testing

> [!IMPORTANT]
> "It builds" is not "it works in game". Fill in every game you tested with. Write "not tested" where it applies.<br/>
> New game support must include zoom compensation if any kind of FOV change can happen (most common being aiming down sights)<br/>
> Make sure changes don't break working controllers/games <br/>
> Do not edit GAMES.md, changes there are made only before a new release. Add any notes for GAMES.md in a comment here.   


| Game (and store/build) | Engine | Controller | USB / BT | Steam Input on / off | Result |
|---|---|---|---|---|---|
|  |  |  |  |  |  |

- [ ] `bash tools/test-gyro4all.sh` passes (build + unit tests)
- [ ] The x86 build still builds (`ARCH=x86 bash tools/build-gyro4all.sh`), if the change touches code it uses
- [ ] Tested with Steam Input both off and on

_Anything you could not test, and why:_


## Checklist

- [ ] No game files, extracted assets, decompiled output or third-party build artifacts are committed
- [ ] No local system paths, user names, device hardware addresses or other personal data in code, comments or docs
- [ ] The version in `src/CMakeLists.txt` is unchanged (the maintainer bumps it)
- [ ] User docs updated if behaviour or settings changed (`docs/`, `README.md`)

## Additional context

_Logs (`Gyro4All.log`, `Gyro4All-probe.log`), screenshots or anything else reviewers should know._
