# Zero-dependency seeded algebraic verification

Generate valid values constructively. Choose bounded regimes up front and construct state transitions, legal graphs, or well-shaped expressions directly. Force representatives for important degenerate and boundary cases, then mutate one fact at a time to produce auditable invalid inputs. Check that each generated family actually reaches the intended branch.

Use `std::mt19937_64` or `random.Random` with a fixed default seed. Accept `PROLOGUE_PBT_SEED` as an integer replay override. Report seed, case index, law, and complete replayable fixture on failure. Pin a minimized failing case when available. Batch cross-language checks in existing consumers.

| Kernel | Property and independent oracle |
| --- | --- |
| Wire codec and canonical digest | Compare typed trees and exact float bits, including signed zero and subnormals. Use an independent decimal formatter or frozen canonical bytes and hash the domain prefix plus preimage with a separate implementation. Exercise key permutations and exact invalid boundaries. |
| Join and memoization | Compare all permutations and both parenthesizations, plus duplicate insertion. Compute expected facts from finite sets or a case table. Check complete diagnostics and witnesses. Compare memo on and off and assert a real cache hit. |
| Graph projection and extraction | Generate the native anchor DAG before wire IDs. Compute reference closure with BFS or Floyd–Warshall. Build the projected adjacency from **edges ∪ work**, since work intervals carry causality. Compare reachability in both directions on retained boundaries and count charges by scope, lane and work kind. Require cases that coarsen and cases that preserve a protected cut. |
| Template and cost specialization | Derive expected counts, endpoints, and geometry from a simple closed-form model. Probe admitted and rejected guard, map, narrowing, and packing cases. A definite cycle requires a concrete admitted witness. |
| Lifecycle and publication | Build a small event or set oracle for selection, orthogonal retirement, qualification and receipt union. Fault-inject before and after the pointer swap. Verify cleanup order, surviving generation and exception provenance through the consumer interface. |

A codec echoed by itself or a graph oracle reconstructed from the production evidence only checks self-consistency. Use source fixture facts for the expected result and production output for the actual result. Keep assertions active in Release test runners and measure the final suite with both supported Python versions.
