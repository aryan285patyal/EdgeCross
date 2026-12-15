# The monitor layout

The Layout screen shows the monitors of every paired PC on one canvas (D8).
Drag them to where they stand on the desk: where a monitor of one PC touches a
monitor of the other, the pointer crosses (issue #12). Both PCs share one layout
and either can change it (D21).

## Using it

1. Pair the PCs ([pairing.md](pairing.md)) and let them connect once, so that
   each knows the other's monitors. Until then the screen says that the other
   PC's monitors are not known yet.
2. Open **Layout** in the settings app. Each PC has its own color, and this PC
   comes first.
3. Drag a monitor of one PC against a monitor of the other. Edges closer than
   25 mm snap together; hold **Alt** to place freely. A monitor dropped on top
   of another goes back to where it was.
   With the keyboard: Tab to a monitor, then the arrow keys move it by 10 mm,
   or by 1 mm with Shift.
4. A dark line shows each edge where the pointer crosses, and the badge counts
   them. **Save** stores the layout and sends it to the other PC. **Undo
   changes** goes back to the saved one.

The new layout works at once, without reconnecting. If the other PC is not
connected, it gets the layout when it connects next.

The screen refreshes every 3 seconds, so an edit made on the other PC shows up
here too, unless you are editing.

## How it works

- **Canvas.** Monitors are placed in millimetres by their top-left corner: `x`
  goes right and `y` goes down. Their sizes are the visible areas each PC reports
  when the PCs connect ([link.md](link.md#how-it-works)). Monitors touch when
  their edges are less than 1 mm apart; covering each other by more than that
  is refused.
- **Monitors not placed yet** start to the right of everything placed, side by
  side and sorted by name. A placement for a monitor that is gone is dropped
  the next time the layout is saved.
- **Sharing.** After `Hello`, each PC sends its layout in a `LayoutUpdate`
  message ([peer.proto](../proto/edgecross/v1/peer.proto)) with when and where
  it was last edited. A PC that receives a newer layout keeps it and saves it;
  an older one is ignored. **Newest wins** (D21); for the same millisecond the
  device name decides, so both PCs always agree. A save always gets a later time
  than the layout it replaces, even if the PC's clock is behind.
- **Switching** is still decided on the Windows PC ([link.md](link.md)). When the
  layout changes there, it is applied to the connection that is open.
- **`layout.json`** in the settings folder ([pairing.md](pairing.md#files))
  stores the layout and the monitors last reported by each PC, so the canvas
  shows a PC that is not connected right now:

  ```json
  {
    "monitors": [
      { "device": "Windows", "monitor": "DISPLAY1", "x": 0, "y": 0 },
      { "device": "Ubuntu", "monitor": "DP-1", "x": 301, "y": -100 }
    ],
    "edited_at_ms": 1765787445000,
    "edited_by": "Windows",
    "known_monitors": {
      "Ubuntu": [{ "name": "DP-1", "x": 0, "y": 0, "width": 2560, "height": 1440, "width_mm": 597, "height_mm": 336 }]
    }
  }
  ```

  It is written whole to a new file that then replaces the old one, so a crash
  never leaves half a file. If the file makes no sense, the engine says so and
  starts with an empty layout; the next save replaces the file.
- **Older layouts.** A `layout` in `link.json` ([link.md](link.md#4-describe-the-monitor-layout))
  is still used while the editor's layout is empty. Once a layout is saved in the
  editor, it wins.
- The settings app reads and saves the layout with `layout.get` and `layout.set`
  ([ipc.md](ipc.md#layoutget-and-layoutset)).

## Limits for now

- Two PCs. More come later (D22).
- Monitors are read when the PCs connect. After plugging in or rearranging one,
  reconnect; automatic updates (issue #13, D23) come later.

## Manual checklist

- [ ] With both PCs connected, the Layout screen shows the monitors of both.
- [ ] Drag a monitor of Ubuntu against one of Windows and save: the pointer
      crosses at that edge at once, without restarting.
- [ ] Change the layout on the Ubuntu PC and save: the Windows PC's screen shows
      it within a few seconds, and the pointer crosses at the new edge.
- [ ] Save while the PCs are not connected, then connect: the other PC uses it.
- [ ] Drop a monitor on top of another: it goes back.
- [ ] Restart both engines: the layout is still there.
