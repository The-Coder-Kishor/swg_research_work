# config.sh: one place for cluster settings and design presets. Sourced by slurm/*.sh and run/*.sh.
# Edit the CLUSTER block for your servers; pick a design with PRESET=<name> (default: tcups).

# ---------------- CLUSTER ----------------
: "${SLURM_PARTITION:=debug}"
: "${SLURM_EXCLUDE:=node01,node04,node05,node08}"   # keep build jobs off the card node
: "${SCRATCH:=/scratch/$USER/swg}"                          # node-local build dir
: "${XHLS_INC:=/home/Xilinx/2025.1/Vitis/include}"          # ap_int.h / hls_stream.h for csim
: "${XRT_ROOT:=/opt/xilinx/xrt}"
: "${CARD_BDF:=0000:02:00.1}"                               # U50 user function on the run server
: "${U50_PLATFORM:=xilinx_u50_gen3x16_xdma_5_202210_1}"
# Toolchain activation (Vitis + XRT). Default: the cluster's `u50` bash function.
toolchain() { source ~/.bashrc >/dev/null 2>&1 || true; u50 >/dev/null 2>&1 || echo "[cfg] warning: 'u50' not found; Vitis/XRT must already be on PATH"; }

# ---------------- DESIGN PRESETS ----------------
# PE = PEs per engine (= max read length L), NB = engines per CU, NK = CUs, engines = NB*NK.
# Peak GCUPS ~= engines * 256 * f_MHz * 0.963 / 1000 (0.963 = measured fill efficiency at L=256).
PRESET=${PRESET:-tcups}
case $PRESET in
  proven)    # measured 523.0 GCUPS @ 264 MHz, exact on 17/17 card runs (2026-11-20)
    DESIGN=swg_short3cs_a; NB=2; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high ;;
  v2_12)     # lean v2 cell, 12 engines: est. 740-781 GCUPS @ 250-264 MHz
    DESIGN=swg_v2; NB=4; NK=3; FREQ=300; PLACE=SSI_SpreadLogic_high ;;
  v2_16)     # 16 engines across both SLRs: est. ~1.0 TCUPS @ 264 MHz (needs <= ~27k LUT/engine)
    DESIGN=swg_v2; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high ;;
  tcups)     # 1.5 TCUPS target: 24 engines x 256 PE @ >= 255 MHz (needs <= ~18k LUT/engine; see README)
    DESIGN=swg_v2; NB=4; NK=6; FREQ=300; PLACE=SSI_SpreadLogic_high ;;
  v3_flat)   # swg_v2 + FillLoop latency bound (no 257-stage PE staircase); iteration 1
    DESIGN=swg_v3_flat; NB=4; NK=6; FREQ=300; PLACE=SSI_SpreadLogic_high ;;
  v3_cell)   # v3_flat + ADiffPES cell (x/y offsets, clamp folded into s'); iteration 2
    DESIGN=swg_v3_cell; NB=4; NK=6; FREQ=300; PLACE=SSI_SpreadLogic_high ;;
  v3_cs)     # v3_cell + 2-way C-slow fill (2 pair streams, 2-stage cell, column carry kept); iteration 3
    DESIGN=swg_v3_cs; NB=4; NK=6; FREQ=300; PLACE=SSI_SpreadLogic_high ;;
  v4_fix)    # v3_cs + compile-time scoring (FIXED_SC), 16 engines as NB4 x NK4; PLAN_1TCUPS lever 2
    DESIGN=swg_v4_fix; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_nb8)    # v4_fix with 8 engines per CU (CU glue amortized over 8, as NW-short), NB8 x NK2 = 16; lever 3
    DESIGN=swg_v4_fix; NB=8; NK=2; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_narrow) # v4_fix + every cell field stored as an unsigned offset at its compile-time width; PLAN_1TCUPS lever 1
    DESIGN=swg_v4_narrow; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_nh)     # v4_narrow + v3_hacc (no per-PE absolute H; H accumulated down the column carry); PLAN_1TCUPS lever 0 on lever 1
    DESIGN=swg_v4_nh; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_ec)     # v4_nh + column-carry max stored relative to the running H (e = cm - hacc): compare/select -> sign of one subtract
    DESIGN=swg_v4_ec; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_ecfo)   # v4_ec + v4_fo per-bank registered store
    DESIGN=swg_v4_ecfo; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_dsph)   # v4_ec + column carry (hacc + relative max, 2 rows) in one DSP48E2 add per 2 PEs, result = the m2 state
    DESIGN=swg_v4_dsph; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_dsfo)   # v4_dsph + v4_fo per-bank registered store
    DESIGN=swg_v4_dsfo; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_ds2)    # v4_dsfo + cell stage 2 (z - U, z - V, z - ci, z - cd, hold) in one DSP48E2 add per 2 PEs, result = cell regs
    DESIGN=swg_v4_ds2; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_qr)     # v4_dsfo + query-staging shift decided one stream turn ahead (qb mux select = register)
    DESIGN=swg_v4_qr; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_ax)     # v4_dsph + slimmer m_axi adapters (4 outstanding, 16-beat bursts; bandwidth use ~1-2 %)
    DESIGN=swg_v4_ax; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_qc)     # v4_qr + credit-based words FIFO (PLAN_2TCUPS C2: full_n off the fill's column counter)
    DESIGN=swg_v4_qc; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_ur)     # v4_qr + pointer store in URAM (both sets per bank in one URAM, walkers read alternate cycles) - PLAN_2TCUPS M2
    DESIGN=swg_v4_ur; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_dqr)    # v4_dsph + v4_qr registered query-staging shift (no v4_fo store)
    DESIGN=swg_v4_dqr; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_sp)     # v4_nh + s'' = max(s, t) folded into the precompute at compile time (sT register and max gone); probe nosp = 3.9k
    DESIGN=swg_v4_sp; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_fifo)   # v4_nh + walker words FIFOs (259 b x 8, 2 per engine, ~790 LUT each as LUTRAM) bound to SRL
    DESIGN=swg_v4_fifo; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_fo)     # v4_nh + per-bank registered store (ph / pipeline-enable fan-out to the 64 store BRAMs broken up)
    DESIGN=swg_v4_fo; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_wp)     # v4_qr + WalkTask w_phase fan-out cut (PLAN_2TCUPS C3: w_phase drives ~1,007 loads on the chip)
    DESIGN=swg_v4_wp; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_nw)     # v4_qr + narrower fill->walker window packets (PLAN_2TCUPS A3: words FIFO read mux ~650 LUT each)
    DESIGN=swg_v4_nw; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_it)     # v4_qr + FillTask in_tok fan-out cut (in_tok ~756 loads/engine, most routed PIPs on the chip)
    DESIGN=swg_v4_it; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_pw)     # v4_qr + store phase st_pws really split per bank (HLS merged v4_fo's identical copies; worst OOC path of v4_qc)
    DESIGN=swg_v4_pw; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_qn)     # v4_qc + v4_nw 1-bank walker windows (OOC 383 MHz, -10.6 % LUT on v4_qr)
    DESIGN=swg_v4_qn; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_qx)     # v4_qc + v4_nw + v4_wp (walker phase fan-out) + v4_pw (per-bank pws): all OOC winners combined
    DESIGN=swg_v4_qx; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_qg)     # v4_qx + store read gated to the one bank a walker packet needs (power: ~1/8 of the store read enables)
    DESIGN=swg_v4_qg; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_qf)     # v4_qx + FillLoop pipeline style=frp (no pipeline-enable fan-out; qx's worst path is that enable)
    DESIGN=swg_v4_qf; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_rl)     # v4_qx + bin flag relocation (course_work lemma A): 3-bit pointers, 48 instead of 64 RAMB36 per engine
    DESIGN=swg_v4_rl; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_wk)     # v4_rl + walker packet register (words FIFO -> pk -> window): cuts the words-FIFO SRL out of the walker
             # step path, the worst-path class of the rl chip (R1g; F2 replication did not help)
    DESIGN=swg_v4_wk; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_wk2)    # v4_wk + walker output register (step -> ob -> outs FIFO): the outs WE no longer depends on the step logic
    DESIGN=swg_v4_wk2; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_wk3)    # v4_wk2 + walker reads only the bank it uses (7/8 of the walker-side BRAM reads gone): VCCINT current cut
    DESIGN=swg_v4_wk3; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_tk)     # v4_wk2 + cheaper max-cell tracker (option 2 of the 2026-12-16 core-current levers)
    DESIGN=swg_v4_tk; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_r2)     # v4_wk2 with 2 rows per PE (option 3: PE128 x 2, vertical chain inside the PE)
    DESIGN=swg_v4_r2; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_nc)     # v4_wk2 without the 2-way C-slow (option 4: one stream per engine, cell in one cycle)
    DESIGN=swg_v4_nc; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_sm)     # v4_wk2 + small register / activity cuts (option 5: store pending word, deskew, staging)
    DESIGN=swg_v4_sm; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_wf2)    # v4_rl with a two-column-per-turn fill (user request 2026-12-07, FAST_WF2 idea): 2 cells / PE / clock
    DESIGN=swg_v4_wf2; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_wf2_12) # v4_wf2 with 12 engines (2 x 6 CUs, 3 per SLR): 16 wf2 engines would need ~690k LUT (79 % of the chip);
             # the card is power-bound anyway, so 12 engines at ~200 MHz reach the same cells/s as 16 at ~150
    DESIGN=swg_v4_wf2; NB=2; NK=6; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_wf2_10) # v4_wf2 with 10 engines (2 x 5 CUs): v4_wf2_12 failed routing (146517, 981k node overlaps)
    DESIGN=swg_v4_wf2; NB=2; NK=5; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_rl20)   # v4_rl with 20 engines: the 3-bit store frees 256 RAMB36 (48 instead of 64 per engine). NB must be a power
             # of two (FAST_TBOUT=3; NB=5 failed, 146261), so 2 engines x 10 CUs, 5 CUs per SLR, HBM ports 0-29
    DESIGN=swg_v4_rl; NB=2; NK=10; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_rm)     # v4_rl with references on the gmem1 m_axi bundle (with the lengths, all read by LoaderR): 3 HBM ports per CU
    DESIGN=swg_v4_rm; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_rm20)   # v4_rm with 20 engines = 2 x 10 CUs (30 of the 32 HBM switch ports; v4_rl20 needed 40, link failed 146268)
    DESIGN=swg_v4_rm; NB=2; NK=10; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_mx2)    # PLAN_1p5T idea 1: the 2-engine CU of the mixed build = v4_rm NB2 compiled as kernel seq_align_b2 (XO only)
    DESIGN=swg_v4_rm; NB=2; NK=2; KNAME=seq_align_b2; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_mx)     # PLAN_1p5T idea 1: 4 x v4_rm NB4 CUs + XO2 = v4_mx2 (K2=seq_align_b2, NK2=2, NB2=2): 20 engines, 10 per SLR, 18 HBM ports
    DESIGN=swg_v4_rm; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_un)     # v4_ur (URAM pointer store + credit FIFO) + v4_nw 1-bank walker windows: frees all store BRAM, smaller engine
    DESIGN=swg_v4_un; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_uh)     # v4_un with half the pointer-store banks in URAM (0..SNBK/2-1), half in BRAM: ~32 RAMB36 + 8 URAM/engine
    DESIGN=swg_v4_uh; NB=4; NK=4; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_un18)   # v4_un at 18 engines (2 per CU x 9 CUs; NB must be a power of two for FAST_TBOUT=3): BRAM no longer caps the engine count
    DESIGN=swg_v4_un; NB=2; NK=9; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_un20)   # v4_un at 20 engines (4 per CU x 5 CUs)
    DESIGN=swg_v4_un; NB=4; NK=5; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_qprobe) # OOC ablation probes of v4_qr (EXTRA_DEFS=-DPROBE_*; OOC_TAG); NB1, measurement only (PLAN_2TCUPS A1)
    DESIGN=swg_v4_qprobe; NB=1; NK=1; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  v4_probe)  # OOC ablation probes of v4_nh (EXTRA_DEFS=-DPROBE_*; OOC_TAG); NB1, measurement only, not a design
    DESIGN=swg_v4_probe; NB=1; NK=1; FREQ=300; PLACE=SSI_SpreadLogic_high; FIXED_SC=${FIXED_SC:-"2 -3 -2 -1"} ;;
  *) echo "[cfg] unknown PRESET=$PRESET (proven|v2_12|v2_16|tcups|v3_flat|v3_cell|v3_cs|v4_fix|v4_nb8|v4_narrow|v4_nh|v4_ec|v4_ecfo|v4_dsph|v4_dsfo|v4_ds2|v4_qr|v4_ax|v4_dqr|v4_ur|v4_sp|v4_fifo|v4_fo|v4_probe|v4_qprobe|v4_qc|v4_wp|v4_nw|v4_it|v4_pw|v4_qn|v4_qx|v4_un|v4_un18|v4_uh|v4_qg|v4_qf|v4_rl|v4_rl20|v4_rm|v4_rm20|v4_mx|v4_mx2)"; return 2 2>/dev/null || exit 2 ;;
esac
PE=${PE:-256}; L=${L:-256}; NB=${NB_OVERRIDE:-$NB}; NK=${NK_OVERRIDE:-$NK}; PLACE=${PLACE_OVERRIDE:-$PLACE}; FREQ=${FREQ_OVERRIDE:-$FREQ}
KERNEL_NAME=${KNAME:-seq_align_multiple_static}   # KNAME (preset): compile the same source under another kernel name
[ -n "${KNAME:-}" ] && EXTRA_DEFS="${EXTRA_DEFS:-} -Dseq_align_multiple_static=$KNAME"
BUILD_NAME=${BUILD_NAME:-${DESIGN}_pe${PE}_nb${NB}_nk${NK}_L${L}}

REPO=${REPO:-$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)}
PY=${PY:-$(command -v python3)}
export REPO PY XHLS_INC PRESET DESIGN NB NK PE L FREQ PLACE BUILD_NAME KERNEL_NAME
# Flags shared by csim, csynth, OOC and the chip build (must match the host build).
DEFS="-DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DPE_NUM=$PE -DN_BLOCKS=$NB -DVPP_CLI -DFAST_IO -DFAST_KB -DFAST_KB_MAX=64 -DFAST_TBOUT=3"
# Compile-time scoring: FIXED_SC="match mismatch open extend" (host sign convention, e.g. "2 -3 -2 -1")
if [ -n "${FIXED_SC:-}" ]; then read _fm _fx _fo _fe <<< "$FIXED_SC"
  EXTRA_DEFS="${EXTRA_DEFS:-} -DSWG_FIXED_SC -DSWG_FM=$_fm -DSWG_FX=$_fx -DSWG_FO=$_fo -DSWG_FE=$_fe"; fi
DEFS="$DEFS ${EXTRA_DEFS:-}"; export FIXED_SC EXTRA_DEFS
INCS="-I$REPO/designs/$DESIGN/kernels/local_affine -I$REPO/designs/$DESIGN/include"
