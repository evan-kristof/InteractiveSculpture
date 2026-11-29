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

Adding up all members gives the structure stiffness **K**. Rows and columns of supported directions are struck out, and **K u = f** is solved for the joint displacements **u** by Cholesky factorisation. The force in a member then follows from how much its two ends moved apart:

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

**A triangle needs two cells, not three.** With one load point, one cell would do; a second makes it robust. The third member's force is inferred. That is the [`TwoCellTriangle`](../examples/TwoCellTriangle) example, and it is the smallest demonstration of the idea.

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

so the long diagonals of a bridge go first in compression, as they would in a real one. `setCapacity(member, tension, compression)` overrides a single member; `setCapacityAll()` makes them all equal.

The number everything else is driven by is the **utilization**:

```text
  utilization = |N| / capacity        tension capacity if N > 0, compression capacity if N < 0
```

0 is unloaded and 1.0 is the limit. Brightness, warning, creaking and snapping all key off it ([BEHAVIOUR.md](BEHAVIOUR.md)).

Choose capacities so that a firm push from one visitor takes the busiest member to about 0.6. Leaning on it should reach the warning zone; two people should be able to break it.

> [!WARNING]
> Virtual capacities are a show setting, not a safety system. The real limit of the hardware is the rated load of the weakest load cell and the strength of the frame. Size those with a proper margin for people hanging on the sculpture. The firmware raises an alarm when a cell nears its rated load (`setAlarm`, `kEventAlarm`); that protects the cells, not the visitors.

## Snap, redistribution and collapse

When a member's utilization stays above 1.0 for `snapDwellMs` (150 ms by default, so a knock does not count), or passes `instantSnapRatio` (1.30), it snaps:

1. The member is flagged as broken. Whether it "ruptured" or "buckled" depends on the sign of its force.
2. **K** is assembled again without it and factorised.
3. If that succeeds, there is a new influence matrix. The same loads now give larger forces in the neighbours. One of them may go next: a progressive failure, played out at the pace the dwell time sets.
4. If the factorisation fails, **K** is singular: what is left is a mechanism, not a structure. That is the collapse.

How a truss behaves here depends on its redundancy. `TrussModel::indeterminacy()` returns `members + restraints − 2 × joints`:

| Value | Meaning | On the first snap |
|---|---|---|
| 0 | Statically determinate (plain Warren, Pratt and Howe trusses, the triangle) | Collapse, always |
| > 0 | Redundant (cross-braced panels) | The load redistributes; collapse needs more snaps |
| < 0 | A mechanism | `begin()` refuses it with `kConfigUnstable` |

For a show, a little redundancy is worth having: a brace fails, its partner visibly takes over, and the audience gets to see a load path change. The cross-braced Pratt preset (`presets::pratt(truss, 6, w, h, true)`) is built for that.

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

Everything is single-precision floating point and statically allocated. For *j* joints, *m* members and *p* load points the solver stores a packed Cholesky factor of at most 2*j* (2*j* + 1) / 2 floats and an influence matrix of *m* × *p* floats. The cross-braced six-panel bridge (12 joints, 23 members, 5 load points) uses about 4.2 kB of RAM in total on an Arduino Mega, sketch included. Small boards run the triangle in model mode or anything in direct mode; [BOARDS.md](BOARDS.md) has the measured numbers.

The same source is compiled for the microcontroller, for the unit tests and for the browser. The tests run the AVR build in an instruction-level simulator and compare its output with the desktop build line by line, so the 8-bit and 64-bit versions are known to agree ([tests/README.md](../tests/README.md)).
