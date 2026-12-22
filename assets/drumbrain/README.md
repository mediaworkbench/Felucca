# DrumBrain's drum pattern model

`model.js` is the model of [DrumBrain](https://github.com/mganss/DrumBrain), the drum pattern generator Max for Live
device by Michael Ganss, as it is in that repository at commit `95a7cb479cb8e46ade51378247d1da91b73598b7`: a Lempel-Ziv
continuation dictionary per style (ALL, HOUSE, BREAKS) and instrument (AC, then BD SD LT MT HT RS CP CB CY OH CH), built
from about 250 808 / 909 patterns, which are not part of DrumBrain or of Felucca.

- Licence: MIT, `LICENSES/MIT-DrumBrain.txt` (Copyright (c) 2019 Michael Ganss)
- SHA-256: `85e9cf40e248f123e4cf102d03055a076c82a088494168c0f7114d19d3e84454`

`tools/gen_dbrain.py` turns it into the firmware's flash tables (`build/gen/felucca_dbrain.h`) for a DRUM track's BRAIN
pages (`firmware/src/dbrain.c`); nothing in the model is changed but the rounding of its probabilities.

## The genre styles (HOUSE, TECHNO, HIPHOP, BREAKS)

STYLE's first three values are DrumBrain's model as it is: ALL, 4FLOOR (its "house": a kick on every beat) and BROKEN
(its "breaks": every other pattern). After them come four genre styles. Each is a model of the same form, trained by
`tools/train_dbrain.py`, a port of DrumBrain's own trainer `model.csx` (at the same commit). The port was checked once
against `model.csx` run in .NET on the same patterns, and was identical. Each genre is trained on its patterns alone,
from two files:

- `grooves_uma.txt`: U-MA's grooves (Buenos Aires Front), from
  [buenosairesfront/drumpatterns](https://github.com/buenosairesfront/drumpatterns) at commit
  `ec88848c99e8636bcdff1c109be9ba46aab5f70b`, `extra-patterns.js`.
  - SHA-256 `e7bf18b2cab37d2048a4f3b9bffa75f8a746a0f18b5bf4c227753f50e0fcea6a`.
  - Licence: CC BY-SA 4.0 (its LICENSE §2), `LICENSES/CC-BY-SA-4.0.txt`.
  - Genres: House → HOUSE, Techno → TECHNO, Hip Hop → HIPHOP, Jungle and Drum and Bass → BREAKS.
  - Ratchets are single hits.
  - Not used: Jungle grooves whose kick is one of its "Classics", which §3 leaves out as third-party. Its other styles
    are not used either.
  - `tools/uma_import.py extra-patterns.js` writes the file again (node evaluates the upstream file). The build does not
    run it.
- `grooves.txt`: our own patterns, about 24 per genre, GPL-3.0-only. They are written from the genres' idioms and none
  is transcribed from a record.

The format: `#` starts a comment.

- A pattern is a line `STYLE NAME` (STYLE: HOUSE, TECHNO, HIPHOP or BREAKS), followed by one row for each instrument that
  plays, in the form `KEY STEPS`, and ends at a blank line.
- KEY is one of DrumBrain's instruments: AC (the step's accent) BD SD LT MT HT RS CP CB CY OH CH.
- STEPS is 16 or 32 characters, the same length for every row of a pattern: `.` rest, `x` hit, `X` high hit (that lane's
  accent), `f` flam (DrumBrain's 0, 1, 2, 5).
- Within a genre, file order is training order, and the model depends on it (DrumBrain's parse does). A new pattern
  goes after its genre's last one, which leaves the other genres as they were.
