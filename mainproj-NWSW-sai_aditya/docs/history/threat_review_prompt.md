# Prompt for a web Claude session: adversarial literature review (used 2026-10-13)

The web session replied that the claim was unverifiable rather than false, found no overlapping paper, and flagged DP-HLS, AnySeq/GPU and Ben Abdelhamid and Yamaguchi (ARC 2020) as the main threats. Its notes that Sarkar and Ghosh's abstract and FPGASW's figures were unverified were wrong for us: both papers were read in full (`lit review/`, `docs/`). Verified follow-ups are in `HANDOFF.md` under "Literature check".

```
You are an adversarial literature reviewer for a hardware accelerator project. Your job is to FIND THREATS: prior work that already did what we claim, or that would make our claim look weak to a reviewer or professor. I do not want only Smith-Waterman (SW) papers. Search thoroughly, and say plainly when you cannot access something. Never invent citations: give a URL for every item and quote the abstract sentence that supports each fact.

OUR PROJECT (a student project, FPGA course, Alveo U50 with HBM2)
- Algorithm: exact global alignment (Needleman-Wunsch, NW), AFFINE gaps, FULL traceback (the alignment path is returned, not just the score), DNA (2-bit symbols). Scoring: match +2, mismatch -1, gap open 3, gap extend 1.
- Design: hand-written Verilog systolic arrays. Each PE uses a difference-encoded recurrence with 4-bit values (62 LUT, 25 FF per PE). Each array has 25 PEs, per-PE on-chip traceback RAMs (double-banked), and a traceback state machine. 80 arrays (2,000 PEs) behind a dispatcher; HLS mover kernels stream pairs to and from HBM.
- Pair size supported: up to 200 x 256 characters (on-chip traceback).
- MEASURED: bit-exact against a C reference (scores and every path operation) in simulation and hardware emulation; the 80-array design routes on the U50 platform shell at 300 MHz with timing met (WNS +0.023 ns); hand-RTL PE is about 8x smaller than our HLS version; the shell leaves 2,232 RAMB18 sites for user logic.
- SIMULATED ESTIMATE (cycles from RTL simulation times the routed clock): 520 GCUPS at 200 x 200, 491 at 150 x 150 (800 pairs each).
- HYPOTHETICAL TARGET: assume that when we run on the card we measure at least 500 GCUPS (end to end, full-matrix cells m x n, traceback and host transfers included) for pairs of 150-200 characters. This has NOT happened yet. Treat it as the claim to attack.

THE CLAIM WE WANT TO TEST
"To our knowledge, no published FPGA design does exact global (NW) affine-gap alignment with full traceback at >= 500 GCUPS (full-matrix cell updates, end to end) on a current HBM-equipped card, with a routed/measured result."

WHAT WE ALREADY FOUND (verify these and look beyond them)
- FPGASW (Fei 2018): Smith-Waterman, affine, traceback; 105.9 GCUPS off-chip, 76.8 on-chip (<512 chars), Virtex-7.
- Ben Abdelhamid & Yamaguchi, ARC 2020: block-based systolic array on HBM2 FPGA, Smith-Waterman, 429.39 GCUPS; abstract mentions no traceback.
- Sarkar & Ghosh, IEEE TCAD 2024 and TVLSI 2020: parallel traceback; 128 GCUPS is a computed peak (PEs x clock); Virtex-7 / Virtex-5; linear gaps.
- DP-HLS (UCSD, 2024): global affine with traceback on a VU9P; throughput from co-simulation cycle counts; we derived about 187 GCUPS.
- WFA-FPGA / "Surfing the Wavefront" (ISCAS 2022): up to 2,876 effective GCUPS on an Alveo U250, no hardware traceback, different algorithm.
- UniMAP thesis 2020: 579 GCUPS global affine, synthesis only, no traceback mentioned.
- HAVAC (U50): 1,739 GCUPS, ungapped profile-HMM score-only filter.

SEARCH PLAN (do all of it)
1. Papers on FPGA/ASIC/CGRA accelerators for global / Needleman-Wunsch / semi-global / end-to-end alignment with affine gaps AND traceback, 2015-2026. Include linear-gap designs.
2. Anything on HBM FPGAs (Alveo U50, U55C, U280, U250, VCK5000, Intel Stratix 10 MX / Agilex M) doing pairwise DP alignment, with or without traceback.
3. Use of difference-based DP encodings (Suzuki-Kasahara, ksw2, Myers-style deltas, bounded differences) in hardware (FPGA/ASIC).
4. Multi-array / many-small-arrays designs for many short pairwise alignments, and per-PE on-chip traceback memories.
5. DP accelerator frameworks and ASICs (GenDP, Darwin/GACT, GenASM, SeGraM, TALCO, Scrooge, DP-HLS, ABSW and similar).
6. Snowball: papers citing FPGASW, DP-HLS, Sarkar & Ghosh TCAD 2024, Ben Abdelhamid ARC 2020. Check arXiv, bioRxiv, DBLP, Semantic Scholar, IEEE Xplore, ACM DL, Springer, and FCCM / FPL / FPT / ASAP / TRETS / TCAD / TVLSI / Bioinformatics.

FOR EVERY CANDIDATE GIVE
title, authors, year, venue, URL; algorithm (NW / SW / semi-global / WFA / edit distance); gap model; device (FPGA part, ASIC node); measured on hardware vs synthesis vs computed peak; traceback included (yes/no/unknown); pair/sequence lengths; GCUPS and how counted; a quote from the abstract; and a THREAT RATING (none / weak / medium / severe) with a one-line reason.

THEN ANSWER
A. Is the claim above true, false, or unverifiable from what you could access? List what you could not read.
B. The three most dangerous prior works for us and exactly why.
C. Which parts of our design could a reviewer call non-novel, with citations.
D. Is this publishable as an accelerator paper (realistic venues)? What experiments would reviewers demand that we do not have yet?
E. A confidence level for each answer, and anything I should check by hand.
```
