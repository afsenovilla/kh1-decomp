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

## The Tombi-Decomp / 2Tombi2Decomp method here

The owner's two finished decomps (github.com/afsenovilla/Tombi-Decomp and 2Tombi2Decomp, AGENTS.md in each) are the
model for this one. What carries over to ee-gcc:

- Only byte-identical C counts. Register-pinned locals (`register T x asm("$N")`) and empty asm barriers
  (`asm("" : "=r"(x) : "0"(x));`) are allowed there when the rest follows; flag them in the file.
- The barrier on a just-copied pointer, and setting a loop's locals in another order before the loop, took
  **001c62a0 from 14 to 10 words** (s146__001c62a0_10w_barrier.c). About 9,000 further compiles over the order,
  pins, barriers and how d, the loop base and the loop test are written gave nothing lower.
- To bring over once the overlay files are here: 2Tombi2Decomp's order of work (families of exact copies first, then
  siblings, then near misses) and its register-choice search (tools/regswap.py: declaration order, `do { } while (0)`
  wraps, parameter copies). Here gb and wm share most of their code, so each match should be tried on its twin.
- Hand-written assembly in the original counts as done when marked as such ("asm by design"); 2Tombi2Decomp does it only
  with proof from the instructions themselves.
