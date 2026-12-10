# scripts/

Build-support scripts: stdlib-only Python that runs on Python ≥ 3.8, both on the host and inside the ESP-IDF container.

Tests (host Python, no container needed):

```bash
python3 -m unittest discover -s scripts -p 'test_*.py' -v
```

## version_gen.py

Resolves the firmware version from `../VERSION` and git. The root `CMakeLists.txt` runs it at configure time and sets `PROJECT_VER` from its output, which ESP-IDF embeds in the app descriptor and logs at boot (`App version:`). The rules are in `CLAUDE.md` § Release workflow, and the contract in `.docs/tasks/completed/T-002-versioning.md`.

Run it standalone to see what a build would get:

```bash
python3 scripts/version_gen.py           # e.g. 1.0.0-dev.42; exit 3 means git was unusable and it fell back to -dev.0,
                                         # exit 2 that VERSION isn't X.Y.Z (configure fails)
python3 scripts/version_gen.py --deps    # the files whose change re-runs CMake configure
```

T-004's `next_tag.py` imports `read_base_version`, `validate_base_version` and `VERSION_TAG_RE` from it.
