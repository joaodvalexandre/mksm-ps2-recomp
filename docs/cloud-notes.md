# Cloud notes - 2026-12-09, task 17 (release support, research)

Branch `cloud/2026-12-09-release-support`, from `origin/vu1-native`. Tasks 12-16 were done earlier today on unmerged
branches (`cloud/2026-12-09-save-tool`, `-resume-wrap`, `-second-monitor-sound`, `-text-pack-checker`,
`-text-pack-review`), so this run took 17, the only open one.

## Done (read from the code and public web pages; nothing built or run, no tests needed: only docs changed)
- `docs/research/2026-12-10-release-support.md`: PAL-specific items by feature, a per-release table design, and the list
  of releases with a confidence for each. Task 17 ticked, `docs/MKSM.md` section added.

## Inferred / unverified
- The US ELF name `SLUS_210.87`; that the Greatest Hits and Australian discs are the same build as the standard ones;
  that the US build does not set the PAL flag. No Japanese release was found, but Redump, MobyGames and GameFAQs
  could not be read from here.

## Verify on Windows
1. Hash each disc's ELF you can get (PAL, US, Greatest Hits): `certutil -hashfile SLUS_210.87 SHA256`; equal hashes
   mean the reprint needs nothing.
2. Check Redump (`redump.org/disc/3191` and the US entries) for serials, disc versions and dates.
3. Compare the debug-menu addresses in the note (`0x4C6FD8`/`0x1AAE80` US vs `0x4C72C8`/`0x1AB150` PAL) against a US ELF
   with `tools/ee_disasm.py`.

## Left
- Nothing else open in `docs/CLOUD_TASKS.md`; 12-16 wait for a merge. Next real step: the address table with PAL as its
  only entry (needs a Windows build).
