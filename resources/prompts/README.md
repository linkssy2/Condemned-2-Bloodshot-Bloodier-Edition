# Controller prompt artwork

These authored PlayStation and Nintendo button sheets use the game's worn, shaded controller-button presentation. They are presentation artwork, not playable game data. Each transparent RGBA PNG is a 4 by 4 sheet.

The PlayStation sheet uses physical south/east/west/north Cross/Circle/Square/Triangle buttons. Nintendo's corresponding physical positions are B/A/Y/X. The game's Xbox glyphs remain native.

The converter generates two DualSense symbols in place of the sheet's third-row Options and Share cells. Options has three bars above a right-leaning button. Create has three rays above a left-leaning button. SDL maps these buttons to Start and Back, so the game continues to use `PS_Options` and `PS_Back` for the title and objectives. The touchpad is unused.

Image generation receipts, 2026-11-29:

- PlayStation initial sheet: `exec-5c015cd3-aa45-4e68-85bc-c594730c5b82.png`.
- PlayStation final sheet, Share/Create correction: `exec-50ed3eea-109a-438d-a9d2-478fd63ea3cc.png`.
- Nintendo sheet: `exec-dc5754d7-4434-4946-9f1a-1e32fc86cea0.png`.
- Generation session: `01a2118d-d502-73a2-8c41-2defb3b0bc4b`.

The sheets were created with the built-in Imagegen tool. The original Xbox 360 dialogue prompt screenshot was a style reference; the initial PlayStation sheet was the Switch style reference and the edit target for the final Back-symbol correction. No native button pixels were copied into these generated sheets.

To regenerate the embedded engineering asset, run:

```text
python tools/build_controller_prompt_art.py
python tools/build_controller_prompt_art.py --check
```

The converter uses only the Python standard library. It validates PNG CRCs, decodes RGBA scanlines, crops each cell to its alpha bounds, and resizes it with alpha-weighted area filtering. The original button proportions and transparency are retained. The largest dimension is 60 pixels; paired-trigger prompts combine the actual two trigger images without drawing a replacement symbol. The resulting pixels are losslessly RLE encoded and Base85 embedded in `src/common/controller_prompt_pixels.h`, alongside source SHA-256 hashes. This avoids a runtime PNG dependency or loose runtime artwork files.

At startup, `settings_menu.cpp` installs those pixels in a custom rectangle in ImGui's existing RGBA font atlas. The same data are available to the GPS texture replacement. Both Windows and Linux use the existing atlas upload path.

## Generation prompts

PlayStation generation, transparent background:

> Create a production GAME UI SPRITE ATLAS of PlayStation controller button prompts for Condemned 2 Bloodshot: Bloodier Edition. The reference is STYLE ONLY: match the original Xbox 360 A button and D-pad prompts at bottom right: bevelled silver rim, glossy slightly worn enamel/plastic face, restrained gritty texture, bright legible embossed glyph, small upper-left specular highlight, subtle dark lower bevel. Replace Xbox symbols with PlayStation controls. Output ONLY a square transparent 1024x1024 PNG atlas, no screenshot, no background, no captions/headings/watermark. EXACT 4 columns by 4 rows of 256x256 equal cells, each icon centered at cell center, entire silhouette contained in central 176x176 pixels with generous transparent padding; no icon crosses cell boundary. All faces straight-on orthographic, consistent rim thickness and lighting. Row1 left to right: blue CROSS symbol on dark charcoal round button, red CIRCLE outline on dark charcoal round button, pink SQUARE outline on dark charcoal round button, green TRIANGLE outline on dark charcoal round button. These are symbols, not text names. Row2: silver shoulder-button plaque 'L1', 'R1', 'L2', 'R2', each clearly centred embossed dark text with worn pale silver face. Row3: dark slightly domed round stick-click button 'L3', same 'R3', dark small horizontal menu button with exact text 'OPTIONS', dark rectangular touchpad icon with four small dots and NO text. Row4: metallic circular D-pad with only UP and DOWN directional arrowheads lit amber, metallic circular D-pad with only LEFT and RIGHT directional arrowheads lit amber, left analog stick movement icon embossed 'L' with four small amber direction arrowheads, right analog stick movement icon embossed 'R' with four small amber direction arrowheads. Each cell exactly one distinct icon. Icon edges clean and alpha transparent. Style faithful late-2000s game UI assets, dimensional and textured, not flat vector, no colored glow outside icons.

PlayStation final correction, transparent background:

> Edit this production 4x4 transparent controller sprite atlas. Change ONLY the icon in row3 column4, currently the dark button with four square dots. Replace those four square dots with an embossed pale silver SHARE symbol: three small round nodes, two at upper-right and lower-right connected by thin diagonal lines to one node at middle-left. This indicates the small Share/Create/Back system button, NOT a touchpad. Preserve its dark rectangular bevelled button shape, texture and rim. Absolutely preserve all other15icons, their exact labels, locations, colors, size and glossy worn originalXbox360-style material. Preserve square canvas, 4x4 grid and fully transparent background. No additional labels or text.

Nintendo generation, transparent background:

> Create matching NINTENDO SWITCH game controller prompt sprite atlas. Reference image is STYLE AND GRID REFERENCE ONLY: exactly its bevelled silver rims, dark glossy worn charcoal enamel, embossed legible glyphs, late-2000s Xbox360-style game UI. Output ONLY square transparent PNG 4x4 equal cells. Preserve generous clear margins, no background, captions, watermark or layout decorations. Every icon centered in its own equal cell, all shapes contained inside cell with padding. Row1 left to right: round charcoal buttons with large white letters B, A, Y, X (Nintendo physical bottom, right, left, top respectively). Do not use Xbox colored face buttons. Row2: pale worn silver shoulder plaques with clearly embossed dark exact text L, R, ZL, ZR. Row3: dark domed round stick click buttons LS and RS, round dark PLUS symbol button, round dark MINUS symbol button. Row4: matching circular metal D-pad with UP and DOWN arrowheads amber, circular D-pad with LEFT and RIGHT arrowheads amber, dark rounded left stick movement icon with embossed L and four amber arrowheads, same with R and four amber arrowheads. Match sizes and lighting of corresponding reference cells; clean transparent alpha edges. These are production sprites, straight-on orthographic. Each cell contains one icon, no icon crosses cell boundary.
