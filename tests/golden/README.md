# Golden Surface

`surface.json` pins the external surfaces of the reference release:

- backend export names (22) and backend identity/runtime SHA-256;
- proxy export tables for all six proxy names (19 / 182 / 254 / 8 / 22 / 20);
- documented binary defaults (notably `marker_scale=3` from the binary);
- tracked event count and factory INI name.

Regenerate only from a matching reference release with
`scripts/verify_fidelity.py` helpers; changes must be reviewed against
binary evidence. No binary payloads are stored here.
