# Stage 2.5(c) Round 4 Final Sign-Off Verification Brief (`brief-review-r4.md`)

All 5 Round 3 surgical items (`MF-R3-01`..`MF-R3-05`) and §1.6 assertion tightenings from [`rulings-r3.md`](rulings-r3.md) have been implemented and verified in [`build-receipt-r3.md`](build-receipt-r3.md).

## Instructions for Round 4 Final Verification (`review-r4-{neon,carbon,sol}.md`)

1. Read [`rulings-r3.md`](rulings-r3.md), [`build-receipt-r3.md`](build-receipt-r3.md), and the updated files (`selection.cpp`, `library.cpp`, `schema.py`, `release.py`, `stage1_contracts.cpp`, `stage2_templates.cpp`, `stage2_sglang.cpp`, `stage2.py`, plus full-codebase check privilege per `charter.md` §3.1).
2. Verify from first principles and/or read-only container checks that all 5 `MF-R3-01..05` items and §1.6 tightenings are cleanly closed with zero regressions.
3. Strictly read-only on all repository source/build files (write ONLY your assigned `review-r4-*.md` report; clean up any `/tmp/` scratch files; do NOT read peer `review-r4-*.md` reports during blind review; NEVER read/touch `.personal/` or `docs/note.md`).
4. State clearly at the top whether **`Must Fix == 0` (`PASS` to seal & commit Stage 2.5)** or `HOLD`.
