# How it works: the structure inside the firmware

The sculpture shows the force in every member of a truss while measuring only a few of them. This page explains how: the structural model the firmware carries, how sensor readings become member forces, and what "snapping" means when nothing physical breaks.

You do not need any of this to build a small sculpture with a load cell in each member ("direct mode", see [API.md](API.md)). It matters as soon as there are more members than load cells.

## The idea

A truss carries load by pure tension and compression in its members. If you know the geometry, the supports and the loads, statics gives you the force in every member. So the firmware keeps a small model of the truss, measures enough to know the loads, and computes the rest:

```text
load cells ──► applied loads ──► force in every member ──► share of capacity ──► light and sound
 (a few)       (least squares)    (direct stiffness)        (virtual limits)
```

The model is also what makes failure possible. Each member has a *virtual* capacity, set far below anything the real hardware would notice. When the computed force exceeds it, the firmware removes that member from its model and solves again: the load finds another path, or there is none and the structure "collapses". The real steel carries the same few pounds throughout.

## The model

A planar, pin-jointed truss, described with four calls ([`TrussModel.h`](../src/itruss/core/TrussModel.h)):

| Element | Call | Meaning |
|---|---|---|
| Joint | `addJoint(x, y)` | A pin where members meet. Units are yours; only proportions matter. |
| Member | `addMember(a, b, rigidity)` | A bar between two joints that carries axial force only. `rigidity` is EA; the default 1 is fine unless members differ. |
| Support | `pin(j)`, `roller(j)` | A pin holds a joint in x and y, a roller in y only. |
| Load point | `addVerticalLoad(j)`, `addLoad(j, dx, dy)` | A place where visitors push, pull or hang weight, and the direction in which they do. |

The classic triangle as an example:

```cpp
truss.addJoint(0.0f, 0.0f);      // 0: left support
truss.addJoint(1.0f, 0.0f);      // 1: right support
truss.addJoint(0.5f, 0.866f);    // 2: apex
truss.addMember(0, 2);           // 0: left rafter
truss.addMember(1, 2);           // 1: right rafter
truss.addMember(0, 1);           // 2: tie
truss.pin(0);
truss.roller(1);
truss.addVerticalLoad(2);        // push down on the apex
```

Ready-made bridges are in [`Presets.h`](../src/itruss/core/Presets.h): `triangle`, `equilateralTriangle`, `warren`, `pratt`, `howe`.

## From loads to member forces

The firmware uses the direct stiffness method, the same procedure structural analysis programs use.

Each member is a spring along its own axis. With direction cosines *c* and *s* and length *L*, its stiffness in global coordinates is

```text
        EA  ⎡ c²   cs  -c²  -cs ⎤
  k  =  ──  ⎢ cs   s²  -cs  -s² ⎥
        L   ⎢-c²  -cs   c²   cs ⎥
            ⎣-cs  -s²   cs   s² ⎦
```

Adding up all members gives the structure stiffness **K**. Rows and columns of supported directions are struck out, and **K u = f** is solved for the joint displacements **u** by Cholesky factorisation (with diagonal pivoting on most boards; see [Snap, redistribution and collapse](#snap-redistribution-and-collapse)). The force in a member then follows from how much its two ends moved apart:

```text
  N = (EA / L) · [ (u_b − u_a) · axis ]        positive = tension
```

A truss is linear, so this is done only once per load point, with a unit load. The results are stored as an **influence matrix** **A** (members × load points):

```text
  N = A P
```

At run time the force in every member is a handful of multiplications. That is what lets an 8-bit AVR do this fifty times a second ([`TrussSolver.cpp`](../src/itruss/core/TrussSolver.cpp)).

For the triangle above, a load *W* down on the apex gives −*W*/√3 in each rafter (compression) and +*W*/(2√3) in the tie (tension). The unit tests check the solver against hand calculations like this one, and against joint equilibrium for the bridge presets ([`tests/test_truss.cpp`](../tests/test_truss.cpp)).

## From sensors to loads

Sensors come in two kinds:

- a load cell **in line with a member** reads that member's axial force: one row of **A** times the loads;
- a load cell **at a load point** (under a push pad, above a hanger) reads one load directly.

Either way each sensor reads a linear combination of the loads. Stacking the rows:

```text
  s = C P        P = (CᵀC)⁻¹ Cᵀ s
```

The matrix on the right is computed once. With exactly as many independent sensors as load points the loads are determined; with more, the redundancy averages out noise ([`ForceEstimator.cpp`](../src/itruss/core/ForceEstimator.cpp)).

Two consequences worth knowing when you plan a sculpture:

**You need at least as many sensors as load points, and they must be able to tell the load points apart.** Two cells in members that react identically to both load points are one sensor, not two. `begin()` checks this and returns `kConfigUnobservable` instead of guessing.

**A triangle needs two cells, not three.** The [`TwoCellTriangle`](../examples/TwoCellTriangle) example lets visitors push the apex down and sideways: two load points, so two cells, one in each rafter. The tie's force is inferred. (With a single load point one cell would do.) It is the smallest demonstration of the idea. Which two members carry the cells matters: in that triangle a cell in the tie and one in the right rafter are one sensor, because the balance of the roller joint, where no load acts, ties those two forces together.

When a sensor fails at run time, the estimator is rebuilt without it. If the remaining sensors still determine the loads, the sculpture carries on; if not, it shows a fault rather than wrong forces.

## Virtual capacity

Each member has two limits, both in force units:

| Limit | Models | Typical choice |
|---|---|---|
| Tension capacity | Rupture | The same for all members of one section |
| Compression capacity | Buckling | Lower, and lower still for long members |

`setCapacityBySlenderness(tension, compressionAtRef, refLength)` sets them the way Euler buckling scales: a member twice as long buckles at a quarter of the load,

```text
  P_cr = compressionAtRef · (refLength / L)²        capped at the tension capacity
```

so the long diagonals of a bridge go first in compression, as they would in a real one. `setCapacity(member, tension, compression)` overrides a single member; `setCapacityAll()` makes them all equal. If you change capacities this way after `begin()`, call `Structure::capacitiesChanged()` as well: the automatic "hands off" threshold, below which loads count as nobody touching the sculpture, is 4 % of the weakest capacity and is worked out again there.

The number everything else is driven by is the **utilization**:

```text
  utilization = |N| / capacity        tension capacity if N > 0, compression capacity if N < 0
```

0 is unloaded and 1.0 is the limit. Brightness, warning, creaking and snapping all key off it ([BEHAVIOUR.md](BEHAVIOUR.md)).

Choose capacities so that a firm push from one visitor takes the busiest member to about 0.6. Leaning on it should reach the warning zone; two people should be able to break it.

> [!WARNING]
> Virtual capacities are a show setting, not a safety system. The real limit of the hardware is the rated load of the weakest load cell and the strength of the frame. Size those with a proper margin for people hanging on the sculpture. The firmware raises an alarm (`kEventAlarm`) when a cell nears its rated load, also while a demo is playing: `Sculpture<>` passes the load cells' overload flag to `Structure::setSensorAlarm()`. The alarm only warns people off, for the sake of the cells; it does nothing for the visitors.

## Snap, redistribution and collapse

When a member's utilization stays above 1.0 for `snapDwellMs` (150 ms by default, so a knock does not count), or passes `instantSnapRatio` (1.30), it snaps:

1. The member is flagged as broken. Whether it "ruptured" or "buckled" depends on the sign of its force.
2. The firmware counts. A planar truss needs at least 2 × joints bars and support restraints; with fewer, what is left is a mechanism whatever the arithmetic says. The count is exact, and it settles every single snap in a statically determinate truss.
3. Otherwise **K** is assembled again without the member and factorised.
4. If that succeeds, there is a new influence matrix. The same loads now give larger forces in the neighbours. One of them may go next: a progressive failure, played out at the pace the dwell time sets.
5. If the factorisation fails, **K** is singular: what is left is a mechanism, not a structure. That is the collapse.

Enough bars is not the same as bars in the right places (a braced panel next to an unbraced one), so after the count the factorisation has the last word, and it has to tell a singular matrix from a merely soft one in 32-bit floats. Without pivoting, the round-off left on the pivot of a singular matrix grows with the size of the truss until it is as large as the smallest pivot of a sound one: with a fixed threshold of 1e-5, an early version of the solver called some bridges of eight panels or more "stable" with a top-chord member gone. The solver therefore pivots, eliminating the largest remaining diagonal first, and a diagonal that falls below max(1e-6, 3e-8 × *f*) of the largest stiffness term counts as zero, where *f* is the number of free degrees of freedom. On AVR boards with less than 4 KB of RAM (Uno, Nano, Leonardo, Micro) it is built without pivoting (`ITRUSS_SOLVER_PIVOTING` 0, which saves about 520 bytes of flash on an AVR) and uses a fixed threshold of 1e-4: those boards cannot hold a truss big enough to need more. The setting applies to the whole build: the library's own files are compiled apart from the sketch, so a `#define` in a sketch does not reach them. Pass it as a build flag (`-DITRUSS_SOLVER_PIVOTING=1`).

A unit test compares the solver's verdict with a reference worked out in double precision with full pivoting: the Warren, Pratt and Howe presets, braced and not, at sizes from 2 to 30 panels, with equal and with mixed (up to 17 : 1) member rigidities, intact, with each member removed, and with pairs of members close together in the numbering (all of them up to 12 panels, a sample above). Built without pivoting, as on the small boards, it does the same up to 8 panels (17 joints at most). No verdict is wrong.

A second test, `solver_copes_with_members_of_very_different_sections` in [test_truss.cpp](../tests/test_truss.cpp), asks how far apart the rigidities may be. With a third of the members 100 times stiffer than the rest, every verdict is still right, at every size and in both builds. Further apart, 32-bit floats start to fail. The same cases, with a third of the members stiffer by:

| Ratio | With pivoting (3584 cases, 2 to 30 panels) | Without pivoting (1153 cases, 2 to 8 panels) |
|---|---|---|
| 100 : 1 | no wrong verdict (tested) | no wrong verdict (tested) |
| 150 : 1 | 2 wrong, all on 30-panel trusses | no wrong verdict |
| 300 : 1 | 8 wrong, all on 30-panel trusses | no wrong verdict |
| 1000 : 1 | 20 wrong, on bridges of 20 to 30 panels, the intact 24- and 30-panel ones among them | 14 wrong, on braced bridges of 6 and 8 panels |

Every wrong verdict goes the same way, which the test checks for the pivoted solver at 1000 : 1: a structure is taken for a mechanism, never a mechanism for a structure. So no collapse is missed, but `begin()` can refuse a sound truss with `kConfigUnstable`, and a damaged one that still stands can be shown collapsing. Keep member rigidities within 100 : 1 of each other. [ARCHITECTURE.md](ARCHITECTURE.md#telling-a-mechanism-from-a-structure) has the details.

How a truss behaves here depends on its redundancy. `TrussModel::indeterminacy()` returns `members + restraints − 2 × joints`:

| Value | Meaning | On the first snap |
|---|---|---|
| 0 | Statically determinate (plain Warren, Pratt and Howe trusses, the triangle) | Collapse, always |
| > 0 | Redundant (cross-braced panels) | If the member was in a braced panel, the load redistributes and collapse needs more snaps; a member outside the braced panels can still bring it down |
| < 0 | A mechanism | `begin()` refuses it with `kConfigUnstable` |

For a show, a little redundancy is worth having: a brace fails, its partner visibly takes over, and the audience gets to see a load path change. The cross-braced Pratt preset (`presets::pratt(truss, 6, w, h, true)`) is built for that: 11 of its 23 members, those of the two braced centre panels, can each fail without bringing it down; any of the other 12 makes it a mechanism.

One subtlety. After a virtual snap the *real* structure is unchanged, so the load cells keep reading what an intact truss reads. The firmware therefore always estimates the loads with the intact model, and only then applies them to the damaged one. The two matrices are kept separately.

Once everybody lets go, and after `healDelayMs` of quiet, the members are restored and the original influence matrix is back.

## What the model leaves out

It is a classroom model, on purpose:

- **Planar.** Loads and members in one plane. A sculpture that is pushed sideways will not be read correctly.
- **Pin-jointed.** Real gusset plates carry some bending. For slender members the axial forces are still close.
- **Linear and static.** No large displacements, no dynamics. Forces are smoothed over `smoothingMs` (70 ms) for display.
- **Loads at the load points only.** A push in the middle of a member is not in the model. With member cells it is read as some combination of the modelled loads.
- **Self-weight is tared out.** The cells are zeroed at start-up with the structure unloaded.
- **Rigidity matters only when the truss is redundant.** In a determinate truss the member forces do not depend on EA at all. In a redundant one only the ratios between members matter.

If you want joint displacements as well (the simulator draws them, exaggerated), give `Sculpture<>` a fifth template argument of `true`. They come out in units of load × length / rigidity.

## Cost

Everything is single-precision floating point and statically allocated. For *j* joints, *m* members, *p* load points and *s* sensors, `Sculpture<>` reserves a packed Cholesky factor of (2*j* − 3)(2*j* − 2) / 2 floats (a truss that stands has at least three support restraints, so at most 2*j* − 3 of its degrees of freedom are free), an influence matrix of *m* × *p* floats, and for the estimator *p* × *s* floats and a little working space. The cross-braced six-panel bridge (12 joints, 23 members, 5 load points) takes 4276 bytes of static RAM on an Arduino Mega, sketch included; the 690 bytes that the LED strip library allocates for its 230 LEDs, and the stack, come on top. An Uno runs the two-cell triangle in model mode, with 1104 bytes of flash to spare. It does not fit a Nano (30720 bytes for sketches) or a Leonardo (28672 bytes), and those two run the direct-mode examples. [BOARDS.md](BOARDS.md) has the measured numbers.

The same source is compiled for the microcontroller, for the unit tests and for the browser. A parity check runs the AVR build on a simulated ATmega2560 and compares its output with the desktop build line by line, integers exactly and decimals to within 1.5 units of the last printed digit, so the 8-bit and 64-bit versions are known to agree ([tests/README.md](../tests/README.md#avr-parity-check)).
