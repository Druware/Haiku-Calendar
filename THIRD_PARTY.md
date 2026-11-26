# Third-party code and provenance

This project is MIT licensed (see `LICENSE`). It follows the rules of the Enhanced Mail repository's `THIRD_PARTY.md`: new files carry `Copyright 2026, Druware.` and the MIT notice; a file derived from Haiku's MIT sources keeps every original copyright line and is listed in a fragment under `docs/third-party/`; nothing is copied or closely paraphrased from GPL, LGPL, MPL or otherwise-licensed projects. `tools/check-provenance.sh` (run by `make`) checks the listed files.

## Vendored code

None. `src/testhook` is a copy of the same author's Settings test hook from the Enhanced Mail repository, and `tests/harness`, `tests/support` and the `tools/` scripts are copies of that repository's; none of them is derived from third-party code.

`src/libcal` is copied from the same author's Enhanced Mail repository (the event subset of `src/kit`, and `src/kit/oauth/Sha256.cpp`) at commit `c29f64a6ebf01fced53c8ee0645650b12e543071`, same license, with the `Em*` names renamed `Cal*`; its tests under `tests/unit/cal_lib` are copied from that repository's `tests/unit/pim` and `tests/unit/pim_store` likewise. None of it is derived from third-party code.
