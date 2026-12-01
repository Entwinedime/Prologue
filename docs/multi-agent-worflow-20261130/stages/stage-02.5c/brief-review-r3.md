# Stage 2.5(c) Round 3 Final Closure Verification Brief (`brief-review-r3.md`)

All 6 Round 2 surgical `Must Fix` items (`MF-R2-01`..`MF-R2-06`) and 3 polish items (`SI-R2-01`..`SI-R2-03`) from [`rulings-r2.md`](rulings-r2.md) have been implemented and verified in [`build-receipt-r2.md`](build-receipt-r2.md).

## Instructions for Round 3 Verification (`review-r3-{neon,carbon,sol}.md`)

1. Read [`rulings-r2.md`](rulings-r2.md), [`build-receipt-r2.md`](build-receipt-r2.md), and the full updated files (`selection.cpp`, `expression.cpp`, `library.cpp`, `diagnostic.cpp`, `release.py`, `increment.py`, `stage1_contracts.cpp`, `stage2_templates.cpp`, `stage2_sglang.cpp`, `stage2.py`, plus full-codebase check privilege per `charter.md` §3.1).
2. Verify from first principles and/or read-only test execution that all 6 `MF-R2-01..06` and `SI-R2-01..03` items are genuinely closed with zero regressions across Stage 1, Stage 2, and Stage 2.5(a/b/c).
3. Strictly read-only on all repository source/build files (write ONLY your assigned `review-r3-*.md` report; clean up any `/tmp/` scratch files; do NOT read peer `review-r3-*.md` reports during blind review; NEVER read/touch `.personal/` or `docs/note.md`).
4. State clearly at the top whether **`Must Fix == 0` (`PASS` to seal & commit Stage 2.5)** or `HOLD`.
