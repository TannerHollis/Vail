# Sparse linear solver

Underneath every study in Vail is the same task: solve a set of linear equations, with one or two unknowns for each bus. This chapter
shows where the equations come from, how to solve them by hand, and why the order in which you remove the unknowns matters so much. It
then goes through the code that does it, and through the two ways that Vail spreads work: over processor cores, and over a graphics card.

> **In this chapter:** You learn how to do the following:
>
> - Explain why faults and power flows both end in a set of linear equations.
> - Factor a small matrix into a lower and an upper triangle, and solve with the two.
> - Predict which new entries an elimination order creates, and pick an order that creates few.
> - Follow column 3 of the impedance matrix of the sample network by hand.
> - Say what runs on the graphics processor (GPU), and what doesn't.

## Why everything ends in linear equations

A network obeys two laws. Ohm's law says that a branch with admittance $y$ between buses $i$ and $j$ carries the current $y\,(V_i - V_j)$.
Kirchhoff's current law says that the currents that leave a bus through its branches add up to the current $I_i$ that sources put into it.
Together, they give one equation for each bus:

$$I_i = \sum_j Y_{ij} V_j, \qquad \text{or, for all buses together,} \qquad \mathbf{Y}\mathbf{V} = \mathbf{I} \tag{1}$$

The diagonal entry $Y_{ii}$ is the sum of all admittances at bus $i$. The entry $Y_{ij}$ is minus the admittance between buses $i$ and $j$.
[Network model](06-network-model.md) shows how each piece of equipment adds its part.

The two kinds of study use linear equations in different ways:

- **A fault** uses equation (7.1) directly. The impedance that a fault at bus $k$ sees is the voltage at bus $k$ when you inject a current of
  1 per unit there and nothing anywhere else. So you solve equation (7.1) once, with a current vector that is zero except for a 1 at
  position $k$. The solution is column $k$ of the impedance matrix $\mathbf{Z} = \mathbf{Y}^{-1}$.
- **A power flow** isn't linear, because you know powers instead of currents. Newton's method replaces it with a series of linear problems,
  one for each iteration. Their matrix, the Jacobian, has entries in the same places as $\mathbf{Y}$, with up to two rows for each bus.
  [Power flow](08-power-flow.md#jacobian) derives it.

> **Key idea:** To get one column of $\mathbf{Z}$, you don't invert $\mathbf{Y}$. You solve one set of equations. Inverting the matrix means
> solving for every column, and a fault needs only one column in each sequence.

The following figure shows who uses the solver in Vail, and with which matrix.

![Five calculations, the matrix that each of them builds, and the complex or real version of the solver that they use.](figures/07-users.svg "Faults use complex numbers, and power flows use real numbers")

## Sparsity

A bus connects to a few others, however large the network is. So most entries of $\mathbf{Y}$ are zero. Such a matrix is called *sparse*. The
following figure shows the sample network and the pattern of its matrix. Each branch puts two entries off the diagonal. The two parallel
lines share theirs.

![The sample network as a graph of six buses, and its six-by-six matrix with 16 entries marked.](figures/07-pattern.svg "The sample network has 16 entries out of 36")

For 6 buses, this saves little. But a network of 10,000 buses with 15,000 branches has at most 40,000 entries out of 100,000,000. If
you store and process only those entries, the problem becomes small.

### How Vail stores a sparse matrix

Vail uses *compressed sparse row* (CSR) storage. It keeps the values row by row in one list, and the column of each value in a second list.
A third list says where each row starts.

```cpp include/vail/compute/sparse_solver.hpp
template <typename Scalar>
struct SparseMatrixCSR {
    std::size_t rows{0};
    std::size_t cols{0};
    std::vector<int> row_ptr;
    std::vector<int> col_idx;
    std::vector<Scalar> values;
    // ...
};
```

For example, row 1 of the sample network holds columns 1 and 2, and row 2 holds columns 1, 2, and 3. With buses counted from zero, as in the
code, the lists start as follows:

```text
row_ptr   0  2  5  9 ...      row 0 has entries 0 to 1, row 1 has 2 to 4, and row 2 has 5 to 8
col_idx   0  1 | 0  1  2 | 1  2  3  5 | ...
values    Y11 Y12 | Y21 Y22 Y23 | Y32 Y33 Y34 Y36 | ...
```

`SparseMatrixBuilder` fills the matrix. Equipment calls `add(row, column, value)` in any order, and values for the same place add up. That's
exactly what the diagonal of $\mathbf{Y}$ needs. Then `build()` makes the CSR lists, with the columns of each row in ascending order.

`Scalar` is a placeholder for the type of number. Vail compiles the solver for two types:

| Type | Used for |
| --- | --- |
| `Complex`, two 64-bit numbers | Sequence networks in fault studies, coupled lines, simultaneous faults |
| `Real`, one 64-bit number | The Jacobian of Newton-Raphson, the two matrices of the fast decoupled method, the DC power flow |

The Jacobian can't be complex. Angles and voltage magnitudes are separate unknowns there, and a bus can have one without the other.

## Elimination and LU factors

The solver uses the method that you learned in school: subtract a multiple of one equation from the others, until each equation has one
unknown fewer than the one before. LU factorization is the same method with its bookkeeping kept, so that you can use it again.

It writes the matrix as the product of two triangles: $\mathbf{A} = \mathbf{L}\mathbf{U}$. The upper triangle $\mathbf{U}$ is what is left of
the equations after elimination. Its diagonal holds the *pivots*. The lower triangle $\mathbf{L}$ holds the multiples that you subtracted,
and has ones on its diagonal. At step $k$, with pivot $u_{kk}$, every row $i$ below changes as follows:

$$l_{ik} = \frac{a_{ik}}{u_{kk}}, \qquad a_{ij} \leftarrow a_{ij} - l_{ik}\, u_{kj} \tag{2}$$

After that, solving takes two passes. Each pass finds one unknown at a time.

![Forward substitution with the lower triangle from the top down, then backward substitution with the upper triangle from the bottom up.](figures/07-triangles.svg "Two passes solve the equations once the triangles are known")

The two passes are as follows:

$$y_i = b_i - \sum_{j<i} l_{ij}\, y_j, \qquad x_i = \frac{1}{u_{ii}} \left( y_i - \sum_{j>i} u_{ij}\, x_j \right) \tag{3}$$

### Worked example: three unknowns {#example-three}

Solve the following equations. Think of three buses: bus 1 connects to buses 2 and 3, which don't connect to each other.

$$\begin{bmatrix} 4 & -1 & -1 \\ -1 & 3 & 0 \\ -1 & 0 & 2 \end{bmatrix} \begin{bmatrix} x_1 \\ x_2 \\ x_3 \end{bmatrix} =
\begin{bmatrix} -1 \\ 5 \\ 5 \end{bmatrix}$$

1. Eliminate $x_1$ with pivot 4. The multiples are $l_{21} = l_{31} = -1/4$. Equation (7.2) changes four entries:
   $u_{22} = 3 - \frac{1}{4} = 2.75$, $u_{23} = 0 - \frac{1}{4} = -0.25$, $a_{32} = -0.25$, and $a_{33} = 2 - \frac{1}{4} = 1.75$.
2. Eliminate $x_2$ with pivot 2.75. The multiple is $l_{32} = -0.25 / 2.75 = -0.0909$, and the last pivot is
   $u_{33} = 1.75 - 0.0909 \cdot 0.25 = 1.7273$.
3. Go forward: $y_1 = -1$, then $y_2 = 5 - \frac{1}{4} = 4.75$, then $y_3 = 5 - \frac{1}{4} + 0.0909 \cdot 4.75 = 5.1818$.
4. Go backward: $x_3 = 5.1818 / 1.7273 = 3$, then $x_2 = (4.75 + 0.25 \cdot 3) / 2.75 = 2$, then $x_1 = (-1 + 2 + 3) / 4 = 1$.

Look at what happened in step 1. The matrix had a zero between $x_2$ and $x_3$, and after the step it has $-0.25$ there.

## Fill-in and order {#ordering}

That new entry is called *fill-in*. It has a physical meaning. When you eliminate a bus, you replace it with equivalent branches between its
neighbors, as in a star-to-delta transformation. Buses 2 and 3 were connected through bus 1. Without bus 1, they need a branch of their own.

The rule is the same for every network:

> **Key idea:** Eliminating a bus connects all its remaining neighbors to each other. A bus with one neighbor creates no new entry. A bus with
> $d$ neighbors can create up to $d(d-1)$ new entries.

So the order matters. If you take the three unknowns in the order 2, 3, 1, then bus 2 has one neighbor, bus 3 has one neighbor, and the zero
stays zero. The pivots are 3, 2, and $4 - \frac{1}{3} - \frac{1}{2} = 3.1667$, and the solution is the same.

The following figure shows three orders for the sample network. Blue entries belong to the network, and red entries are fill-in. Bus 3 has three
neighbors, so to start with it is the worst choice.

![Three six-by-six patterns. Starting at bus 3 creates 8 new entries, the order 1 to 6 creates 4, and minimum degree creates none.](figures/07-orders.svg "The same network, eliminated in three orders")

With six buses, a few extra entries don't matter. With many, fill-in decides how much work there is. The following figure shows a
square grid of 100 buses, where each bus connects to the next one in each direction.

![Entries of L and U for a grid of 100 buses in two orders, as numbered and by minimum degree. The second one has about half the fill-in.](figures/07-grid.svg "Fill-in, in red, for a grid of 100 buses")

### Minimum degree

Finding the best order is too slow to be worth it. A simple rule does well: always eliminate the bus that has the fewest neighbors at that
moment. This is called *minimum degree*, and it's what Vail does. The following code is the heart of it:

```cpp src/compute/sparse_solver.cpp
while (!queue.empty()) {
    const std::size_t v = queue.begin()->second;
    queue.erase(queue.begin());
    order.push_back(v);
    const std::vector<std::size_t> neighbours = std::move(adjacent[v]);
    for (const std::size_t u : neighbours) {
        queue.erase({adjacent[u].size(), u});
        joined.clear();
        std::set_union(adjacent[u].begin(), adjacent[u].end(), neighbours.begin(), neighbours.end(),
                       std::back_inserter(joined));
        std::erase_if(joined, [&](std::size_t w) { return w == u || w == v; });
        adjacent[u] = joined;
        queue.emplace(joined.size(), u);
    }
}
```

The `queue` is sorted by number of neighbors, then by position in the list of buses. Its first entry is the next bus to eliminate. For each
neighbor `u`, the code merges the neighbors of `v` into the list of `u`, removes `u` and `v` themselves, and puts `u` back in the queue with
its new count. That is the key idea above, in a few lines.

On the sample network, buses 1, 5, and 6 start with one neighbor each. Follow the rule and you get this order:

1. Bus 1 has one neighbor and the lowest position. After it, bus 2 has one neighbor left, bus 3.
2. Bus 2. After it, bus 3 has two neighbors left, buses 4 and 6.
3. Bus 5. After it, bus 4 has one neighbor left, bus 3.
4. Bus 4, then bus 3, then bus 6.

No step joins two buses, so there is no fill-in. This works for every network without loops. Meshed networks always have some.

The following table compares the two orders. It counts the entries of both triangles, and the multiplications. The script at the end of the
chapter works them out.

| Network | Order | Entries in L and U | To factor | To solve once |
| --- | --- | ---: | ---: | ---: |
| IEEE 14 buses | As numbered | 98 | 156 | 84 |
| | Minimum degree | 62 | 46 | 48 |
| Grid of 900 buses | As numbered | 53,158 | 774,909 | 52,258 |
| | Minimum degree | 19,802 | 178,969 | 18,902 |

Without any use of sparsity, the grid would take about $900^3/3 = 243$ million multiplications to factor.

### Worked example: the impedance at bus 3 {#example-z3}

A three-phase fault at bus 3 sees the positive-sequence impedance $Z_{33}$. Find it with the order 1, 2, 5, 4, 3, 6, and no
inverters. The admittances below are in per unit on 100 MVA.

**Fill in the matrix.** The transformer `GSU_T1` has an admittance of $1/(0.002 + j0.065) = 0.4729 - j15.3701$. Generator `UNIT_1` adds
$1/(0.002 + j0.12) = 0.1389 - j8.3310$ at bus 1. The first diagonal entry is their sum:

$$Y_{11} = 0.6118 - j23.7011$$

Each of the two lines between buses 2 and 3 has $1/(0.012 + j0.08) = 1.8337 - j12.2249$, and half of its charging, $j0.01$, at each end. With
the transformer, the diagonal entry of bus 2 is:

$$Y_{22} = 0.4729 - j15.3701 + 2\,(1.8337 - j12.2249 + j0.01) = 4.1404 - j39.7999$$

**Eliminate bus 1.** Only bus 2 changes, by equation (7.2):

$$u_{22} = Y_{22} - \frac{Y_{21} Y_{12}}{Y_{11}} = 4.1404 - j39.7999 - \frac{(0.4729 - j15.3701)^2}{0.6118 - j23.7011} = 3.7843 - j29.8328$$

You can check this number another way. Without bus 1, bus 2 sees the generator and the transformer in series, which is $0.004 + j0.185$. Its
admittance is $0.1168 - j5.4029$. Add the two lines with their charging, $3.6675 - j24.4299$, and you get $3.7843 - j29.8328$ again. Elimination
is network reduction.

**Continue** with buses 2, 5, and 4. Each one changes one diagonal entry and nothing else. The following table lists all pivots.

| Step | Bus | Pivot | What the bus sees at that moment |
| --- | --- | --- | --- |
| 1 | 1 | $0.6118 - j23.7011$ | Its generator and its transformer |
| 2 | 2 | $3.7843 - j29.8328$ | The generator behind the transformer, and the two lines |
| 3 | 5 | $2.3334 - j26.3533$ | Its generator and the 230 kV line |
| 4 | 4 | $0.9686 - j26.1823$ | The generator behind the line, and the autotransformer |
| 5 | 3 | $4.4451 - j36.8809$ | Both sides, the capacitor, and the line to bus 6 |
| 6 | 6 | $0.4872 - j6.7488$ | The whole network through the line from bus 3 |

**Go forward.** The current is 1 at bus 3, and zero elsewhere. Only bus 6 comes after bus 3. The entry between the two is
$Y_{63} = -4 + j28$, so:

$$y_6 = 0 - \frac{Y_{63}}{u_{33}} \cdot 1 = \frac{4 - j28}{4.4451 - j36.8809} = 0.7612 + j0.0167$$

**Go backward.** Bus 6 comes first, then bus 3:

$$Z_{63} = \frac{0.7612 + j0.0167}{0.4872 - j6.7488} = 0.005637 + j0.112385$$

$$Z_{33} = \frac{1 - Y_{36} Z_{63}}{u_{33}} = \frac{1 + (4 - j28)(0.005637 + j0.112385)}{4.4451 - j36.8809} = 0.005634 + j0.112369$$

Vail gives $0.005634 + j0.112369$ for the same fault. The other buses follow in the same way, and you have the whole column. With it, you also
know the voltage at every bus during the fault, because a three-phase fault at bus 3 leaves the fraction $1 - Z_{i3}/Z_{33}$ at bus $i$. For bus
2, that is 0.179.

## The factorization in Vail {#factorization}

Equation (7.2) works on rows. The code works on columns instead, with a method by Gilbert and Peierls. For each column $k$, it takes the
column of $\mathbf{A}$, applies all earlier steps to it, and then splits the result. The part above the diagonal belongs to $\mathbf{U}$, and
the part below, divided by the pivot, to $\mathbf{L}$.

The advantage is that only a few earlier steps matter for each column. A search through $\mathbf{L}$ finds them first, so zeros cost nothing.
Each column takes these steps:

1. Pick the next unknown from the minimum-degree order.
2. From each entry of its column, follow the entries of $\mathbf{L}$ to find every row that becomes nonzero.
3. Go through those rows, each one after the rows that affect it, and subtract.
4. Choose the pivot.
5. Store the two parts, and clear the rows that were used.

Steps 3 and 4 look as follows in the code:

```cpp src/compute/sparse_solver.cpp
for (const auto& [row, value] : columns[column]) x[row] += value;
for (auto it = finished.rbegin(); it != finished.rend(); ++it) {
    const std::size_t position = row_position_[*it];
    if (position == kNone) continue;
    const Scalar value = x[*it];
    if (value == Scalar{0}) continue;
    upper_.row.push_back(position);
    upper_.value.push_back(value);
    for (std::size_t e = lower_.start[position]; e < lower_.start[position + 1]; ++e)
        x[lower_.row[e]] -= lower_.value[e] * value;
}
```

Here, `x` is the column in full length, and `finished` lists the rows that the search reached. A row with a `position` has been a pivot before, so
its value goes to $\mathbf{U}$, and its column of $\mathbf{L}$ is subtracted. The rows without a position stay in `x` as candidates for the
pivot.

### Solving

`solve()` does the two passes of equation (7.3), also column by column: as soon as one unknown is known, the code subtracts its effect from all
others.

```cpp src/compute/sparse_solver.cpp
const auto eliminate = [&x](const Factor& factor, std::size_t k) {
    const Scalar value = x[k];
    if (value == Scalar{0}) return;
    for (std::size_t e = factor.start[k]; e < factor.start[k + 1]; ++e)
        x[factor.row[e]] -= factor.value[e] * value;
};
for (std::size_t k = 0; k < n_; ++k) eliminate(lower_, k);
for (std::size_t k = n_; k-- > 0;) {
    x[k] /= u_diag_[k];
    eliminate(upper_, k);
}
```

The second line of `eliminate` skips unknowns that are zero. For a fault, the right side has one nonzero entry, so the forward pass skips
everything before it. In the worked example, that left bus 6 as the only step. Around this code, two lists put the rows in the order of the pivots and
put the solution back in the order of the buses.

### Pivots and singular matrices

A pivot that is close to zero makes the result inaccurate, because rounding errors are divided by it. The usual cure is to take the largest
entry of the column instead. But that breaks the order that keeps the factors sparse. Vail compromises:

```cpp src/compute/sparse_solver.cpp
if (!(largest >= pivot_tol)) return false; // singular, or so close that the answer would mean nothing
if (row_position_[column] == kNone &&
    std::abs(x[column]) >= std::max(pivot_tol, kDiagonalPreference * largest)) pivot_row = column;
```

The diagonal entry stays the pivot unless it's less than one thousandth of the largest candidate, because `kDiagonalPreference` is `1e-3`. In
a network matrix, the diagonal is usually the largest, so the order holds. If no candidate reaches `pivot_tol`, which is
$10^{-12}$, then `factorize()` returns `false`.

A singular matrix has a physical meaning too: some voltage isn't fixed by anything. The following table lists the cases and what Vail does.

| Case | What happens |
| --- | --- |
| A fault study with a part of the network that has no path to ground | Every diagonal entry gets an extra $-j10^{-11}$, so that the matrix can be factored. The impedance to ground comes out enormous, and the fault current close to zero. |
| A power flow with a part that isn't connected to the swing bus | The check before the solution finds it, and the study isn't solved. [Power flow](08-power-flow.md#islands) has the details. |
| Any other singular matrix | The fault reports that it could not be solved, or the power flow reports that it didn't converge. |

## Factor once, solve many times

To factor costs more than to solve: in the grid above, nine times more. And the factors don't depend on the right side. So when several
questions share a network, you factor it once.

A single fault with inverters shows how this works:

```cpp src/shortcircuit/short_circuit_solver.cpp
compute::SparseLUSolver<Complex> lu1, lu2, lu0;
if (!lu1.factorize(y1) || !lu2.factorize(y2) || !lu0.factorize(y0)) {
    return res;
}

// Extract column f_idx of Z1, Z2, Z0
std::vector<Complex> e_f(n, Complex{0.0, 0.0});
e_f[f_idx] = {1.0, 0.0};
const std::vector<Complex> z1_col_f = lu1.solve(e_f);
const std::vector<Complex> z2_col_f = lu2.solve(e_f);
const std::vector<Complex> z0_col_f = lu0.solve(e_f);
```

It factors three matrices, one for each sequence, and solves once with each. Then the current of the inverters depends on the voltage, and the
voltage on that current. The solver repeats until the two agree, and each round costs two more solutions with `lu1` and `lu2`, but no new factors.
[Short circuits](09-short-circuit.md) explains that loop.

When you need several columns of $\mathbf{Z}$, `solve_unit_columns()` solves for a list of buses with the same factors. Simultaneous faults
use it, with one column for each faulted bus. So do batches of faults.

> **Limitation:** Vail doesn't keep factors between faults. Each fault builds and factors its three matrices again, also in a sweep, in
> **Fault Levels**, and in the searches of a coordination study. In a power flow, each iteration orders and factors the matrix again, even when only
> its values change. The results don't depend on this, but larger networks take more work than they need to.

## Use all processor cores

A single factorization runs on one core. Vail uses the other cores by solving independent cases at the same time. The function for this is
short enough to read in full:

```cpp include/vail/core/parallel.hpp
template <class F>
void in_parallel(std::size_t count, const F& f) {
    std::atomic<std::size_t> next{0};
    std::atomic<bool> stop{false};
    std::exception_ptr failed;
    const auto work = [&] {
        for (std::size_t i = next++; i < count && !stop; i = next++) {
            try {
                f(i);
            } catch (...) {
                if (!stop.exchange(true)) failed = std::current_exception();
            }
        }
    };
    const std::size_t threads =
        std::min<std::size_t>(count, std::max(1u, std::thread::hardware_concurrency()));
    std::vector<std::thread> pool;
    for (std::size_t t = 1; t < threads; ++t) pool.emplace_back(work);
    work();
    for (auto& t : pool) t.join();
    if (failed) std::rethrow_exception(failed);
}
```

Think of a ticket machine. `next` is the number on the next ticket. Each thread takes a ticket, does that job, and comes back for another, until
there are none left. `std::atomic` makes sure that two threads never get the same ticket. A long job holds up one thread, and the others carry
on.

If a job fails, `stop` tells the other threads to finish what they're doing, and the first error goes to the caller. The thread that called the
function works too, so a computer with 8 hardware threads gets 7 extra ones.

`solve_unit_columns()` has a simpler scheme. With 8 columns or more, it gives each thread an equal share. All columns cost about the same, so that
works well. With fewer, it uses one thread, because starting threads would cost more than it saves.

![Two charts of nine jobs on three threads. With tickets, jobs of different length fill the time evenly. With equal shares, each thread has three jobs.](figures/07-threads.svg "Tickets suit jobs of different length, and equal shares suit equal jobs")

The following calculations run in parallel:

| Calculation | One job is |
| --- | --- |
| A power flow study | One contingency |
| A fault sweep from a script | One fault, with its relays if you ask for them |
| Curves along a line, such as the path of a fault | One position on the line |
| Evaluating coordination pairs | One case of a pair |
| Searching for the worst cases | One set of outages, then one check and type of fault |
| Coverage of relays | One relay, or one relay with one set of outages |

Every job writes to its own place in the list of results. So the results and their order are the same on any number of cores.

## The batch backend and the GPU {#gpu}

Vail can also use a graphics card, through OpenCL. Before you count on it, know what it does, because it's a narrow task.

The backend doesn't solve sparse matrices. It starts where the sparse solver ends. For each fault, it gets the three impedances seen from the
fault, the voltage before the fault, the fault impedance, and the type of fault. It returns the sequence and phase currents, and the voltages at
the fault. That's a page of arithmetic for each fault, which needs nothing from the other faults. A graphics processor is made for that
kind of work.

```cpp include/vail/compute/gpu_backend.hpp
struct BatchedFaultTask {
    int fault_bus_idx{0};
    /// Fault type code:
    /// 0 = 3LG/3L, 1 = 1LG_A, 2 = 1LG_B, 3 = 1LG_C,
    /// 4 = 2L_BC,  5 = 2L_CA, 6 = 2L_AB,
    /// 7 = 2LG_BC, 8 = 2LG_CA, 9 = 2LG_AB
    int fault_type_code{0};
    Complex v_pre_pu{1.0, 0.0};
    Complex z0_th_pu{0.0, 0.1};
    Complex z1_th_pu{0.0, 0.1};
    Complex z2_th_pu{0.0, 0.1};
    Complex z_fault_pu{0.0, 0.0};
};
```

### How it finds a GPU

When a program creates the backend, it looks for the OpenCL library of the operating system, such as `OpenCL.dll` on Windows or `libOpenCL.so` on Linux. It loads
the library while the program runs, so Vail needs no OpenCL to build or to start. Then it takes the first GPU that can calculate with 64-bit
numbers. Cards without them don't count, because 32-bit numbers have only about seven digits.

If anything is missing, the same formulas run on the processor. The code exists twice: once in C++, as `solve_single_fault_cpu()`, and once in the
language of OpenCL, as a text inside `gpu_backend.cpp`. The test program compares the two on 1,000 faults of all ten types, and accepts
differences up to $10^{-11}$ per unit. The following figure shows the choice.

![A flow chart: a batch of faults goes to the OpenCL kernel if there is a suitable GPU, and to the processor if there is none or if a call fails.](figures/07-batch.svg "Where a batch of faults is calculated")

### What uses it

The following table shows where the backend runs.

| Part of Vail | Uses the batch backend |
| --- | --- |
| The application | No |
| The `vail` Python module, with `study.sweep()` | No. It uses all processor cores. |
| The command-line program `vail_cli` | Yes, for a benchmark of 100,000 faults |
| The C interface, with `run_gpu_batch_fault_sweep()` in the `pyvail` package | Yes |
| `ShortCircuitSolver::run_fault_sweep()` in the C++ library | Yes, but only tests call it |

> **Limitation:** Neither the application nor the `vail` Python module uses the GPU. The batch leaves out what those need: inverters, the voltages
> at other buses, the currents in branches, and the relays. The backend has a second kernel, for positive-sequence voltages at all buses, that nothing
> calls.

A GPU isn't always faster, either. To see how yours does, run the benchmark:

```shell
vail_cli
```

The last section compares the two. On a computer with a GeForce RTX 3070 Ti, the processor took 5 ms for 100,000 faults, and the GPU took 13 ms.
For a task this small, packing the data and copying it to the card and back cancels the advantage. The two results differed by at most
$5 \cdot 10^{-15}$ per unit.

## Check the numbers yourself

The following script repeats the worked examples, including the order and the pivots, and compares the column of $\mathbf{Z}$ with a fault in Vail. It
also counts entries and multiplications for the larger networks.

```shell
python docs/guide/examples/ch07_sparse_solver.py
```

The output is as follows:

<!-- output: ch07_sparse_solver.py -->
```output
Three unknowns, in the order 1, 2, 3
  pivots 4, 2.7500, 1.7273   solution 1.0000, 2.0000, 3.0000
In the order 2, 3, 1
  pivots 3, 2, 3.1667   no fill-in

Six buses: 16 entries of 36. Order [1, 2, 5, 4, 3, 6]
  1 to 6          20 entries in L and U
  worst first     24 entries in L and U
  minimum degree  16 entries in L and U
Pivots
  bus 1: 0.6118-23.7011j
  bus 2: 3.7843-29.8328j
  bus 5: 2.3334-26.3533j
  bus 4: 0.9686-26.1823j
  bus 3: 4.4451-36.8809j
  bus 6: 0.4872-6.7488j
Column 3 of Z, and the voltage with a fault at bus 3
  bus  Z by hand           |V| by hand  |V| in Vail
  1    0.001346+0.059979j  0.46720      0.46720
  2    0.002533+0.092465j  0.17904      0.17904
  3    0.005634+0.112369j  0.00000      0.00000
  4    0.004898+0.085707j  0.23707      0.23707
  5    0.000689+0.053602j  0.52418      0.52418
  6    0.005637+0.112385j  0.00014      0.00014
Z1 at bus 3 in Vail: 0.005634+0.112369j

Network          order            entries of L and U   factor    solve
14 buses         as numbered           98 of       196       156       84
                 minimum degree        62 of       196        46       48
Grid of 900      as numbered       53,158 of   810,000   774,909   52,258
                 minimum degree    19,802 of   810,000   178,969   18,902
```

Bus 6 has 0.00014 of its voltage left, although nothing feeds it without the inverter. The charging of the line raises its voltage slightly above that
of bus 3.

> **Try it:** In the script, set `AT` to 5, for a fault at bus 5. Bus 5 comes third in the order, so the forward pass has
> more to do.

## Where to find it in the code

The following table lists the files of this chapter. Headers (`.hpp`) are in `include/vail/`, and sources (`.cpp`) are in `src/`. Tests are in
`tests/`, at the top of the repository.

| File | What it holds |
| --- | --- |
| `compute/sparse_solver.hpp` | The sparse matrix, its builder, and the interface of the solver |
| `compute/sparse_solver.cpp` | Minimum degree, the factorization, the two passes, and the functions that build $\mathbf{Y}$ |
| `core/parallel.hpp` | `in_parallel()` |
| `compute/gpu_backend.cpp` | Batches of faults, in C++ and OpenCL |
| `shortcircuit/` | Uses the complex solver |
| `powerflow/` | Uses the real solver |
| `tests/test_sparse.cpp` | Compares the solver with elimination on full matrices |
| `tests/test_gpu_compute.cpp` | Compares the GPU with the processor |

## What to remember

- A fault needs a few columns of $\mathbf{Z}$, and each one is the solution of $\mathbf{Y}\mathbf{V} = \mathbf{I}$ with a single 1 on the right side.
- To eliminate a bus is to reduce the network. Its neighbors become connected to each other, and that's what fill-in is.
- Vail eliminates the bus with the fewest neighbors first. A network without loops then has no fill-in at all.
- Independent cases run on all processor cores. The GPU backend handles only batches of simple faults, and the application doesn't use it.

Next, [power flow](08-power-flow.md) puts the real version of this solver to work.
