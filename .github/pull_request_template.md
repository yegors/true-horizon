## What this does

<!-- One change, said plainly: what it does and why. -->

## How it was checked

- [ ] Reviewed staged files and images for private data and ran `python tools/check_private.py --staged`
- [ ] The desktop checks pass (`tests/run.sh` or `tests/run.ps1`)
- [ ] Both sketches compile, if `firmware/` changed
- [ ] I compared simulated flights for changes to the display or audio and summarized the result below
- [ ] Screen comparisons use simulated data and contain no personal details
- [ ] The rule's page, its number and its test changed together, if a rule changed
- [ ] The showcase's pictures are redrawn, if a screen on it changed (`python web/build.py --refresh`)

## What it does not do

<!-- What is left out, what is not tested, what a reviewer should look at hardest. -->
