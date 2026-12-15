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
  side and sorted by name. The place of an unplugged monitor is kept, also when
  the layout is saved without it ([below](#monitors-that-change)).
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

## Monitors that change

Plug a monitor in or out, or change its resolution, while the PCs are connected,
and the layout follows within about 2 seconds (issue #13, D23):

- **Unplugged:** it leaves the layout. The other monitors stay where they are,
  and the pointer crosses only where those touch. Its place is remembered.
- **Plugged in again:** it is back in its remembered place.
- **New:** a monitor that was never placed is left out until you drag it to
  where it stands on the Layout screen.
- **Another resolution:** the monitor keeps its place. Its size in millimetres
  stays the same if the monitor reports it; otherwise it follows from the
  pixels, so the edges may change.
- **The pointer** stays on the monitor it is on, at the same place on the
  screen. If that monitor was unplugged, it goes to the middle of another
  monitor of the same PC; if that PC has no monitor in the layout any more,
  control comes back to Windows.

Both PCs then show a notification that says what changed and where the pointer
crosses now, such as: *HDMI-1 of Ubuntu was unplugged. The pointer crosses to
Ubuntu at the right edge of DISPLAY1.* Clicking it opens the Layout screen. If the
pointer cannot cross any more, the notification says so; the hotkey still
switches.

How it works:

- Each PC reads its own monitors every 2 seconds while the PCs are connected,
  and sends them in a new `MonitorInfo` when they changed. A reading without any
  monitor is ignored: it means that they could not be read. Windows, which
  decides where the pointer crosses, then puts the monitors together again; Ubuntu
  does the same, only to tell the user.
- A monitor that comes back to a place another one was moved to in the meantime
  overlaps it, and then the pointer cannot cross until one of them is moved on
  the Layout screen.

## Limits for now

- Two PCs. More come later (D22).

## Manual checklist

- [ ] With both PCs connected, the Layout screen shows the monitors of both.
- [ ] Drag a monitor of Ubuntu against one of Windows and save: the pointer
      crosses at that edge at once, without restarting.
- [ ] Change the layout on the Ubuntu PC and save: the Windows PC's screen shows
      it within a few seconds, and the pointer crosses at the new edge.
- [ ] Save while the PCs are not connected, then connect: the other PC uses it.
- [ ] Drop a monitor on top of another: it goes back.
- [ ] Restart both engines: the layout is still there.
- [ ] While controlling Ubuntu, with the pointer on its second monitor, unplug
      that monitor: the pointer moves to the other Ubuntu monitor, and both PCs
      say that it was unplugged and where the pointer crosses now.
- [ ] Plug it in again: it is back in its place, and the pointer reaches it.
- [ ] Change the resolution of a Windows monitor: the pointer still crosses at
      the same height.
- [ ] Click the notification: the Layout screen opens.
