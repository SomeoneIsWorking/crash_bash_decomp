# What the port found

How retail code works where the [Crash Bash port](https://github.com/SomeoneIsWorking/psx-crash-bash) takes it over, with the
evidence for each step. `game/` paths, `S` rows and issue numbers are the port's. The port wrote these before it read this
decomp, so functions stand here by address; [our-names.md](our-names.md) gives the names.

### flow.pad-input — Deliver host pad state through the retail SIO path

- status: re-verified
- deps: runtime.images
- evidence: Class 2 element `0x8006D984`, verifier `0x8003B1BC`, and handler `0x8003B224` own the
  VBlank/SIO chain. Idle/START A/B changes packet `0x80077FBC`, parsed P1 `0x80063A92`, and active-high
  P1 `0x8005133C` while P2 `0x80051394` remains unchanged.
- where: shared psxport SIO/timing owners
- gap:
- notes: Direct guest-buffer injection is rejected.

### flow.menu-cross — Preserve the measured Cross transition

- status: re-verified
- deps: flow.pad-input
- evidence: Active table `0x800B8E28` updates through `0x800B3CA8`; rising-edge `0x80051380`
  accepts Cross `0x4000` at `0x800B3D88-0x800B3D8C` and schedules `0x800B8E50` through
  `0x8009F8A8`.
- where: scene record `0x8009F658`, table `0x800B8E28`
- gap: none for the menu edge itself. The interactive MATCH downstream of that mode is S016.
- notes: START is not an alternate acceptance route. `kAppModeVtable` (`0x8004E0DC`) is NOT the mode
  selector — the scene record at `0x8009F658` is.

### graphics.replay — Replay the draw section with blended inputs

- status: re-verified
- deps: runtime.images
- evidence: `0x80019A60(code, model, flags, object)` is reached only from `0x80019F1C` and `0x8001DD50`
  (Ghidra callers); `0x80019F1C` is called from draw callbacks `0x80021770`/`0x80021990` with
  `entity + 8`. For 0x1000/0x2000/0x4000/0x5000 codes it resolves a mesh record, takes a packet buffer
  from `0x80019094` (free list at `model + parity * 0x28 + 4 + 0xC`, popped in call order) and calls
  `0x800193A8(buffer, vertices, faceList)`, which writes face i at `buffer + i * 40` over
  `{flags, count}` strips ended by count 0xFF and links visible faces into the OT slice at
  `0x800569D8`. 0x3000 codes draw one flat sprite through `0x80029D28`. Every model draw runs in the
  root scene present under `0x80010278`; at t = 1 its replay equals the real chain (S006). A render component starts a new incarnation
  whenever the render template `0x8005A830` is copied into it; the complete copier set (every image
  scanned for `addiu …, 0xA830` and calls to the copiers) is `0x80018F3C`, `0x8001D3B0`, `0x8001D48C`,
  `0x8001D6B4`, `0x8001E0A8`, `0x80021A1C`, `0x80021798`, `0x8002128C` and BOOT's `0x8007EB68`,
  `0x8009440C` (native: one incarnation per scratch entry). The briefing page builder `0x80095BEC` re-fills layer components at
  `0x800A13F4 + layer * 0x1500` through `0x8001D3B0`, then `0x800952F8` sets each from the page record.
- where: `game/frame/draw_section.*`, `game/render/component_motion.*`, `game/render/context_motion.*`
- gap: cuts below scene level (issue 0050). The hub portal's ClearOTagR (`FUN_80030220`, the OTC DMA), the
  texture scrolls (`FUN_80028F28`) and the UI callbacks are replayed (issues 0047-0049).
- notes: The record path makes the guest's GP0 output the picture; nothing here reconstructs it.

### graphics.ui-draws — The 2D UI's draw paths

- status: re-verified
- deps: graphics.replay
- evidence: UI render components draw through their +0x54 callbacks with the component in a0: text
  `0x8001C448` → `0x8001A82C` → `0x800243A0(x, y, string, ...)` when component flag 0x10000000 is set
  (string at component+0x6C); panel `0x8001C690` → `0x8001A6D4(component+0x6C)`, body through
  `0x8001A0D8` then `0x8001A43C`'s left/right/top/bottom quads; quad `0x8001C7FC` → `0x8001A0D8(component
  +0x6C)`. `0x800243A0` walks the string in s2 (one past the glyph at each leaf call), drawing a glyph
  through `0x8002992C` (return `0x80024688`) or `0x80029D28` (`0x800245F4`, `0x80024640`). `0x800248A0`
  draws three digits, hundreds first. BOOT `0x800798A4` draws HUD icons from 8-byte records in s0
  (`0x800996E0`, `0x8009AD54`, four each) and per-player digits from s4 = `0x8009AD74` + 8 * player
  (units first); BOOT `0x800809A0(items, y)` walks 24-byte item records in s4. Every string address
  `0x800243A0` drew over both flow replays held one text.
  Placement (decompiled 2026-11-11): under the component's transform unless flag 0x10000000; then text at
  position x|y, the panel at its +0x6C record's rect, the quad at that record's four corners.
- where: `game/render/component_motion.*` (noted at the three callbacks)
- gap: none for placement.

### presentation.cuts — Scene identity for cuts

- status: in-progress
- deps: flow.menu-cross
- evidence: The process state `0x8005B648`, the mode-selecting scene record `0x8009F658` and the menu
  scene record `0x8009F8A4` each change exactly at a scene enter, which places camera and objects
  afresh; `FrameCut` declares those frames cuts.
- where: `game/frame/frame_cut.{h,cpp}`
- gap: none for object reuse; a re-initialised render component pairs with nothing
  (`graphics.replay`, issue 0037).
