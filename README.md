# Activity 4 — Game 7: Toll Master (The Smart Toll Puzzle)

Selected from **DSA Game Challenges (Page 8)** — *Queue + Stack (Undo) + Greedy*.

## Overview

In **Toll Master**, you act as a toll plaza controller managing a queue of waiting vehicles:
- **Small vehicles (`S#id`)** use **1 gate unit** and exit in **1 pass**.
- **Long vehicles (`L#id`)** use **2 gate units** per pass and need **2 passes**: Pass 1 moves them to the **Waiting Area**, and Pass 2 exits them.
- The **Toll Gate** has a capacity of **2 units per round** (`1 Small`, `2 Small`, or `1 Long pass`).

## Data Structures Implemented (From Scratch)

1. **`VehicleQueue` (Singly Linked List — FIFO Queue)**
   - Implements `enqueue` (O(1) rear), `dequeue` (O(1) front), `peekFront`, `peekSecond`, `getAt`, `findIndexById`, `updateById`, `removeById`, `removeAt`, and `clear`.
2. **`UndoStack` (Singly Linked List — LIFO Stack)**
   - Stores full `GameSnapshot` states before each round (`push`, `pop`, `peek`, `clear`) so **Undo** cleanly restores the queue, waiting area, exited list, and round counter.
3. **Fixed-Capacity Arrays**
   - `waitingArea[MAX_CAPACITY]` (enforcing `LEVEL3_WAITING_LIMIT = 2` in Level 3) and `exited[MAX_CAPACITY]`.
4. **Greedy Optimizer**
   - Computes theoretical optimal minimum rounds: $\lceil S/2 \rceil + 2L$ for Free Selection, and exact greedy simulation for Strict FIFO with waiting limit.
   - Provides live **Greedy Hints** during gameplay and a **Greedy Auto-Solver Demo** comparing Free Selection vs. Strict FIFO.

## Menu-Driven Features & CRUD Operations

- **Option 1 — Vehicle Queue Management (CRUD)**
  - **Create**: Enqueue a Small or Long vehicle with a custom or auto-generated ID.
  - **Read**: Inspect all queued vehicles (position, type, gate units, passes needed) plus optimal round estimates.
  - **Update**: Change a vehicle's type (`Small` $\leftrightarrow$ `Long`) by ID.
  - **Delete**: Dequeue from the front (FIFO) or remove any vehicle by ID, or clear/reload the PDF preset (`S#1, L#2, S#3, L#4, S#5, S#6`).
- **Options 2–4 — Play Levels 1, 2, and 3**
  - **Level 1 (Basic)**: Free selection from queue/waiting area + Undo Stack.
  - **Level 2 (Strategy)**: Free selection scored against the greedy optimal round target.
  - **Level 3 (Advanced)**: Strict FIFO (front vehicle only, or two adjacent front Small vehicles), Waiting Area limit of 2, and Undo Stack.
- **Option 5 — Greedy Auto-Solver Demo**
  - Demonstrates step-by-step Free Selection (6 rounds on PDF preset) vs. Strict FIFO (7 rounds on PDF preset).
- **Option 6 — Automated Test Suite**
  - Runs 23 unit and integration tests covering Queue FIFO, Stack LIFO Undo, CRUD operations, gate validation, Level 3 Strict FIFO, and Waiting Area capacity limits.

## Build & Run

```powershell
g++ -std=c++17 -Wall -Wextra -Werror -O2 -static toll_master.cpp -o toll_master.exe -lws2_32
.\toll_master.exe
```

To run the interactive **Web UI** on `http://localhost:8080`:

```powershell
.\toll_master.exe --serve 8080
```

To run the automated test suite directly:

```powershell
.\toll_master.exe --test
```
