# A guided tour

This chapter takes you through Vail once, from an open file to a checked relay. Follow along in the application. You use the sample
network, so you can compare each number on your screen with the one in the text.

> **In this chapter:** You learn how to do the following:
>
> - Find your way around the window, and draw on the diagram.
> - Solve a power flow, and read the result.
> - Place a fault, move it, and see which relays operate.
> - Start a coordination study.
> - Do the same from a script.

## The window

Start Vail, and choose **File > Open Sample > 6-Bus Protection System**. The following figure shows the window with the sample and a fault.

![The main window: equipment and studies on the left, the one-line diagram in the middle, and the inspector with a fault on the right.](images/03-window.png "The main window") {medium}

The following table describes the parts of the window.

| Part | Where | What it does |
| --- | --- | --- |
| Toolbar | Top | Files, undo, zoom, drawing tools, studies, and the quantity that the diagram shows |
| **Equipment** | Left | Every piece of equipment. Type in the search box to find one, and click it to select it. |
| **Studies** | Left, below | Saved studies and cases |
| Diagram | Middle | The one-line diagram, where you draw, select, and place faults |
| **Inspector** | Right | **Properties** of what you selected, and the **Fault** panel |
| **Relays** | Right, behind a tab | The relays, sorted by breaker, with the trip time of each element |
| Status bar | Bottom | Hints, messages, and the size of the network |

You can drag the panels by their titles, put them on another monitor, or close them. To bring everything back, choose **View > Panels > Reset Layout**.

## Move around the diagram

Use the following actions to move around:

- To zoom, turn the mouse wheel. The place under the pointer stays where it is.
- To pan, drag with the middle mouse button.
- To see the whole network, press **Ctrl+0**.
- To see two places at once, press **Ctrl+2**. Each half has its own zoom, and both show the same network. Press **Ctrl+1** to go back to one view.

Click a line to select it. The **Properties** tab shows its data. Double-click it to open the dialog with all of its fields, and then click
**Cancel**.

## Change something, and undo it

To see how editing works, add a load:

1. Press **D** for the load tool. The pointer becomes a cross.
2. Move the pointer onto the bar of bus 6. A preview shows on which side the load lands.
3. Press **R** to turn it to the other side of the bar.
4. Click. In the dialog, type `20` for the real power, and click **OK**.
5. Press **Esc** to put the tool away.
6. Press **Ctrl+Z**. The load disappears.

Every change is one step in the undo list, including changes by a script. The letters for the other tools are in
[Keyboard and mouse reference](D-shortcuts.md).

> **Note:** If you select equipment and press **I**, it goes out of service. It stays in the diagram, dimmed and with dashed lines, and every study leaves it
> out. Press **I** again to bring it back.

## Solve a power flow

Press **F5**. The diagram shows the result in green.

![The sample network with a voltage at each bus, and real and reactive power at the end of each line.](images/03-flow.png "Power flow of the sample network")

Read it as follows:

- Below the name of each bus is its voltage in per unit, and its angle. Bus 3 has 0.9905 per unit at −6.48°.
- At each end of a line or transformer is the power that *leaves* the bus there, in MW and Mvar. At bus 2, each parallel line takes $55.2 + j8.8$ MVA. At bus 3, the same
  line shows $-54.9 - j8.2$, because the power arrives there.
- The difference between the two ends is what the line uses: $55.2 - 54.9 \approx 0.4$ MW of losses, with rounding.

The status bar shows the total load, the losses, and the number of iterations. Vail solves this network in four.

Power flows from higher to lower angles. Bus 1 has the highest, 0°, and bus 4 the lowest, −6.78°. So power flows from both generators toward the loads in the middle.
[Power flow](08-power-flow.md) explains why.

## Place a fault

To short-circuit a line, follow these steps:

1. Press **F**. The **Fault** panel opens on the right.
2. Click the first of the two parallel lines, about a third of the way along.
3. In the panel, set **Distance** to 30%, and keep **3LG** for a fault of all three phases.

The following figure shows the result.

![The sample network with a fault on line 1. Each line and transformer shows its current in red with an arrow, and each bus shows its voltage.](images/03-fault.png "A three-phase fault at 30% of `LINE_2_3_CKT1`")

The fault draws 3,811 A. The diagram shows where it comes from. Arrows point the way it flows to the fault: 2,314 A arrive from bus 2, and 1,505 A from bus 3. These two
don't add up to exactly 3,811 A, because their angles differ slightly and the line charging takes part.

Look at the voltages too. Bus 2 falls to 0.134 per unit, and bus 5, far away, keeps 0.621. The closer a bus is to the fault, the lower its voltage.

Now change the fault:

1. Click **1LG**. The fault is now from phase A to ground, and the current rises to 4,044 A.
2. In the toolbar, set **Show** to **Ground (3I0)**. The diagram shows the residual current, which is what ground relays measure.
3. Change **Distance** to 100%, and watch the currents from the two ends change places.

> **Try it:** Why is the ground fault current higher than the three-phase fault current at this place? Compare **Z0** and **Z1** in the panel.
> [Short circuit](09-short-circuit.md) gives the answer: a ground fault draws more when the zero-sequence impedance is lower than the positive-sequence one.

## See what the relays do

The square marks on the diagram, next to the buses, are breakers with relays. With the fault back at 30% and 3LG, click the **Relays** tab on the right.

The list shows each relay with the time of its fastest element. For this fault, the elements of `RG1_SUBA_L1` behave as follows:

| Element | Type | What it measures | Time |
| --- | --- | --- | ---: |
| `Z1P` | Distance, first zone | 4.62 Ω of a reach of 12.32 Ω | 0 s |
| `Z2P` | Distance, second zone | 4.62 Ω of a reach of 19.26 Ω | 0.30 s |
| `67P` | Directional overcurrent | 2,314 A, which is 2.89 times pickup | 4.73 s |

You can check the first value. The line has an impedance of 15.41 Ω, and the fault is at 30%, so the relay measures $0.30 \cdot 15.41 = 4.62\ \Omega$. That is well inside the first
zone, and the relay trips at once. [Distance and pilot](11-distance-and-pilot.md) shows how a relay gets this number from its currents and voltages.

Press **F7** to open the coordination window, and choose **Reach**. The following figure shows the zones of the relay.

![The Reach page: two circles for the first and second zone, the line as a black line through them, and a red cross at the fault.](images/03-reach.png "The zones of `RG1_SUBA_L1`, with a fault at 20% of the line") {medium}

The black line is the protected line, drawn as an impedance from the relay to the far end. The small circle covers 80% of it. The large one reaches past the end. The red cross is what the relay
measures for the fault.

## Start a coordination study

A relay that trips in the right time for one fault can be wrong for another, or when a transformer is out of service. A coordination study looks for such cases. To start one,
follow these steps:

1. In the diagram, right-click `LINE_2_3_CKT1`, and choose **New Coordination Study Here**. The marks at both ends are highlighted.
2. Press **Enter**. The coordination window opens with the new study.
3. Click **Find Worst Cases**.

Vail pairs each relay at the line with those that should back it up. It then tries faults along the lines, with different equipment out of service, and keeps the worst result of each check. The tree shows
them, with the problems in red. Click a row, and the diagram in the main window shows that fault, with what is out of service dimmed.

The sample finds problems on purpose. One example is a case where the relay at the far end doesn't see a fault. [Coordination](12-coordination.md) explains every check in the list.

## Do the same from a script

Everything in this tour can also be done from Python. Show the script editor with the last button of the toolbar, type the following lines, and press **Ctrl+Enter**:

```python
import vail

study = vail.study                                    # the study open in the window
line = study.lines["LINE_2_3_CKT1"]

flow = study.power_flow()
print(f"Bus 3 has {flow.buses[3].v_pu:.4f} pu, losses are {flow.losses_mw:.2f} MW")

for kind in ("3LG", "1LG"):
    fault = study.fault(line.point(30), kind)
    print(f"{kind} at 30%: {fault.amps:.0f} A")

vail.view.show(fault)                                 # put the last one on the diagram
```

The **Output** panel shows the following lines, and the diagram shows the fault:

```output
Bus 3 has 0.9905 pu, losses are 1.76 MW
3LG at 30%: 3811 A
1LG at 30%: 4044 A
```

A script can go where clicking would take all day: every fault type at every place on every line, with each piece of equipment out in turn. [Python](16-python.md) has examples for that.

## Save your work

To save, press **Ctrl+S**. The study goes into one `.vail` file with the network, the diagram, the relays, the studies, and the results that you accepted.
To open it again, double-click it. [Study files and exchange formats](14-study-files.md) shows what is inside.

Others can open the same file while you work. If someone else saves it first, Vail never overwrites their version. It
lists the changes of both of you, and [saves them together](14-study-files.md#review). If the computer stops before you save, Vail offers your unsaved work the next time it starts.

Each save also keeps the version before it. **File > Version History** lists them all, and you can [compare with them or go back](14-study-files.md#history).

## What to remember

- Draw with the letter keys, press **R** to turn what you place, and press **Esc** when you're done.
- **F5** solves the power flow, **F** places faults, and **F7** opens coordination.
- Numbers on the diagram leave the bus next to which they stand. Arrows of a fault point toward it.
- What you can click, you can also script.

Next, [Per unit](04-per-unit.md) starts with the theory behind the numbers that you saw.
