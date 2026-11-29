# Wrist electronics enclosure: project handoff

## Goal

Create a wearable enclosure for a BLE board, OLED, LiPo battery and push button,
printed on a Bambu Lab printer using PLA. The model is editable in OpenSCAD.
The user wants a two-piece, 20 mm watch strap with spring bars, for an
approximately 170 mm wrist.

The current model is a **prototype**, not a physically tested or safety-rated
wearable. The enclosure is not water- or sweat-resistant.

## User decisions and requirements

- USB-C must be accessible through the enclosure.
- Connect the OLED and BLE board with directly soldered wires, without pin headers.
- Use a removable lid with small M2 self-tapping screws.
- Provide slots/guides for the components rather than relying solely on adhesive.
- Include a 6 x 6 x 5 mm, two-pin normally-open push button, held in a slot,
  with its actuator accessible from outside.
- The battery was confirmed to be approximately 35 x 30 x 5 mm, excluding
  wires and plug.
- Redesign the original box into a more wearable shape; use a two-piece,
  20 mm spring-bar watch strap. Approximate wrist circumference: 170 mm.

## Components and source information

All dimensions are in millimeters unless otherwise stated. Source drawings and
the actual physical parts should be checked before finalizing the design.

### OLED display

- User-provided drawing:
  https://ae-pic-a1.aliexpress-media.com/kf/S2b6f926202bd4901a709e4014075dd60U.png
- 0.91 inch, 128 x 32 pixels.
- PCB: 38.00 +/- 0.5 long x 12.00 +/- 0.5 wide; PCB thickness 1.20.
- OLED outline: 30.00 +/- 0.2 x 11.50 +/- 0.2.
- Viewing area (V.A.): 24.38 x 7.58. Active area (A.A.): 22.38 x 5.58.
- Drawing states maximum overall thickness 2.60.
- Four connector holes at one end, 2.54 mm pitch. The drawing does not show
  dedicated mounting holes.
- The drawing places the 30 mm OLED outline about 5 mm from one PCB end and
  3 mm from the other. The current model accounts for the 1 mm offset from
  the PCB center. Verify the actual glass and active-area positions.

### BLE board

- User-provided mechanical model directory:
  `C:\Users\temel\Downloads\ble_board`
- Files observed there:
  - `XIAO-nRF52840 v15.step`
  - `top.dxf`
  - `bottom.dxf`
  - `XIAO-nRF52840_2023-Jun-02_08-50-46AM-000_CustomizedView56582366354.png`
  - `XIAO-nRF52840_2023-May-29_10-38-12PM-000_CustomizedView20313148104.png`
- The STEP model and reference images show a Seeed Studio XIAO nRF52840 board.
- STEP-derived PCB bounding dimensions are approximately 20.955 x 17.780 x
  1.25. The USB-C socket extends approximately 1.53 past the PCB end.
- The model has a USB-C port and solder pads; additional wires and solder
  volumes are not represented in the mechanical model. Check their clearance.

### LiPo battery

- User-provided datasheet:
  https://cdn-shop.adafruit.com/product-files/1578/Datasheet.pdf
- Drawing on page 5: 35 +/- 0.1 x 30 +/- 0.1 x 5.0 +/- 0.1, excluding
  the wires and plug; 100 mm wire length and JST PH-2P plug shown.
- Datasheet identifies a nominal 3.7 V, 500 mAh cell with protection circuitry.
  Its cover/drawing names model 503035, while its product-type section also
  names LP-523334. Use the actual measured battery and confirm its identity.
- The user confirmed the approximately 35 x 30 x 5 mm physical size.
- Check plug polarity and charger compatibility separately; the enclosure
  model does not establish the electrical connections or charging safety.
- Do not compress, puncture, or expose the cell to sharp edges or fasteners.
  Secure it with suitable non-conductive tape. Use the removable divider to
  separate it from the electronics, and provide room for leads and connector.

### Push button

- User-provided reference image:
  https://www.electrocomponentes.es/13669-product_main/mini-pulsador-para-pcb-6x6x5mm-2-pines-largos-spst-no-negro.jpg
- Two-pin, normally-open tactile switch. Drawing shows a 6 x 6 mm body, 5 mm
  total height to plunger top, 3.5 mm body height and 6 mm long pins.
- Drawing indicates a roughly 3.6 mm diameter actuator and 0.65 mm pins.
  It also shows a 5.25 mm pin dimension; verify the exact measurement and
  position on the actual part.
- The design uses the switch's own plunger through a 4.1 mm lid opening,
  rather than a separate printed actuator.
- Trim and insulate the switch pins so they remain above the divider; check
  clearance to the soldered leads and prevent accidental shorts.

## Current wrist enclosure

Source model: `wrist_enclosure.scad`

Print files:

- `wrist_base.stl`
- `wrist_divider.stl`
- `wrist_lid.stl`

Preview images: `wrist_assembly.png` and `wrist_parts.png`.

These files were created in:

`C:\Users\temel\.copilot\session-state\237a8e6c-3421-4fc5-b178-acb74ae7788f\files`

Copy the SCAD and STL files to the VS Code project. The SCAD is self-contained;
the original board files are not included and remain in the Downloads directory
above. In OpenSCAD, set `part` to `print`, `base`, `divider`, `lid`, or
`assembly`; `print` displays the three separate parts in print orientation.

### Layout and dimensions

- Case body: 54 x 45 x 19.8 overall, excluding strap lugs.
- Lug-to-lug outside span: approximately 62.1.
- 20.4 gap between the inner faces of each pair of lugs, intended for a
  nominal 20 mm two-piece watch strap.
- Spring-bar tip holes: 1.1 diameter, through the lugs. Confirm the actual
  bar-tip diameter, extension and retention before use.
- Base height 17.8; lid thickness 2.0; outer wall thickness 2.2;
  base floor thickness 1.8.
- Removable divider: 1.4 thick, supported at z=8.0 above the base bottom.
  It separates the battery beneath it from the board above it and has a
  lead-routing notch.
- The PCB slides into interrupted guides on the divider. The display and
  switch slide into guides on the inside of the lid. Secure the parts
  against sliding out with suitable non-conductive tape.
- USB-C opening is in the side of the base. The PCB positioning is based on
  the STEP model, not on physical measurement of the assembled board and cable.
- Four lid clearance holes are 2.3 diameter with 4.5 diameter counterbores.
  Base pilot holes are 1.6 diameter and 6 deep for M2 self-tapping screws.
  Verify the actual screw diameter and length; do not bottom out or split posts.
- The back is flat, not custom-curved to the wrist. The stated wrist size was
  used as a design reference, not as proof of comfortable fit.

### Printing and assembly

1. Print the base on its flat back, divider with the board guides facing up,
   and lid with its outside face down. Check bridging and supports in the slicer.
2. Test the strap, spring bars, enclosure fit, button motion, USB plug and
   screws before installing the battery.
3. Place and secure the battery without compressing it. Route its leads
   through the divider notch without pinching or crossing sharp edges.
4. Fit the divider and board, then the OLED and switch in the lid; leave
   room for solder joints and insulated wires. Secure the parts in their guides.
5. Before tightening, verify that the divider, wires, screws, board and switch
   pins do not press on the cell. Close with appropriately sized M2
   self-tapping screws.

### Validation and limitations

- OpenSCAD exported the three current STL parts as manifold geometry.
- A geometric fit check using the supplied STEP board model and the exported
  case parts reported no modeled board/case intersections. A 35.2 x 30.2 x
  5.2 battery bounding box had no modeled case or divider intersections.
- A simplified check of the nominal OLED PCB and glass, plus button body and
  plunger, reported no overlap with the lid.
- These checks do **not** represent solder joints, wire routing, the actual
  battery connector, tolerances, printer shrinkage, cable plugs, strap
  hardware, repeated loading, wrist comfort or real electrical safety.
- PLA spring-bar lugs may fail under loading or with heat and aging. Test the
  printed lugs and bar retention; do not rely on this prototype for critical
  use. Add suitable padding if needed, without squeezing the battery.
- Do not charge the prototype while it is on the wrist. It is not designed
  for water, sweat, high temperatures or impact protection.

## Earlier enclosure

An earlier, non-wrist enclosure was created as `electronics_enclosure.scad`
with `enclosure_base.stl` and `enclosure_lid.stl`. Its body was 72 x 54 x
22.4 mm and had no strap mounts or battery divider. It was superseded by the
wrist design. Its OLED glass recess was based on an earlier alignment and
should be corrected before reuse.

## Suggested starting point for a new VS Code Copilot chat

Attach or open this handoff and `wrist_enclosure.scad`, then ask the new
assistant to inspect the model and make the desired changes. The model and
this handoff preserve the design context, but they do not automatically
transfer the full original chat history.
