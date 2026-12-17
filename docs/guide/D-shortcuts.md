# Keyboard and mouse reference

This appendix lists every shortcut and mouse action in Vail, grouped by where you use it. Menu names are in the first column where a
command has one, so you can also find it without its key.

## Keys in every part of the window {#everywhere}

On macOS, press **Command** where this appendix says **Ctrl**.

The keys in this section work wherever the focus is in the main window, unless you are typing in a field or in the script editor. **Ctrl+S**,
**Ctrl+Z**, **Ctrl+Y**, and **Ctrl+Shift+Z** also work in the coordination window and the power flow window.

### File and edit

The following table lists the keys of the **File** and **Edit** menus.

| Command | Key | Remark |
| --- | --- | --- |
| **File > New** | **Ctrl+N** | Asks whether to save unsaved changes first |
| **File > Open...** | **Ctrl+O** | |
| **File > Save** | **Ctrl+S** | Saves the script if the focus is in the **Scripts** panel, and otherwise the study |
| **File > Save As...** | **Ctrl+Shift+S** | Saves the study under another name, as `.vail` or as plain text in `.json` |
| **File > Compare with Saved Version** | | Lists and marks what you changed since the last save |
| **File > Compare with File...** | | Lists and marks what differs from another file |
| **File > Version History** | | Lists every saved version, to compare, open, export, or name it |
| **File > Bring In Changes...** | | Reviews the changes of a copy, and puts them into the open study |
| **File > Export Study...** | | Writes the saved version to another file, without the history |
| **File > Issue Study...** | | Writes the saved version to another file, together with its results |
| **File > Issued Results** | | Shows the panel with the results of an issued study again |
| **File > Export Diagram as PDF...** | | Draws the diagram on one page |
| **File > Exit** | **Alt+F4** | |
| **Edit > Undo** | **Ctrl+Z** | |
| **Edit > Redo** | **Ctrl+Y**, **Ctrl+Shift+Z** | |
| **Edit > Copy** | **Ctrl+C** | Equipment only, without relays |
| **Edit > Paste** | **Ctrl+V** | Each paste lands a little farther from the original |
| **Edit > Delete** | **Delete** | In the **Studies** list, it deletes the selected study or case |
| **Edit > Select All** | **Ctrl+A** | |
| **Edit > Rotate** | **R** | Turns what is selected, or what you are about to place |
| **Edit > Take Out of Service** or **Put in Service** | **I** | If a contingency or case is open, it changes that one |
| **Edit > Properties...** | **Enter** | Only with the focus on the diagram |
| **Edit > Find Equipment** | **Ctrl+F** | In the script editor, the same key finds text |

### Drawing tools {#tools}

The following table lists the tools. They are in the **Draw** menu, except for **Place Fault**, which is in the **Study** menu.

| Tool | Key | What you click |
| --- | --- | --- |
| **Select** | **S** | Equipment |
| **Bus** | **B** | An empty place |
| **Line** | **L** | A bus, then any bends, then another bus |
| **Transformer** | **T** | A bus, then any bends, then another bus |
| **Three-Winding Transformer** | **Shift+T** | Three buses: primary, secondary, and tertiary |
| **Generator** | **G** | A bus |
| **Inverter** | **V** | A bus |
| **Load** | **D** | A bus |
| **Shunt** | **H** | A bus |
| **Grounding Bank** | **Z** | A bus |
| **Mutual Coupling** | **M** | Drag along the line that runs next to the selected one |
| **Place Fault** | **F** | A bus, or any place along a line |

### View, study, and script

The following table lists the other keys of the menus. **Run Selection** works only while the focus is in the **Scripts** panel.

| Command | Key |
| --- | --- |
| **View > Zoom In** | **Ctrl++** |
| **View > Zoom Out** | **Ctrl+-** |
| **View > Zoom to Fit** | **Ctrl+0** |
| **View > Single View** | **Ctrl+1** |
| **View > Two Views, Side by Side** | **Ctrl+2** |
| **View > Two Views, Stacked** | **Ctrl+3** |
| **Study > Check Model** | **F4** |
| **Study > Solve Power Flow** | **F5** |
| **Study > Fault Levels at All Buses** | **F6** |
| **Study > Relay Coordination** | **F7** |
| **Study > Power Flow Studies** | **F8** |
| **Script > New Script** | **Ctrl+Shift+N** |
| **Script > Open Script...** | **Ctrl+Shift+O** |
| **Script > Run Script** | **Ctrl+Enter** |
| **Script > Run Selection** | **Shift+Enter** |
| **Script > Stop** | **Ctrl+.** |

## Diagram {#diagram}

[The desktop application](15-desktop-app.md#diagram) explains what happens behind these actions.

### Look around

The following actions work with every tool.

| Action | Result |
| --- | --- |
| Turn the wheel | Zooms at the pointer |
| Drag with the middle button | Moves the view |
| Drag the handle at the left end of the horizontal scroll bar, or the top end of the vertical one | Opens a second view |
| Double-click the divider between two views, or drag it to an edge | Closes a view |

### Select and edit

The following actions work with the **Select** tool.

| Action | Result |
| --- | --- |
| Click equipment | Selects it |
| **Ctrl**+click | Adds equipment to the selection, or removes it |
| Drag from an empty place | Selects what is in the rectangle |
| Double-click equipment | Opens its properties |
| Click a relay mark | Selects the relay in the **Relays** panel, and its branch |
| Double-click a relay mark | Opens the relay group, with its breaker and relays |
| Right-click a relay mark | Opens a menu for the relay group and its breaker |
| Right-click a branch next to a bus | Opens a menu that can add a relay group there |
| Right-click the neutral of a transformer | Opens a menu that can add a relay group there |
| Drag a bus | Moves it in steps of 10 units |
| Drag the end of a selected bus bar | Changes the length of the bar |
| Drag equipment on a bus | Slides it along the bar, or to the other side |
| Drag a run of a line or transformer | Moves the run sideways |
| Drag a handle of a selected branch | Moves that bend or end |
| Right-click equipment | Opens a menu with properties, service, and commands for relays and pairs |
| Right-click an empty place | Opens a menu with the drawing tools |
| **Esc** | Cancels the drag. Without a drag, clears the selection |

### Place equipment

The following actions work with a drawing tool.

| Action | Result |
| --- | --- |
| Click a bus, then another bus | Draws a branch with an automatic route |
| Click an empty place between the two buses | Adds a bend |
| Press on one bus and release on another | Draws a line or two-winding transformer in one movement |
| Right-click | Cancels the branch that you started, and keeps the tool |
| **R** | Turns the bus, or moves the equipment to the other side, before you place it |
| **Esc** | Cancels the branch that you started. Press it again to return to **Select** |

### Choose relays for a study

While Vail asks you to choose relays on the diagram, a click on a relay mark adds or removes that relay. Press **Enter** to finish, or
**Esc** to cancel.

## Panels {#panels}

The following table lists what keys and the mouse do in the lists of the main window.

| Where | Action | Result |
| --- | --- | --- |
| **Equipment** | Click | Selects the equipment and shows it on the diagram |
| **Equipment** | Double-click | Opens its properties |
| **Equipment**, search box | **Enter** | Goes to the first match |
| **Studies** | Double-click, or **Enter** | Shows the case on the diagram |
| **Studies** | **Delete** | Deletes the study or case |
| **Studies** | Right-click | Opens a menu with the commands for that row |
| **Relays** | Double-click a relay or element | Opens its settings. **Esc** closes them |
| **Relays**, pairs | Double-click | Opens the trip matrix |
| **Model Check** | Click a row | Selects the equipment that it is about |
| **Changes** | Click a row | Shows the item on the diagram, or the place where it was |
| **Fault Levels** | Double-click a value | Shows that fault on the diagram |
| **Fault Levels**, **Results** | Click a column heading | Sorts the table |
| **Results**, plot | Wheel, drag, or double-click | Zooms, moves, or shows the whole plot |
| **Results**, table | **Ctrl+C** | Copies the selected cells with their headings |

## Charts in the coordination window {#charts}

The following table lists what the mouse does on each page. In all charts, the wheel zooms and a double-click on an empty place shows
everything.

| Page | Action | Result |
| --- | --- | --- |
| **Curves** | Wheel | Zooms at the pointer |
| **Curves** | Drag an empty place, or drag with the middle button | Moves the chart |
| **Curves** | Double-click an empty place | Shows everything |
| **Curves** | Click a curve | Selects the element |
| **Curves** | Drag a selected curve up or down | Changes its time dial. On the instantaneous part, changes the delay |
| **Curves** | Drag a mark on the current axis | Changes the pickup, or the instantaneous pickup |
| **Curves** | Drag the label of a time cursor | Moves the cursor |
| **Curves** | Double-click a curve | Opens the settings of the element |
| **Curves** | **Esc** during a drag | Cancels the drag |
| **Reach** | Wheel, drag, or double-click | Zooms at the pointer, moves the chart, or shows everything |
| **Reach** | Click a zone | Selects the smallest zone under the pointer |
| **Times** | Point at the chart | Shows the trip times at that place |
| **Times** | Wheel | Changes the range of the time axis |
| **Times** | Double-click | Shows everything |

The panel at the left of the charts has two more actions. Double-click a pair to open its trip matrix. Select an outage in the table of
outages and press **Delete** to rule it out. In the power flow window, double-click a row to show that contingency on the diagram.

## Script editor {#editor}

The following keys work in the **Scripts** panel.

| Key | Result |
| --- | --- |
| **Ctrl+Enter** | Runs the script |
| **Shift+Enter** | Runs the selection, or the current line, with the variables of the last run |
| **Ctrl+Space** | Opens the list of completions |
| **Ctrl+Shift+Space** | Shows the parameters of the function that you are typing |
| **F12**, or **Ctrl**+click | Goes to the definition |
| **Ctrl+F** | Opens the find bar |
| **Ctrl+H** | Opens the find bar with a field for the replacement |
| **F3**, **Shift+F3** | Goes to the next or the previous match |
| **Ctrl+G** | Goes to a line by number |
| **Ctrl+/** | Turns lines into comments, or back |
| **Tab**, **Shift+Tab** | Indents the selected lines, or moves them back |
| **Enter** | Starts a line with the right indentation |
| **Backspace** | Removes one level of indentation, or an empty pair of brackets or quotes |
| An opening bracket or a quote | Adds the closing one. If text is selected, encloses it |
| **Ctrl**+wheel | Changes the size of the text |
| **Esc** | Closes the list, the hint, or the find bar |

Two mouse actions help as well: point at a name to see its help or the problem with it, and click a line number to select that line.

### List of completions

While the list is open, the following keys act on it.

| Key | Result |
| --- | --- |
| **Up**, **Down**, **Page Up**, **Page Down** | Moves in the list |
| **Tab**, **Enter** | Inserts the chosen name. If the name is already complete, **Enter** starts a line |
| **Esc** | Closes the list |

### Find bar

While the focus is in the find bar, **Enter** or **F3** goes to the next match, and **Shift+Enter** or **Shift+F3** goes to the previous one.
**Esc** closes the bar.

## Output and console {#console}

In the output, click the file and line in an error message to open that line in the editor. The following keys work in the console below
the output.

| Key | Result |
| --- | --- |
| **Enter** | Runs what you typed. If the statement isn't complete, starts another line |
| **Shift+Enter** | Starts another line |
| **Up**, **Down** | Goes through earlier input |
| **Tab** | Inserts four spaces |

To see how these parts of the window work, go to [The desktop application](15-desktop-app.md).
