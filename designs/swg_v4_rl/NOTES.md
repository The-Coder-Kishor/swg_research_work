swg_v4_rl: v4_qx + bin flag relocation (3-bit pointers)
- Hypothesis (course_work lemma A, exact on the card in the SWG-long design): store each cell's OUTGOING gap flags
  (nI = fio, nD = fdo, both computed in that cell's stage 2) instead of the incoming fL/fU. LEFT (H = I) forces
  nI = extend, UP forces nD = extend, so 8 codes = 3 bits. Store 128 -> 96 b words: 64 -> 48 RAMB36/engine; fI/fb/fLm/fUm
  registers become dead; deskew and walker windows -25 %.
- Walker: an INS step leaves state PI, a DEL step PD; the cell moved into resolves it (nI / nD of that cell: extend
  -> INS / DEL step, open -> MM step on that cell). Emitted path codes identical to qx. Flags at row/col 0 are never
  needed (r == 0 / c == 0 stops before moving).
- csim 146179 CSIM_PASS (46 runs, all mutants caught), cosim 146180 COSIM_PASS, OOC 146181, chip 146182 (after csim+cosim).
