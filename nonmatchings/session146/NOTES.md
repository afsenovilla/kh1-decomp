# Session 146 notes (no game ELF at hand)

- `tools/matching/noelf_check.py`: scores drafts of the main ELF's unmatched functions against the
  committed exports in shift/unmatched/ (words and relocations), so no ELF is needed. Without arguments it
  scores every row of shift/drafts.tsv. It agrees with the recorded counts of 001c62a0 (14), 00200e28 (23)
  and the old 00265608 draft (4); the three large ones read 4 to 62 words higher than their headers.
- **sceGsDefDispEnv: 4 -> 0** (s146__00265608_0w_pins.c). Writing `(w + 2559) / w` again in the h0 != 1
  blocks, rather than reusing one local, moves the off[] loads to where the original has them. This is a
  candidate until `make` passes with the ELF: then move it to src/sdk/gcc991111/ and remove its export and
  drafts.tsv row. Two locals are still register-pinned. Without pins: 2 words (s146__00265608_2w_natural.c);
  over 20,000 compiles (all 1,680 OR trees, temporaries, operand and statement order) gave nothing lower.
- 00200e28: about 2,100 climb steps with long statement moves, two of the four runs starting from the
  packet fields in address order: still 23.
