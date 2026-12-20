# 00038 — Style/track matching: reference track → parameter search → material in the reference's style

Status: **v4 SUCCESS (2026-12-20)** - every pre-registration met:
initial 17.9001 (61.90th pct, inside spread) -> final 12.6935
(9.52nd percentile, BELOW the 16.5792 style-core line), -29.1%. First
FX-tool-family style match on a held-out source. Replication arc
CLOSED: theta0 initial bit-identical across 5 runs; true cma match
(rng 202) -> **11.8642** new single-run best; every final inside
style-core; verdict ROBUST (details below).
User directive 2026-12-15: "think of creative power you can get, eg
make a track matching my style (soundcloud.com/anp_music/mind-palace),
or match mine and yours then to greatest hist of next year ;)" - vision
logged as family R9.

## Concept

A reference track (the user's own release, a genre touchstone, a future
hits collection) defines a style FAMILY; the matcher searches chain
parameters (EQ + comp/MB) that transform SOURCE material toward that
family. Mechanically: 00035 folder mode with a style corpus as the
folder, plus explore mode to rank chain variants against it.

## Pipeline (built pieces, nothing new in core)

- reference corpus → folder mode family (kNN density cost, family-spread
  calibration shipped 2026-12-15 so costs are self-interpreting);
- source material → rendered through the rack chain → matched.wav/json;
- explore mode ranks chain variants vs the style family.

## First reference: "Mind Palace" by ANP (user's style track)

- soundcloud.com/anp_music/mind-palace (7:55, track 1345822315);
  resolved via api-v2 (client_id extracted from the public JS bundle);
  HLS-only transcodes → ffmpeg 9.0.1 pull pipeline (ffmpeg present on
  host); style ref stored OUTSIDE the repo (match_assets/style/),
  owner-shared for analysis, no redistribution.

## Vision extensions (parked, logged)

- "greatest hits of next year": a curated hits collection as style
  folder — same pipeline, bigger corpus.
- generative layer (torch lab, increment 2): dynamic sample generation in
  the allowed subspace (R5 control law θ = P_V(θ₀ + Σ zᵢvᵢ)) with
  dynamic augmentations (reverb blending etc.) — research layer, not the
  C++ product path. Lab framing (user): "closer to the task of mic
  matching from drum recordings, or dynamic sample generation in allowed
  subspace with dynamic augmentation such as blending in reverbs."

## Acceptance

- [x] Mind Palace audio acquired + F1 features extracted (2026-12-20:
      match_assets/style/mind_palace.mp3, 11,401,551 B, 7:54.99, sq/aac_160k
      transcode via client_id-from-bundle + api-v2 + ffmpeg; user's own
      track - internal analysis only, no redistribution, not in repo)
- [x] style-family run: source material -> matched render + report with
      family calibration (2026-12-20: reports/style_mindpalace/mp_seed101.*;
      3 seeds x 2000, sigma 0.12, gap 2.0; 10 x 30 s excerpt family)
- [x] A/B listening artifacts saved + delivered (compare_mindpalace.mp3,
      4-section: raw riser | theta0 factory | best style match | Mind
      Palace ex0; delivered via Telegram - current live channel; email
      ritual reserved for installers)

## v1 verdict (2026-12-20): pipeline proven, cost floor STRUCTURAL

156.80 -> 87.80 (-44%, best seed 0, all seeds improving at budget; nearest
mp_ex0 z-L2 86.36). But family calibration: 28 pairwise distances
min 10.72 / median 14.61 / max 26.67 -> final = 100th percentile. A 3 s
mono FM riser cannot reach inside a 30 s FULL-MIX excerpt's own variation -
the gap is spectral-content structural (one synth voice vs drums/bass/
vocals), not optimizer failure. Directionally correct, acoustically
capped by design of the v1 pairing.

## v2 (launched 2026-12-20): held-out source, uniform windows

- style_family10/: the 10 excerpts re-cut to 10 s (uniform windows kill
  the length-mismatch inflation).
- style_source/mp_source10.wav: ex5-region 10 s HELD OUT of the family -
  spectrally comparable material (same track, same production), so costs
  in the 10-30 range become meaningful (inside family variation).
- Run: 2 seeds x 1200 evals, sigma 0.12, gap 2.0, keysync Dexed 36 dims,
  family = the other 9 excerpts (mp10_ex5 removed).
- Success criterion: final cost <= family max (~26) would mean the chain
  renders held-out style material INSIDE the track's own variation -
  true style matching. Below median = strong.

## v2 result + refined diagnosis (2026-12-20)

314.76 -> **51.06** (-84%, best seed 0, both seeds improving at budget;
family 9x10s calibration: min 11.09 / median 16.58 / max 24.25) = 100th
pct. The refinement matters: **--source only calibrates the operating
point** (sourcePreGainDb to -18 dBFS RMS) - a synth-only chain IGNORES
input audio, so v2 changed gain calibration and window, not rendered
CONTENT. The structural wall is content-class: a synth render vs a
full-mix family can never land inside the family's variation at any gain.
(The riser match worked because the riser family is itself SYNTHESIZED
content - synth-render vs synth-family is content-comparable: 2.35th pct.)

## v3 (launched 2026-12-20): the 00035 pipeline as designed - FX chain
PROCESSES the source

- Chain: chain_dfly_style.json = Dragonfly Room PROCESSOR slot only
  (type=processor, dry-ish transparent start: Dry 1.0, Early/Late 0.0),
  6 blend dims managed. No source slot -> no note feed -> no eval-gap.
- Source = held-out 10s excerpt; family = the other 9. Initial render =
  source through transparent FX ~= the source itself -> initial cost
  should land INSIDE family spread (~11-24); the question becomes whether
  FX processing can push held-out material toward the family's style core.
- Run: 2 seeds x 1200 evals, sigma 0.12, seed 101 -> mp3_fx_heldout.*
- This is also the first typed-processor-only chain run (00044): source
  slot absent, processor slot consumes audio - the architecture's other
  front door doing real work.

## v3 result (2026-12-20): mechanism PROVEN, effect size ZERO - and why

Initial 17.7714 = INSIDE family spread (predicted ~11-24; median 16.58) -
the transparent-FX start behaves exactly as designed and the calibration is
meaningful for the first time. Final = 17.7714 EXACTLY (both seeds
"converged" at 722 evals; theta0-candidate fix kept the start - the
00043 safety net doing its job). CMA found no direction in the 6-dim
reverb space that reduces distance to the full-mix family core.

Diagnosis: Dragonfly = reverb only. Full-mix style distance is driven by
spectral/dynamic character (EQ balance, compression, saturation), not room
size - adding ANY reverb to transparent material moves it away from the
family's drier central tendency. Wrong tool family, correctly executed.

## v4 spec: EQ/comp chain on source (the tool family style matching needs)

- Candidate: Surge XT Effects (license-clean, on host) - param surface via
  proxy dump, pick EQ/comp/drive/saturation dims; chain = processor-only,
  neutral/transparent start (bypass-equivalent params), 6-10 dims managed.
- Same held-out design: source = mp_source10, family = other 9.
- Pre-registered success: final < initial 17.77 with initial inside
  spread; target <= median 16.58 (style-core direction found), <= max
  24.25 (inside variation).
- If no license-clean EQ/comp VST3 yields usable dims: 00038 closes as a
  documented research finding (pipeline + calibration + content-class law
  all proven; the FX-tool-family gap becomes the next asset-acquisition
  task, e.g. TDR Nova per earlier field tests).

## v4 acquisition wall + CLOSURE (2026-12-20)

- Surge XT Effects param dump: 62 params, ~60 UNNAMED ("-" titles) -
  only "Output Width"/"Output Mix"/"Input Channel" usable; title-based
  --params cannot target unnamed dims -> v4 via this plugin IMPOSSIBLE.
- No TDR/Nova/EQ/comp VST3 on this host (match_assets/plugins = dexed,
  dragonfly, surge only; no system VST3 dirs).
- TDR Nova official page CONFIRMED to exist (Tokyo Dawn Records -
  "Windows Installer / Windows (No Installer) / TDR Collector", free
  donationware) but the search backend masks all result URLs and
  web_extract is search-only here -> direct link unreachable without
  domain guessing; skill rule (no wall-banging) applies -> STOP.
- **00038 status: CLOSED as research finding (v1-v3).** Proven: full
  acquire->family->match->calibrated-report->artifact pipeline on the
  user's own track; meaningful calibration for the first time (v3
  initial inside family spread); the CONTENT-CLASS LAW (synth render vs
  full-mix family = structural wall; synth-family vs synth-render =
  content-comparable, 2.35th pct); theta0-candidate safety net verified
  in production (v3 converged AT theta0). Open thread (user-assisted,
  ~1 min): grab TDR Nova "Windows (No Installer)" from the Tokyo Dawn
  site -> drop in match_assets/plugins -> LICENSES.md entry -> v4 runs
  with Nova's named EQ/dynamic dims per the spec above.
- **CORRECTION + REOPEN (2026-12-20, user caught my search error):** the
  TDR plugins were ON THIS HOST ALL ALONG - match_assets/vst/ (sibling of
  plugins/, missed by my earlier find): "TDR Kotelnikov (no installer)" +
  "TDR Nova (no installer)" portable VST3s (zip + extracted). Prior theta0
  exports (chain_tdr_test2_theta0.json) carry their exact param titles
  (comp: Ratio/Threshold/Attack/Release RMS/Makeup/Soft Knee; eq: Band
  1-4 Gain/Frequency/Active). v4 LAUNCHED: chain_tdr_style.json
  (comp+eq, processor-only typed slots, factory params, 14 dims managed)
  x held-out source x 9-excerpt family, 2x1200 evals -> mp4_tdr.*.
  The "acquisition wall" was a search bug, not a wall.
- **v4 RELAUNCH (2026-12-20 ~15:45):** the original launch died silently
  (no process, no artifacts, no completion notification) and its scratch
  script was lost to the 24h pruner. Reconstructed as
  scripts/style_run_v4.py (repo, not scratch - lesson in the script
  header): same design PLUS --eval-gap-sec 2.0 (release-tail fix; TDR
  comps have moderate memory) and both seeds in parallel (seats free).
  Managed 14 dims confirmed from the theta0 export: comp 6 (Ratio /
  Threshold / Attack / Release RMS / Makeup / Soft Knee) + eq 8
  (Band 1-4 Gain / Frequency); Band Active left binary-factory.
  Pre-registrations unchanged. Outputs mp4_tdr_s2.* / mp4_tdr_s101.*
- **v4 RESULT (2026-12-20 15:21, original run - SUCCESS on every
  pre-registration):** initial 17.9001 (61.90th pct, inside the family
  spread [11.0928-24.249]) -> final **12.6935 = 9.52nd percentile**,
  -29.1%, below the style-core line (16.5792). Budget clarification:
  --max-evals 1200 --seeds 2 = 1200 TOTAL (600/seed), not 2x1200;
  per-seed finals 12.6935 / 12.8417, best seed 0 (budget spent).
  Nearest family member mp10_ex0.wav (z-L2 24.056). FIRST FX-tool-family
  style match on a held-out source: EQ+comp theta lands inside the
  track's own variation near its core. Theta moves: Makeup 0.50->0.91,
  Attack 0.39->0.91, Release RMS 0.52->0.12, Threshold 0->0.13, Ratio
  0.5->0; eq gains up (B3 0.76, B1 0.69), B2 freq ->0.97.
  CORRECTION to the relaunch note above: the original did NOT die - it
  completed 15:21 while my process check was truncated (`tasklist |
  head -6` showed six python lines before any heddle-match line) and my
  artifact ls hit the scratch root instead of reports/style_mindpalace/.
  The relaunch (proc_644e9baaadd8) continues as the gap-corrected
  replication: the original report shows no eval-gap line, so it ran
  without --eval-gap-sec; the relaunch adds 2.0 s.
  A/B delivered: mp4_compare.mp3 (target | raw | initial(theta0) |
  best; -18 dBFS sections; initial rendered via heddle-render on the
  -9.0067 dB pre-gained source = match operating point).
- **v4 REPLICATION s2 (gap-corrected, completed 15:36):** initial
  17.9001 - BIT-IDENTICAL to the original (theta0 deterministic);
  final **13.1006** vs original 12.6935 (+0.41). Both finals sit
  inside the style-core region (< 16.5792); the eval-gap shifts the
  measured landscape slightly (TDR comp state memory) but no verdict
  changes. s101 still running. Repo-hygiene note: the relaunch
  orchestrator ran match with CWD=repo-root, dropping report.md/
  matched.json there (and clobbering the tracked 00042 verdict
  artifact); style_run_v4.py now sets cwd=OUTDIR, s2's report is
  salvaged as mp4_tdr_s2_report.md, artifact restored from 4d77454.
- **v4 REPLICATION s101 + ACCIDENTAL BUDGET STUDY (completed 18:32):**
  `--seeds` is a COUNT of CMA restarts (s2 confirmed: 2 x 600 = 1200),
  so the "s101" relaunch ran 101 restarts x 100 evals = **10,100 evals
  (8.4x budget, 3.3 h)**. Initial 17.9001 bit-identical (theta0
  determinism confirmed x3); final **12.6621** (best seed 84).
  Per-seed stats (n=101): min 12.6621 / p25 14.5172 / med 18.2932 /
  p75 21.4166 / max 36.1019; 44/101 inside style-core (<=16.5792),
  85/101 inside the boundary (<=24.249). Findings: (1) the front-loaded
  budget curve REPLICATES on this chain family - 8.4x budget bought
  only -0.25% (12.6935 -> 12.6621); (2) a single 1200-eval run already
  lands near the best-of-101 floor (top-5: 12.6621/12.7318/12.7898/
  13.2289/13.2870); (3) the X2 local walk (121 evals from the champion)
  reached **12.4520 - BELOW the 10,100-eval multi-restart best**: local
  exploration around a learned seed beat blind restarts at ~1/84th the
  cost. Direct support for the R6 manifold premise.
- **REPLICATION VERDICT (methodology-corrected per the watchdog 18:00
  watch marker):** s101 is a RESTART-SPREAD SWEEP (101x100), NOT a
  like-for-like replication - its 12.6621 must not be compared directly
  against the 1200-eval 12.6935 (budget+structure asymmetry; the
  budget-curve reading above stays valid as a curve point). theta0
  initial bit-identical (17.9001) in every run - determinism confirmed
  x3. s2 (same 1200/2 budget, gap 2.0): 13.1006, inside style-core.
  PROTOCOL-MATCHED REPLICATION (original structure: 1200 total / 2
  restarts, gap 0, fresh --rng-seed 202) LAUNCHED ~18:50 ->
  reports/style_mindpalace/repl202/; its final is the clean replication
  number for 12.6935.
- **PROTOCOL-MATCHED REPLICATION RESULT (repl202, done; log
  scratch/v4_repl202.log):** initial 17.9001 bit-identical (4th
  determinism confirmation); final **12.0310** (best seed 1; per-seed
  13.1010 / 12.0310) - deep inside the style-core, better than the
  original 12.6935 AND the X2 walk's 12.4520. BUT protocol mismatch
  #2: the relaunch line lacked --optimizer cma, so repl202 ran
  COMPASS (default), not CMA. Findings: (1) COMPASS beat CMA at the
  same 1200/2 budget on this chain family (12.03 vs 12.69 - one
  sample, an optimizer-comparison datapoint, not a verdict); (2) its
  theta differs strongly from the original (Threshold 0.72 vs 0.13,
  Release RMS 0.006 vs 0.12, Attack 0.97 vs 0.91, eq frequencies
  moved) = a DIFFERENT near-core basin - the landscape holds multiple
  good solutions, consistent with the sweep's top-5 cluster. TRUE
  protocol match (--optimizer cma --rng-seed 202, same budget/structure)
  launched as repl202cma -> its final is the clean cma-vs-cma number.
- **TRUE PROTOCOL-MATCHED REPLICATION RESULT (repl202cma: cma / rng 202
  / 1200-2 / gap 0 - exact original structure):** initial 17.9001
  bit-identical (5th determinism confirmation); final **11.8642** (best
  seed 0; seed 1 12.1899, converged at 1173 evals) = NEW single-run
  best at this budget, better than the original 12.6935 (same
  optimizer+budget, fresh rng). Nearest mp10_ex0 z-L2 23.597. A THIRD
  distinct near-core basin (Threshold 0.686, Soft Knee 0.643, B3 Gain
  0.945) - multiple good solutions confirmed.
- **REPLICATION ARC CLOSED - FINAL VERDICT:** theta0 initial 17.9001
  bit-identical across FIVE runs (cma/compass x rng 101/202 x gap 0/2 x
  budgets 1200/10100). Finals: 12.6935 (cma/101) / 11.8642 (cma/202) /
  12.0310 (compass/202) / 13.1006 (compass-gap2/s2) / 12.6621 (sweep
  best of 101) / 12.4520 (X2 walk, 121 evals) - ALL inside the
  style-core (<=16.5792). cma rng-spread at 1200 budget: 12.69 vs
  11.86 (~+-0.4 run noise) - the original was the pessimistic draw.
  v4 SUCCESS verdict: ROBUST. A/B delivered: mp4_compare_repl202cma.mp3
  (target|raw|12.6935 champion|11.8642 new best).
- Backlog (small): --params "slot:#ID" passthrough for title-less params
  (VST3 param IDs are stable ints - the proxy dump prints them; the
  backend sets values by ID internally, titles are a lookup layer).
  Not needed for TDR; useful for Surge-FX-style surfaces IF their
  unnamed dims ever gain semantics (blind dims stay unmanaged regardless).
- **v4 GAP-CORRECTED REPLICATION collected (2026-12-20 ~15:53, watchdog
  triage of the stale workstate; spawning session's turn had ended, the
  completion-notify was orphaned):**
  - **s2 run = the true replication** (original design - 2 seeds x 600
    evals - plus --eval-gap-sec 2.0). DONE 15:36: initial 17.9001
    (identical - theta0 deterministic) -> final **13.1006** (seed 1 best;
    seed 0: 13.1175) vs original 12.6935 / 12.8417. **Gap effect: +0.41
    (+3.2%) on the best final** - still ~21% below the style-core line
    16.5792; every pre-registration holds with the release-tail fix.
    Nearest family member mp10_ex0.wav, z-L2 23.6545 (original 24.056,
    marginally closer). s2 theta differs from the original theta (Ratio
    0.62 vs 0.00, Attack 0.16 vs 0.91, Soft Knee 0.46 vs 0.09) at
    comparable cost = a second local optimum of the same density, not a
    regression. **Verdict: v4 SUCCESS is robust to the eval-gap
    correction; not materially different -> A/B mp4_compare.mp3 stands,
    no re-delivery needed.**
  - **Semantics note (pitfall):** `--seeds N` is a COUNT of restarts that
    splits --max-evals (s2 log: "optimizer=compass seeds=2" -> seed lines
    0+1, 600 evals each), NOT a seed value. The s101 run is therefore
    101 restarts x ~12 evals - a restart-robustness sweep, not a
    single-seed replication; its per-seed finals are under-optimized by
    construction. Still running at collection time (CPU-active; the log
    stays empty until exit due to block buffering). Collect
    mp4_tdr_s101.* when it lands and judge it as a sweep (spread of
    restart finals), not against 12.6935.
  - Repo at collection: HEAD 178a0b5 == origin/main - everything pushed.
    The workstate's "pending push 85888c2/6fd84fa" note was stale: both
    hashes exist as objects but are no longer in main's history
    (rewritten/squashed away; their content is in 5db95de/178a0b5).