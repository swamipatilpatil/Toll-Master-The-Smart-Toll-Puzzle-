#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

constexpr int GATE_CAPACITY = 2;
constexpr int MAX_CAPACITY = 128;
constexpr int LEVEL3_WAITING_LIMIT = 2;

enum class VehicleType { SMALL = 1, LONG = 2 };

struct Vehicle {
    int id = 0;
    VehicleType type = VehicleType::SMALL;
    int remainingPasses = 1;

    Vehicle() = default;
    Vehicle(int idVal, VehicleType t)
        : id(idVal),
          type(t),
          remainingPasses(t == VehicleType::SMALL ? 1 : 2) {}

    int unitCost() const {
        return type == VehicleType::SMALL ? 1 : 2;
    }

    std::string typeName() const {
        return type == VehicleType::SMALL ? "Small" : "Long";
    }

    std::string code() const {
        return std::string(type == VehicleType::SMALL ? "S#" : "L#") +
               std::to_string(id);
    }
};

// ----------------------------------------------------------------------------
// Linked-List Implementation of FIFO Queue
// ----------------------------------------------------------------------------
class VehicleQueue {
private:
    struct Node {
        Vehicle data;
        Node* next;
        explicit Node(const Vehicle& v) : data(v), next(nullptr) {}
    };

    Node* frontPtr = nullptr;
    Node* rearPtr = nullptr;
    int count = 0;

public:
    VehicleQueue() = default;

    ~VehicleQueue() { clear(); }

    VehicleQueue(const VehicleQueue& other) { copyFrom(other); }

    VehicleQueue& operator=(const VehicleQueue& other) {
        if (this != &other) {
            clear();
            copyFrom(other);
        }
        return *this;
    }

    void copyFrom(const VehicleQueue& other) {
        Node* curr = other.frontPtr;
        while (curr != nullptr) {
            enqueue(curr->data);
            curr = curr->next;
        }
    }

    void clear() {
        while (frontPtr != nullptr) {
            Node* temp = frontPtr;
            frontPtr = frontPtr->next;
            delete temp;
        }
        rearPtr = nullptr;
        count = 0;
    }

    bool isEmpty() const { return count == 0; }
    int size() const { return count; }

    // Enqueue at rear (O(1))
    void enqueue(const Vehicle& v) {
        Node* node = new Node(v);
        if (rearPtr == nullptr) {
            frontPtr = rearPtr = node;
        } else {
            rearPtr->next = node;
            rearPtr = node;
        }
        ++count;
    }

    // Dequeue from front (O(1))
    bool dequeue(Vehicle& out) {
        if (isEmpty()) {
            return false;
        }
        Node* temp = frontPtr;
        out = temp->data;
        frontPtr = frontPtr->next;
        if (frontPtr == nullptr) {
            rearPtr = nullptr;
        }
        delete temp;
        --count;
        return true;
    }

    bool peekFront(Vehicle& out) const {
        if (isEmpty()) return false;
        out = frontPtr->data;
        return true;
    }

    bool peekSecond(Vehicle& out) const {
        if (count < 2) return false;
        out = frontPtr->next->data;
        return true;
    }

    bool getAt(int index, Vehicle& out) const {
        if (index < 0 || index >= count) return false;
        Node* curr = frontPtr;
        for (int i = 0; i < index; ++i) {
            curr = curr->next;
        }
        out = curr->data;
        return true;
    }

    int findIndexById(int id) const {
        Node* curr = frontPtr;
        int idx = 0;
        while (curr != nullptr) {
            if (curr->data.id == id) return idx;
            curr = curr->next;
            ++idx;
        }
        return -1;
    }

    bool updateById(int id, VehicleType newType, int newId = -1) {
        Node* curr = frontPtr;
        while (curr != nullptr) {
            if (curr->data.id == id) {
                if (newId > 0) {
                    curr->data.id = newId;
                }
                curr->data.type = newType;
                curr->data.remainingPasses =
                    (newType == VehicleType::SMALL) ? 1 : 2;
                return true;
            }
            curr = curr->next;
        }
        return false;
    }

    bool removeAt(int index, Vehicle& removed) {
        if (index < 0 || index >= count) return false;
        if (index == 0) {
            return dequeue(removed);
        }
        Node* prev = frontPtr;
        for (int i = 0; i < index - 1; ++i) {
            prev = prev->next;
        }
        Node* target = prev->next;
        removed = target->data;
        prev->next = target->next;
        if (target == rearPtr) {
            rearPtr = prev;
        }
        delete target;
        --count;
        return true;
    }

    bool removeById(int id, Vehicle& removed) {
        int idx = findIndexById(id);
        if (idx < 0) return false;
        return removeAt(idx, removed);
    }

    std::vector<Vehicle> toVector() const {
        std::vector<Vehicle> result;
        result.reserve(static_cast<size_t>(count));
        Node* curr = frontPtr;
        while (curr != nullptr) {
            result.push_back(curr->data);
            curr = curr->next;
        }
        return result;
    }

    std::string toDisplayString() const {
        if (isEmpty()) return "[EMPTY]";
        std::ostringstream oss;
        oss << "[FRONT] ";
        Node* curr = frontPtr;
        while (curr != nullptr) {
            oss << curr->data.code() << "(p=" << curr->data.remainingPasses
                << ")";
            if (curr->next != nullptr) oss << " -> ";
            curr = curr->next;
        }
        oss << " [REAR]";
        return oss.str();
    }
};

// ----------------------------------------------------------------------------
// Snapshot & Linked-List Implementation of LIFO Undo Stack
// ----------------------------------------------------------------------------
struct GameSnapshot {
    VehicleQueue queueState;
    Vehicle waitingArea[MAX_CAPACITY];
    int waitingCount = 0;
    Vehicle exited[MAX_CAPACITY];
    int exitedCount = 0;
    int roundNumber = 0;
    std::string moveDescription;
};

class UndoStack {
private:
    struct Node {
        GameSnapshot data;
        Node* next;
        explicit Node(const GameSnapshot& snap) : data(snap), next(nullptr) {}
    };

    Node* topPtr = nullptr;
    int count = 0;

    void copyFrom(const UndoStack& other) {
        std::vector<GameSnapshot> buffer;
        Node* curr = other.topPtr;
        while (curr != nullptr) {
            buffer.push_back(curr->data);
            curr = curr->next;
        }
        for (auto it = buffer.rbegin(); it != buffer.rend(); ++it) {
            push(*it);
        }
    }

public:
    UndoStack() = default;
    ~UndoStack() { clear(); }

    UndoStack(const UndoStack& other) { copyFrom(other); }
    UndoStack& operator=(const UndoStack& other) {
        if (this != &other) {
            clear();
            copyFrom(other);
        }
        return *this;
    }

    void clear() {
        while (topPtr != nullptr) {
            Node* temp = topPtr;
            topPtr = topPtr->next;
            delete temp;
        }
        count = 0;
    }

    bool isEmpty() const { return count == 0; }
    int size() const { return count; }

    // Push onto top of stack (O(1))
    void push(const GameSnapshot& snap) {
        Node* node = new Node(snap);
        node->next = topPtr;
        topPtr = node;
        ++count;
    }

    // Pop from top of stack (O(1))
    bool pop(GameSnapshot& out) {
        if (isEmpty()) return false;
        Node* temp = topPtr;
        out = temp->data;
        topPtr = topPtr->next;
        delete temp;
        --count;
        return true;
    }

    bool peek(GameSnapshot& out) const {
        if (isEmpty()) return false;
        out = topPtr->data;
        return true;
    }

    std::vector<GameSnapshot> toVector() const {
        std::vector<GameSnapshot> items;
        Node* curr = topPtr;
        while (curr != nullptr) {
            items.push_back(curr->data);
            curr = curr->next;
        }
        return items;
    }

    std::string toDisplayString() const {
        if (isEmpty()) return "[EMPTY]";
        std::ostringstream oss;
        oss << "[TOP] ";
        Node* curr = topPtr;
        while (curr != nullptr) {
            oss << "R" << curr->data.roundNumber + 1 << "("
                << curr->data.moveDescription << ")";
            if (curr->next != nullptr) oss << " -> ";
            curr = curr->next;
        }
        return oss.str();
    }
};

// ----------------------------------------------------------------------------
// Selection & Toll Master Game Engine
// ----------------------------------------------------------------------------
enum class SourceZone { QUEUE = 1, WAITING = 2 };

struct VehiclePick {
    SourceZone zone;
    int index;  // 0-based index in the chosen zone
};

struct MoveResult {
    bool ok = false;
    std::string message;
};

class TollMasterEngine {
public:
    VehicleQueue queue;
    Vehicle waitingArea[MAX_CAPACITY];
    int waitingCount = 0;
    Vehicle exited[MAX_CAPACITY];
    int exitedCount = 0;
    UndoStack undoStack;

    int roundNumber = 0;
    int level = 1;  // 1: Basic, 2: Strategy, 3: Advanced (Strict FIFO + Limit)
    int waitingLimit = MAX_CAPACITY;
    int nextAutoId = 1;

    void resetRoundStateOnly(const VehicleQueue& initialQueue, int selectedLevel) {
        queue = initialQueue;
        waitingCount = 0;
        exitedCount = 0;
        undoStack.clear();
        roundNumber = 0;
        level = selectedLevel;
        waitingLimit = (selectedLevel == 3) ? LEVEL3_WAITING_LIMIT : MAX_CAPACITY;
    }

    void loadPdfPreset() {
        queue.clear();
        waitingCount = 0;
        exitedCount = 0;
        undoStack.clear();
        roundNumber = 0;
        // PDF Page 8 verified example: S#1, L#2, S#3, L#4, S#5, S#6
        queue.enqueue(Vehicle(1, VehicleType::SMALL));
        queue.enqueue(Vehicle(2, VehicleType::LONG));
        queue.enqueue(Vehicle(3, VehicleType::SMALL));
        queue.enqueue(Vehicle(4, VehicleType::LONG));
        queue.enqueue(Vehicle(5, VehicleType::SMALL));
        queue.enqueue(Vehicle(6, VehicleType::SMALL));
        nextAutoId = 7;
    }

    int totalRemainingVehicles() const {
        return queue.size() + waitingCount;
    }

    bool isWon() const {
        return queue.isEmpty() && waitingCount == 0 && exitedCount > 0;
    }

    GameSnapshot captureSnapshot(const std::string& desc) const {
        GameSnapshot snap;
        snap.queueState = queue;
        snap.waitingCount = waitingCount;
        for (int i = 0; i < waitingCount; ++i) {
            snap.waitingArea[i] = waitingArea[i];
        }
        snap.exitedCount = exitedCount;
        for (int i = 0; i < exitedCount; ++i) {
            snap.exited[i] = exited[i];
        }
        snap.roundNumber = roundNumber;
        snap.moveDescription = desc;
        return snap;
    }

    void restoreSnapshot(const GameSnapshot& snap) {
        queue = snap.queueState;
        waitingCount = snap.waitingCount;
        for (int i = 0; i < waitingCount; ++i) {
            waitingArea[i] = snap.waitingArea[i];
        }
        exitedCount = snap.exitedCount;
        for (int i = 0; i < exitedCount; ++i) {
            exited[i] = snap.exited[i];
        }
        roundNumber = snap.roundNumber;
    }

    // Theoretical minimum for Free Selection: ceil(S / 2) + 2 * L
    static int computeFreeSelectionMinRounds(const VehicleQueue& q,
                                             int waitCount) {
        int smallCount = 0;
        int longPass1Count = 0;
        std::vector<Vehicle> items = q.toVector();
        for (const auto& v : items) {
            if (v.type == VehicleType::SMALL) {
                ++smallCount;
            } else {
                ++longPass1Count;
            }
        }
        int smallRounds = (smallCount + 1) / 2;
        int longRounds = longPass1Count * 2 + waitCount;
        return smallRounds + longRounds;
    }

    // Greedy simulation for Strict FIFO (with waiting limit)
    static int computeStrictFifoMinRounds(const VehicleQueue& initialQ,
                                          int initialWaitCount,
                                          const Vehicle* initialWaitArr,
                                          int waitLimit) {
        VehicleQueue simQ = initialQ;
        std::vector<Vehicle> simWait(initialWaitArr,
                                     initialWaitArr + initialWaitCount);
        int rounds = 0;

        while (!simQ.isEmpty() || !simWait.empty()) {
            if (simQ.isEmpty()) {
                // Only waiting-area long vehicles remain; each takes 1 round.
                simWait.pop_back();
                ++rounds;
                continue;
            }

            Vehicle front;
            simQ.peekFront(front);

            if (front.type == VehicleType::SMALL) {
                Vehicle second;
                if (simQ.peekSecond(second) &&
                    second.type == VehicleType::SMALL) {
                    // Pair two adjacent front small cars
                    simQ.dequeue(front);
                    simQ.dequeue(second);
                } else {
                    simQ.dequeue(front);
                }
                ++rounds;
            } else {
                // Front is LONG: needs waiting space for pass 1
                if (static_cast<int>(simWait.size()) < waitLimit) {
                    simQ.dequeue(front);
                    front.remainingPasses = 1;
                    simWait.push_back(front);
                    ++rounds;
                } else {
                    // Waiting area full -> give Pass 2 to a waiting Long
                    simWait.pop_back();
                    ++rounds;
                }
            }
        }
        return rounds;
    }

    int computeBestPossibleRounds() const {
        if (level == 3) {
            return computeStrictFifoMinRounds(queue, waitingCount, waitingArea,
                                              waitingLimit);
        }
        return computeFreeSelectionMinRounds(queue, waitingCount);
    }

    MoveResult processRound(const std::vector<VehiclePick>& picks) {
        if (picks.empty()) {
            return {false, "Invalid round: select at least 1 vehicle."};
        }
        if (picks.size() > 2) {
            return {false,
                    "Invalid round: gate can take at most 2 small vehicles."};
        }

        // Reject duplicate picks
        if (picks.size() == 2 && picks[0].zone == picks[1].zone &&
            picks[0].index == picks[1].index) {
            return {false, "Invalid round: cannot select the same vehicle twice."};
        }

        // Resolve picked vehicles and verify indices
        std::vector<Vehicle> chosen;
        for (const auto& p : picks) {
            Vehicle v;
            if (p.zone == SourceZone::QUEUE) {
                if (!queue.getAt(p.index, v)) {
                    return {false, "Invalid queue selection index."};
                }
            } else {
                if (p.index < 0 || p.index >= waitingCount) {
                    return {false, "Invalid waiting-area selection index."};
                }
                v = waitingArea[p.index];
            }
            chosen.push_back(v);
        }

        // Validate gate capacity (2 units per round)
        int totalUnits = 0;
        for (const auto& v : chosen) {
            totalUnits += v.unitCost();
        }
        if (totalUnits > GATE_CAPACITY) {
            if (chosen.size() == 2 &&
                (chosen[0].type == VehicleType::LONG ||
                 chosen[1].type == VehicleType::LONG)) {
                return {false,
                        "Invalid round: Gate capacity is 2 units. Cannot mix "
                        "Long (2u) with another vehicle or pass 2 Longs."};
            }
            return {false, "Invalid round: Gate capacity exceeded (max 2 units)."};
        }

        // Level 3 Strict FIFO & Waiting Limit Rules
        if (level == 3) {
            if (picks.size() == 1) {
                if (picks[0].zone == SourceZone::QUEUE && picks[0].index != 0) {
                    return {false,
                            "Level 3 Strict FIFO: you can only pick the FRONT "
                            "vehicle from the queue (or a vehicle in Waiting "
                            "Area)."};
                }
            } else {  // 2 vehicles (both must be Small)
                for (const auto& p : picks) {
                    if (p.zone != SourceZone::QUEUE) {
                        return {false,
                                "Level 3 Strict FIFO: waiting area only holds "
                                "Long vehicles."};
                    }
                }
                int minIdx = std::min(picks[0].index, picks[1].index);
                int maxIdx = std::max(picks[0].index, picks[1].index);
                if (minIdx != 0 || maxIdx != 1) {
                    return {false,
                            "Level 3 Strict FIFO: two Small vehicles can pass "
                            "together only if they are the first two adjacent "
                            "vehicles at the front of the queue."};
                }
            }

            if (picks.size() == 1 && picks[0].zone == SourceZone::QUEUE &&
                chosen[0].type == VehicleType::LONG &&
                waitingCount >= waitingLimit) {
                return {false,
                        "Level 3 Waiting Limit reached (" +
                            std::to_string(waitingLimit) +
                            " vehicles max)! Complete Pass 2 for a vehicle in "
                            "the Waiting Area first."};
            }
        }

        // Build move description & save snapshot to Undo Stack BEFORE mutation
        std::ostringstream desc;
        for (size_t i = 0; i < chosen.size(); ++i) {
            if (i > 0) desc << " + ";
            desc << chosen[i].code();
            if (chosen[i].type == VehicleType::LONG) {
                desc << (picks[i].zone == SourceZone::QUEUE ? "(P1)" : "(P2)");
            }
        }
        undoStack.push(captureSnapshot(desc.str()));

        // Apply round changes
        // Remove queue picks in descending index order so indices stay valid
        std::vector<int> qIndices;
        std::vector<int> wIndices;
        for (const auto& p : picks) {
            if (p.zone == SourceZone::QUEUE) {
                qIndices.push_back(p.index);
            } else {
                wIndices.push_back(p.index);
            }
        }
        std::sort(qIndices.rbegin(), qIndices.rend());
        std::sort(wIndices.rbegin(), wIndices.rend());

        std::ostringstream outcome;
        outcome << "Round " << (roundNumber + 1) << " cleared: ";
        bool firstOut = true;

        for (int idx : qIndices) {
            Vehicle removed;
            queue.removeAt(idx, removed);
            if (removed.type == VehicleType::SMALL) {
                removed.remainingPasses = 0;
                exited[exitedCount++] = removed;
                if (!firstOut) outcome << ", ";
                outcome << removed.code() << " exited";
                firstOut = false;
            } else {
                // Pass 1 of Long vehicle -> moves to Waiting Area
                removed.remainingPasses = 1;
                waitingArea[waitingCount++] = removed;
                if (!firstOut) outcome << ", ";
                outcome << removed.code()
                        << " completed Pass 1 -> moved to Waiting Area";
                firstOut = false;
            }
        }

        for (int idx : wIndices) {
            Vehicle v = waitingArea[idx];
            for (int j = idx; j < waitingCount - 1; ++j) {
                waitingArea[j] = waitingArea[j + 1];
            }
            --waitingCount;
            v.remainingPasses = 0;
            exited[exitedCount++] = v;
            if (!firstOut) outcome << ", ";
            outcome << v.code() << " completed Pass 2 -> EXITED";
            firstOut = false;
        }

        ++roundNumber;
        return {true, outcome.str()};
    }

    MoveResult undoLastRound() {
        GameSnapshot prev;
        if (!undoStack.pop(prev)) {
            return {false, "Undo Stack is empty! Nothing to undo."};
        }
        restoreSnapshot(prev);
        return {true, "Undid move (" + prev.moveDescription +
                          "). Restored to Round " +
                          std::to_string(roundNumber) + "."};
    }

    std::string getGreedyHint() const {
        if (queue.isEmpty() && waitingCount == 0) {
            return "All vehicles have already exited!";
        }
        if (level == 3) {
            if (queue.isEmpty()) {
                return "Greedy Hint: Pass " + waitingArea[0].code() +
                       " from Waiting Area (Pass 2 -> Exit).";
            }
            Vehicle front;
            queue.peekFront(front);
            if (front.type == VehicleType::SMALL) {
                Vehicle second;
                if (queue.peekSecond(second) &&
                    second.type == VehicleType::SMALL) {
                    return "Greedy Hint: Pair adjacent front Small cars: " +
                           front.code() + " + " + second.code() + " (2 units).";
                }
                return "Greedy Hint: Pass front Small car " + front.code() +
                       " (1 unit; next is Long or end).";
            }
            if (waitingCount >= waitingLimit) {
                return "Greedy Hint: Waiting Area full! Pass " +
                       waitingArea[0].code() + " from Waiting Area (Pass 2).";
            }
            return "Greedy Hint: Pass front Long vehicle " + front.code() +
                   " (Pass 1 -> Waiting Area).";
        }

        // Level 1 & 2 Free Selection Greedy Hint: pair any two Smalls first
        std::vector<Vehicle> items = queue.toVector();
        std::vector<int> smallIndices;
        for (size_t i = 0; i < items.size(); ++i) {
            if (items[i].type == VehicleType::SMALL) {
                smallIndices.push_back(static_cast<int>(i));
            }
        }
        if (smallIndices.size() >= 2) {
            return "Greedy Hint: Pair two Small vehicles: " +
                   items[smallIndices[0]].code() + " + " +
                   items[smallIndices[1]].code() + " (2 units).";
        }
        if (smallIndices.size() == 1) {
            return "Greedy Hint: Pass remaining Small vehicle " +
                   items[smallIndices[0]].code() + " (1 unit).";
        }
        if (waitingCount > 0) {
            return "Greedy Hint: Finish Pass 2 for " + waitingArea[0].code() +
                   " from Waiting Area (2 units).";
        }
        return "Greedy Hint: Start Pass 1 for " + items[0].code() +
               " from Queue (2 units).";
    }

    void printPlazaState() const {
        std::cout << "\n+--------------------------------------------------------------+\n";
        std::cout << "| TOLL PLAZA STATUS   Round: " << std::setw(2) << roundNumber
                  << " | Level " << level << " | Gate Cap: 2 units   |\n";
        std::cout << "+--------------------------------------------------------------+\n";
        std::cout << "  QUEUE (FIFO) : " << queue.toDisplayString() << "\n";

        std::cout << "  WAITING AREA : ";
        if (waitingCount == 0) {
            std::cout << "[EMPTY]";
        } else {
            for (int i = 0; i < waitingCount; ++i) {
                std::cout << "[" << (i + 1) << "] " << waitingArea[i].code()
                          << "(passes left: 1)";
                if (i + 1 < waitingCount) std::cout << " | ";
            }
        }
        if (level == 3) {
            std::cout << "  (Limit: " << waitingCount << "/" << waitingLimit
                      << ")";
        }
        std::cout << "\n";

        std::cout << "  EXITED (" << exitedCount << ")  : ";
        if (exitedCount == 0) {
            std::cout << "[NONE]";
        } else {
            for (int i = 0; i < exitedCount; ++i) {
                std::cout << exited[i].code();
                if (i + 1 < exitedCount) std::cout << ", ";
            }
        }
        std::cout << "\n";

        std::cout << "  UNDO STACK   : " << undoStack.toDisplayString() << "\n";
        std::cout << "+--------------------------------------------------------------+\n";
    }
};

// ----------------------------------------------------------------------------
// Input Helpers
// ----------------------------------------------------------------------------
bool readInt(const std::string& prompt, int& out) {
    while (true) {
        std::cout << prompt;
        if (std::cin >> out) {
            return true;
        }
        if (std::cin.eof()) {
            return false;
        }
        std::cin.clear();
        std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
        std::cout << "  Invalid number. Please try again.\n";
    }
}

void printBanner() {
    std::cout << "\n==============================================================\n";
    std::cout << "         TOLL MASTER: THE SMART TOLL PUZZLE (Game 7)         \n";
    std::cout << "   Data Structures: Linked-List Queue + Linked-List Undo Stack\n";
    std::cout << "                    + Fixed Arrays + Greedy Optimizer         \n";
    std::cout << "==============================================================\n";
}

// ----------------------------------------------------------------------------
// CRUD Menu for Vehicle Queue Management
// ----------------------------------------------------------------------------
void runCrudMenu(TollMasterEngine& engine) {
    while (true) {
        std::cout << "\n--- VEHICLE QUEUE MANAGEMENT (CRUD) ---\n";
        std::cout << "Current Queue (" << engine.queue.size()
                  << " vehicles): " << engine.queue.toDisplayString() << "\n";
        std::cout << "1. [CREATE] Enqueue a new vehicle (Small or Long)\n";
        std::cout << "2. [READ]   View queue details & optimal round estimate\n";
        std::cout << "3. [UPDATE] Update a vehicle's type by ID\n";
        std::cout << "4. [DELETE] Remove a vehicle by ID (or Dequeue Front)\n";
        std::cout << "5. [PRESET] Load PDF example (S#1, L#2, S#3, L#4, S#5, S#6)\n";
        std::cout << "6. [CLEAR]  Empty the entire queue\n";
        std::cout << "0. Back to Main Menu\n";

        int choice = -1;
        if (!readInt("Select option: ", choice)) return;

        if (choice == 0) {
            return;
        } else if (choice == 1) {
            int typeChoice = 0;
            if (!readInt("Vehicle type (1 = Small [1u, 1 pass], 2 = Long [2u, 2 passes]): ",
                         typeChoice))
                return;
            if (typeChoice != 1 && typeChoice != 2) {
                std::cout << "  Error: Invalid vehicle type.\n";
                continue;
            }
            int customId = 0;
            if (!readInt("Enter positive Vehicle ID (or 0 for auto ID #" +
                             std::to_string(engine.nextAutoId) + "): ",
                         customId))
                return;
            int idToUse = (customId > 0) ? customId : engine.nextAutoId++;
            if (customId > 0 && engine.queue.findIndexById(idToUse) >= 0) {
                std::cout << "  Error: Vehicle ID #" << idToUse
                          << " already exists in queue.\n";
                continue;
            }
            if (customId >= engine.nextAutoId) {
                engine.nextAutoId = customId + 1;
            }
            Vehicle v(idToUse, typeChoice == 1 ? VehicleType::SMALL
                                               : VehicleType::LONG);
            engine.queue.enqueue(v);
            std::cout << "  [OK] Enqueued " << v.code() << " (" << v.typeName()
                      << ", " << v.remainingPasses << " pass(es)) at REAR.\n";
        } else if (choice == 2) {
            std::vector<Vehicle> items = engine.queue.toVector();
            std::cout << "\n  --- QUEUE INSPECTION (FIFO) ---\n";
            if (items.empty()) {
                std::cout << "  Queue is empty.\n";
            } else {
                int sCount = 0, lCount = 0;
                for (size_t i = 0; i < items.size(); ++i) {
                    std::cout << "  Pos " << (i + 1) << " : " << items[i].code()
                              << " | Type: " << std::setw(5)
                              << items[i].typeName()
                              << " | Gate Units: " << items[i].unitCost()
                              << " | Passes Needed: "
                              << items[i].remainingPasses << "\n";
                    if (items[i].type == VehicleType::SMALL)
                        ++sCount;
                    else
                        ++lCount;
                }
                int freeMin =
                    TollMasterEngine::computeFreeSelectionMinRounds(engine.queue,
                                                                    0);
                int fifoMin = TollMasterEngine::computeStrictFifoMinRounds(
                    engine.queue, 0, nullptr, LEVEL3_WAITING_LIMIT);
                std::cout << "  Summary: S=" << sCount << ", L=" << lCount
                          << " | Total Passes: " << (sCount + 2 * lCount)
                          << "\n";
                std::cout << "  Greedy Optimal Rounds -> Free Selection: "
                          << freeMin << " | Strict FIFO (limit 2): " << fifoMin
                          << "\n";
            }
        } else if (choice == 3) {
            if (engine.queue.isEmpty()) {
                std::cout << "  Queue is empty. Nothing to update.\n";
                continue;
            }
            int id = 0;
            if (!readInt("Enter Vehicle ID to update: ", id)) return;
            if (engine.queue.findIndexById(id) < 0) {
                std::cout << "  Error: Vehicle #" << id << " not found.\n";
                continue;
            }
            int newType = 0;
            if (!readInt("New type (1 = Small, 2 = Long): ", newType)) return;
            if (newType != 1 && newType != 2) {
                std::cout << "  Error: Invalid vehicle type.\n";
                continue;
            }
            VehicleType t =
                (newType == 1) ? VehicleType::SMALL : VehicleType::LONG;
            engine.queue.updateById(id, t);
            std::cout << "  [OK] Updated Vehicle #" << id << " to "
                      << (t == VehicleType::SMALL ? "Small (1 pass)"
                                                  : "Long (2 passes)")
                      << ".\n";
        } else if (choice == 4) {
            if (engine.queue.isEmpty()) {
                std::cout << "  Queue is empty. Nothing to delete.\n";
                continue;
            }
            int mode = 0;
            if (!readInt("1 = Dequeue Front (FIFO), 2 = Delete by Vehicle ID: ",
                         mode))
                return;
            Vehicle removed;
            if (mode == 1) {
                engine.queue.dequeue(removed);
                std::cout << "  [OK] Dequeued front vehicle: " << removed.code()
                          << ".\n";
            } else if (mode == 2) {
                int id = 0;
                if (!readInt("Enter Vehicle ID to delete: ", id)) return;
                if (engine.queue.removeById(id, removed)) {
                    std::cout << "  [OK] Deleted " << removed.code()
                              << " from queue.\n";
                } else {
                    std::cout << "  Error: Vehicle #" << id << " not found.\n";
                }
            } else {
                std::cout << "  Invalid choice.\n";
            }
        } else if (choice == 5) {
            engine.loadPdfPreset();
            std::cout << "  [OK] Loaded PDF preset: "
                      << engine.queue.toDisplayString() << "\n";
        } else if (choice == 6) {
            engine.queue.clear();
            engine.nextAutoId = 1;
            std::cout << "  [OK] Queue cleared.\n";
        } else {
            std::cout << "  Invalid option.\n";
        }
    }
}

// ----------------------------------------------------------------------------
// Interactive Gameplay Loop (Levels 1, 2, 3)
// ----------------------------------------------------------------------------
void playGame(TollMasterEngine& masterEngine, int selectedLevel) {
    if (masterEngine.queue.isEmpty()) {
        std::cout << "\n  Queue is currently empty. Loading PDF preset...\n";
        masterEngine.loadPdfPreset();
    }

    TollMasterEngine game;
    game.resetRoundStateOnly(masterEngine.queue, selectedLevel);
    int bestRounds = game.computeBestPossibleRounds();

    std::cout << "\n==============================================================\n";
    std::cout << "  STARTING TOLL MASTER - LEVEL " << selectedLevel;
    if (selectedLevel == 1) std::cout << " (Basic: Free Selection)";
    if (selectedLevel == 2) std::cout << " (Strategy: Beat/Match Optimal)";
    if (selectedLevel == 3)
        std::cout << " (Advanced: Strict FIFO + Waiting Limit 2 + Undo)";
    std::cout << "\n  Theoretical Best Rounds: " << bestRounds << "\n";
    std::cout << "==============================================================\n";

    while (!game.isWon()) {
        game.printPlazaState();
        std::cout << "  Actions:\n";
        std::cout << "    1. GO! Select vehicle(s) to pass the gate (2u cap)\n";
        std::cout << "    2. UNDO last round (Stack POP)\n";
        std::cout << "    3. Greedy Hint\n";
        std::cout << "    4. Return to Main Menu\n";

        int action = 0;
        if (!readInt("Choose action: ", action)) return;

        if (action == 4) {
            std::cout << "  Returning to Main Menu.\n";
            return;
        } else if (action == 2) {
            MoveResult res = game.undoLastRound();
            std::cout << "  " << res.message << "\n";
            continue;
        } else if (action == 3) {
            std::cout << "  " << game.getGreedyHint() << "\n";
            continue;
        } else if (action != 1) {
            std::cout << "  Invalid action.\n";
            continue;
        }

        // Select 1 or 2 vehicles
        std::vector<Vehicle> qVec = game.queue.toVector();
        std::cout << "\n  Available Queue Vehicles:\n";
        for (size_t i = 0; i < qVec.size(); ++i) {
            std::cout << "    Q" << (i + 1) << " -> " << qVec[i].code() << " ("
                      << qVec[i].typeName() << ", " << qVec[i].unitCost()
                      << "u)\n";
        }
        if (game.waitingCount > 0) {
            std::cout << "  Available Waiting Area Vehicles (Pass 2 -> Exit):\n";
            for (int i = 0; i < game.waitingCount; ++i) {
                std::cout << "    W" << (i + 1) << " -> "
                          << game.waitingArea[i].code()
                          << " (Long Pass 2, 2u)\n";
            }
        }

        int countToPick = 0;
        if (!readInt("How many vehicles for this round (1 or 2)? ", countToPick))
            return;
        if (countToPick != 1 && countToPick != 2) {
            std::cout << "  Invalid count. Pick 1 or 2.\n";
            continue;
        }

        std::vector<VehiclePick> picks;
        bool inputOk = true;
        for (int p = 0; p < countToPick; ++p) {
            int zoneChoice = 1;
            if (game.waitingCount > 0) {
                if (!readInt("Pick #" + std::to_string(p + 1) +
                                 " zone (1 = Queue, 2 = Waiting Area): ",
                             zoneChoice))
                    return;
            }
            if (zoneChoice != 1 && zoneChoice != 2) {
                std::cout << "  Invalid zone.\n";
                inputOk = false;
                break;
            }
            int pos = 0;
            if (!readInt("Pick #" + std::to_string(p + 1) +
                             " position (1-based): ",
                         pos))
                return;
            picks.push_back(
                {zoneChoice == 1 ? SourceZone::QUEUE : SourceZone::WAITING,
                 pos - 1});
        }

        if (!inputOk) continue;

        MoveResult res = game.processRound(picks);
        std::cout << "  " << (res.ok ? "[GO!] " : "[REJECTED] ") << res.message
                  << "\n";
    }

    // Win Screen
    game.printPlazaState();
    int diff = game.roundNumber - bestRounds;
    int score = std::max(100, 1000 - diff * 150);
    std::cout << "\n**************************************************************\n";
    std::cout << "  CONGRATULATIONS! ALL VEHICLES EXITED THE TOLL PLAZA!        \n";
    std::cout << "  Level Completed     : Level " << game.level << "\n";
    std::cout << "  Rounds Used         : " << game.roundNumber << "\n";
    std::cout << "  Best Possible Rounds: " << bestRounds << "\n";
    std::cout << "  Efficiency Score    : " << score << " / 1000";
    if (diff == 0) std::cout << " (PERFECT GREEDY OPTIMAL!)";
    std::cout << "\n**************************************************************\n";
}

// ----------------------------------------------------------------------------
// Greedy Auto-Solver Demo (Compares Free Selection vs Strict FIFO)
// ----------------------------------------------------------------------------
void runGreedySimulator(const TollMasterEngine& masterEngine) {
    TollMasterEngine demo;
    if (masterEngine.queue.isEmpty()) {
        demo.loadPdfPreset();
        std::cout << "\nQueue was empty; running simulation on PDF Preset...\n";
    } else {
        demo.resetRoundStateOnly(masterEngine.queue, 1);
    }

    VehicleQueue originalQ = demo.queue;
    std::cout << "\n=== GREEDY AUTO-SOLVER COMPARISON ===\n";
    std::cout << "Initial Queue: " << originalQ.toDisplayString() << "\n";

    // 1) Free Selection Greedy (Level 2)
    {
        TollMasterEngine sim;
        sim.resetRoundStateOnly(originalQ, 2);
        std::cout << "\n--- Mode A: Free Selection Greedy (Optimal = "
                  << sim.computeBestPossibleRounds() << " rounds) ---\n";
        while (!sim.isWon()) {
            std::vector<Vehicle> items = sim.queue.toVector();
            std::vector<int> smallIdx;
            for (size_t i = 0; i < items.size(); ++i) {
                if (items[i].type == VehicleType::SMALL)
                    smallIdx.push_back(static_cast<int>(i));
            }
            MoveResult res;
            if (smallIdx.size() >= 2) {
                res = sim.processRound({{SourceZone::QUEUE, smallIdx[0]},
                                        {SourceZone::QUEUE, smallIdx[1]}});
            } else if (smallIdx.size() == 1) {
                res = sim.processRound({{SourceZone::QUEUE, smallIdx[0]}});
            } else if (sim.waitingCount > 0) {
                res = sim.processRound({{SourceZone::WAITING, 0}});
            } else {
                res = sim.processRound({{SourceZone::QUEUE, 0}});
            }
            std::cout << "  " << res.message << "\n";
        }
        std::cout << "  => Free Selection finished in " << sim.roundNumber
                  << " rounds.\n";
    }

    // 2) Strict FIFO Greedy (Level 3, waiting limit = 2)
    {
        TollMasterEngine sim;
        sim.resetRoundStateOnly(originalQ, 3);
        std::cout << "\n--- Mode B: Strict FIFO Greedy (Wait Limit = 2, Optimal = "
                  << sim.computeBestPossibleRounds() << " rounds) ---\n";
        while (!sim.isWon()) {
            MoveResult res;
            if (sim.queue.isEmpty()) {
                res = sim.processRound({{SourceZone::WAITING, 0}});
            } else {
                Vehicle front;
                sim.queue.peekFront(front);
                if (front.type == VehicleType::SMALL) {
                    Vehicle second;
                    if (sim.queue.peekSecond(second) &&
                        second.type == VehicleType::SMALL) {
                        res = sim.processRound(
                            {{SourceZone::QUEUE, 0}, {SourceZone::QUEUE, 1}});
                    } else {
                        res = sim.processRound({{SourceZone::QUEUE, 0}});
                    }
                } else {
                    if (sim.waitingCount < sim.waitingLimit) {
                        res = sim.processRound({{SourceZone::QUEUE, 0}});
                    } else {
                        res = sim.processRound({{SourceZone::WAITING, 0}});
                    }
                }
            }
            std::cout << "  " << res.message << "\n";
        }
        std::cout << "  => Strict FIFO finished in " << sim.roundNumber
                  << " rounds.\n";
    }
}

// ----------------------------------------------------------------------------
// Automated Test Suite
// ----------------------------------------------------------------------------
bool runAutomatedTests() {
    int passed = 0;
    int total = 0;

    auto check = [&](bool cond, const std::string& name) {
        ++total;
        if (cond) {
            ++passed;
            std::cout << "  [PASS] " << name << "\n";
        } else {
            std::cout << "  [FAIL] " << name << "\n";
        }
    };

    std::cout << "\n=== RUNNING AUTOMATED TEST SUITE ===\n";

    // Test 1: Queue FIFO & CRUD
    {
        VehicleQueue q;
        Vehicle out;
        check(!q.dequeue(out), "Queue underflow returns false on empty queue");
        q.enqueue(Vehicle(10, VehicleType::SMALL));
        q.enqueue(Vehicle(20, VehicleType::LONG));
        q.enqueue(Vehicle(30, VehicleType::SMALL));
        check(q.size() == 3, "Queue enqueue updates size to 3");
        check(q.updateById(20, VehicleType::SMALL),
              "Queue CRUD Update changes L#20 to Small");
        Vehicle v;
        q.getAt(1, v);
        check(v.type == VehicleType::SMALL && v.remainingPasses == 1,
              "Updated vehicle has Small type & 1 pass");
        check(q.removeById(20, out) && out.id == 20 && q.size() == 2,
              "Queue CRUD Delete removes middle element ID #20");
        q.dequeue(out);
        check(out.id == 10, "Queue FIFO dequeue returns first element (#10)");
        q.dequeue(out);
        check(out.id == 30 && q.isEmpty(),
              "Queue FIFO dequeue returns last element (#30) and empties queue");
    }

    // Test 2: Stack LIFO & Undo Restoration
    {
        TollMasterEngine eng;
        eng.loadPdfPreset();
        eng.level = 1;
        // Round 1: pass S#1 (index 0)
        MoveResult r1 = eng.processRound({{SourceZone::QUEUE, 0}});
        check(r1.ok && eng.roundNumber == 1 && eng.exitedCount == 1,
              "Round 1 clears S#1 to exited array");
        // Round 2: pass L#2 (now index 0) -> waiting area
        MoveResult r2 = eng.processRound({{SourceZone::QUEUE, 0}});
        check(r2.ok && eng.roundNumber == 2 && eng.waitingCount == 1 &&
                  eng.undoStack.size() == 2,
              "Round 2 moves L#2 to waiting area & pushes to Undo Stack");
        // Undo Round 2
        MoveResult u1 = eng.undoLastRound();
        check(u1.ok && eng.roundNumber == 1 && eng.waitingCount == 0 &&
                  eng.queue.size() == 5,
              "Stack POP Undo restores Round 1 state accurately");
        // Undo Round 1
        MoveResult u2 = eng.undoLastRound();
        check(u2.ok && eng.roundNumber == 0 && eng.exitedCount == 0 &&
                  eng.queue.size() == 6,
              "Stack POP Undo restores initial Round 0 state");
        MoveResult u3 = eng.undoLastRound();
        check(!u3.ok, "Stack underflow Undo on empty stack fails safely");
    }

    // Test 3: Gate Capacity Validation (reject invalid combinations)
    {
        TollMasterEngine eng;
        eng.loadPdfPreset();  // S#1, L#2, S#3, L#4, S#5, S#6
        eng.level = 1;
        MoveResult badMix =
            eng.processRound({{SourceZone::QUEUE, 0}, {SourceZone::QUEUE, 1}});
        check(!badMix.ok, "Gate rejects 1 Small + 1 Long (3 units > 2)");

        MoveResult badTwoLong =
            eng.processRound({{SourceZone::QUEUE, 1}, {SourceZone::QUEUE, 3}});
        check(!badTwoLong.ok, "Gate rejects 2 Long vehicles (4 units > 2)");

        MoveResult okTwoSmall =
            eng.processRound({{SourceZone::QUEUE, 0}, {SourceZone::QUEUE, 2}});
        check(okTwoSmall.ok && eng.exitedCount == 2,
              "Gate accepts 2 Small vehicles (2 units) in Level 1");
    }

    // Test 4: PDF Verified Example - Free Selection = 6 rounds, Strict FIFO = 7
    {
        TollMasterEngine eng;
        eng.loadPdfPreset();  // S#1, L#2, S#3, L#4, S#5, S#6 (S=4, L=2)
        eng.level = 2;
        check(eng.computeBestPossibleRounds() == 6,
              "PDF example Free Selection minimum is 6 rounds");

        // Execute exact 6-round optimal free selection
        eng.processRound({{SourceZone::QUEUE, 0}, {SourceZone::QUEUE, 2}});  // S#1+S#3
        eng.processRound({{SourceZone::QUEUE, 2}, {SourceZone::QUEUE, 3}});  // S#5+S#6
        eng.processRound({{SourceZone::QUEUE, 0}});  // L#2 pass 1
        eng.processRound({{SourceZone::QUEUE, 0}});  // L#4 pass 1
        eng.processRound({{SourceZone::WAITING, 0}});  // L#2 pass 2
        eng.processRound({{SourceZone::WAITING, 0}});  // L#4 pass 2
        check(eng.isWon() && eng.roundNumber == 6,
              "PDF example finishes in 6 rounds with Free Selection");

        // Strict FIFO check
        TollMasterEngine fifo;
        fifo.loadPdfPreset();
        fifo.resetRoundStateOnly(fifo.queue, 3);
        check(fifo.computeBestPossibleRounds() == 7,
              "PDF example Strict FIFO minimum is 7 rounds");

        // Try invalid non-adjacent pairing in Level 3 (#1 and #3)
        MoveResult badFifoPair =
            fifo.processRound({{SourceZone::QUEUE, 0}, {SourceZone::QUEUE, 2}});
        check(!badFifoPair.ok,
              "Level 3 Strict FIFO rejects pairing non-adjacent Small cars");

        // Execute 7-round Strict FIFO
        fifo.processRound({{SourceZone::QUEUE, 0}});  // R1: S#1
        fifo.processRound({{SourceZone::QUEUE, 0}});  // R2: L#2 (P1)
        fifo.processRound({{SourceZone::QUEUE, 0}});  // R3: S#3
        fifo.processRound({{SourceZone::QUEUE, 0}});  // R4: L#4 (P1)
        // Now waiting area has 2 (limit reached!): if another L were queued it would block
        fifo.processRound({{SourceZone::QUEUE, 0}, {SourceZone::QUEUE, 1}});  // R5: S#5+S#6
        fifo.processRound({{SourceZone::WAITING, 0}});  // R6: L#2 (P2)
        fifo.processRound({{SourceZone::WAITING, 0}});  // R7: L#4 (P2)
        check(fifo.isWon() && fifo.roundNumber == 7,
              "PDF example finishes in 7 rounds under Level 3 Strict FIFO");
    }

    // Test 5: Level 3 Waiting Area Limit Enforcement
    {
        TollMasterEngine eng;
        eng.queue.enqueue(Vehicle(1, VehicleType::LONG));
        eng.queue.enqueue(Vehicle(2, VehicleType::LONG));
        eng.queue.enqueue(Vehicle(3, VehicleType::LONG));
        eng.resetRoundStateOnly(eng.queue, 3);
        eng.processRound({{SourceZone::QUEUE, 0}});  // L#1 -> Wait
        eng.processRound({{SourceZone::QUEUE, 0}});  // L#2 -> Wait (limit 2)
        MoveResult blocked = eng.processRound({{SourceZone::QUEUE, 0}});
        check(!blocked.ok,
              "Level 3 blocks 3rd Long Pass 1 when Waiting Area is full (2/2)");
        MoveResult clearWait = eng.processRound({{SourceZone::WAITING, 0}});
        check(clearWait.ok && eng.waitingCount == 1,
              "Completing Pass 2 frees a Waiting Area slot");
        MoveResult unblocked = eng.processRound({{SourceZone::QUEUE, 0}});
        check(unblocked.ok && eng.waitingCount == 2,
              "3rd Long can now enter Waiting Area after slot freed");
    }

    std::cout << "  Result: " << passed << "/" << total << " tests passed.\n";
    return passed == total;
}

// ----------------------------------------------------------------------------
// Built-in HTTP Server (--serve [port]) using Winsock2
// ----------------------------------------------------------------------------
#ifdef _WIN32
std::string jsonEscape(const std::string& s) {
    std::ostringstream oss;
    for (unsigned char c : s) {
        switch (c) {
            case '"': oss << "\\\""; break;
            case '\\': oss << "\\\\"; break;
            case '\b': oss << "\\b"; break;
            case '\f': oss << "\\f"; break;
            case '\n': oss << "\\n"; break;
            case '\r': oss << "\\r"; break;
            case '\t': oss << "\\t"; break;
            default:
                if (c < 0x20) {
                    oss << "\\u" << std::hex << std::setw(4)
                        << std::setfill('0') << static_cast<int>(c) << std::dec;
                } else {
                    oss << static_cast<char>(c);
                }
        }
    }
    return oss.str();
}

std::string serializeVehicleJson(const Vehicle& v) {
    std::ostringstream oss;
    oss << "{\"id\":" << v.id
        << ",\"type\":" << (v.type == VehicleType::SMALL ? 1 : 2)
        << ",\"typeName\":\"" << v.typeName() << "\""
        << ",\"code\":\"" << jsonEscape(v.code()) << "\""
        << ",\"units\":" << v.unitCost()
        << ",\"passes\":" << v.remainingPasses << "}";
    return oss.str();
}

std::string serializeStateJson(const TollMasterEngine& eng) {
    std::vector<Vehicle> qVec = eng.queue.toVector();
    int smallCount = 0, longCount = 0;
    for (const auto& v : qVec) {
        if (v.type == VehicleType::SMALL) ++smallCount;
        else ++longCount;
    }
    int bestRounds = eng.computeBestPossibleRounds();
    int freeOpt = TollMasterEngine::computeFreeSelectionMinRounds(eng.queue, eng.waitingCount);
    int fifoOpt = TollMasterEngine::computeStrictFifoMinRounds(
        eng.queue, eng.waitingCount, eng.waitingArea, LEVEL3_WAITING_LIMIT);
    int diff = eng.roundNumber - bestRounds;
    int score = std::max(100, 1000 - diff * 150);

    std::ostringstream oss;
    oss << "{";
    oss << "\"level\":" << eng.level << ",";
    oss << "\"round\":" << eng.roundNumber << ",";
    oss << "\"waitingLimit\":" << eng.waitingLimit << ",";
    oss << "\"bestRounds\":" << bestRounds << ",";
    oss << "\"freeOptimal\":" << freeOpt << ",";
    oss << "\"fifoOptimal\":" << fifoOpt << ",";
    oss << "\"smallCount\":" << smallCount << ",";
    oss << "\"longCount\":" << longCount << ",";
    oss << "\"won\":" << (eng.isWon() ? "true" : "false") << ",";
    oss << "\"score\":" << score << ",";

    oss << "\"queue\":[";
    for (size_t i = 0; i < qVec.size(); ++i) {
        if (i > 0) oss << ",";
        oss << serializeVehicleJson(qVec[i]);
    }
    oss << "],";

    oss << "\"waiting\":[";
    for (int i = 0; i < eng.waitingCount; ++i) {
        if (i > 0) oss << ",";
        oss << serializeVehicleJson(eng.waitingArea[i]);
    }
    oss << "],";

    oss << "\"exited\":[";
    for (int i = 0; i < eng.exitedCount; ++i) {
        if (i > 0) oss << ",";
        oss << serializeVehicleJson(eng.exited[i]);
    }
    oss << "],";

    std::vector<GameSnapshot> snaps = eng.undoStack.toVector();
    oss << "\"undoStack\":[";
    for (size_t i = 0; i < snaps.size(); ++i) {
        if (i > 0) oss << ",";
        oss << "{\"round\":" << snaps[i].roundNumber
            << ",\"move\":\"" << jsonEscape(snaps[i].moveDescription) << "\"}";
    }
    oss << "]";
    oss << "}";
    return oss.str();
}

int extractJsonInt(const std::string& json, const std::string& key, int fallback = 0) {
    std::string pattern = "\"" + key + "\"";
    size_t pos = json.find(pattern);
    if (pos == std::string::npos) return fallback;
    pos = json.find(':', pos + pattern.size());
    if (pos == std::string::npos) return fallback;
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
    bool neg = false;
    if (pos < json.size() && json[pos] == '-') {
        neg = true;
        ++pos;
    }
    if (pos >= json.size() || json[pos] < '0' || json[pos] > '9') return fallback;
    int val = 0;
    while (pos < json.size() && json[pos] >= '0' && json[pos] <= '9') {
        val = val * 10 + (json[pos] - '0');
        ++pos;
    }
    return neg ? -val : val;
}

std::string extractJsonString(const std::string& json, const std::string& key) {
    std::string pattern = "\"" + key + "\"";
    size_t pos = json.find(pattern);
    if (pos == std::string::npos) return "";
    pos = json.find(':', pos + pattern.size());
    if (pos == std::string::npos) return "";
    size_t q1 = json.find('"', pos + 1);
    if (q1 == std::string::npos) return "";
    size_t q2 = json.find('"', q1 + 1);
    if (q2 == std::string::npos) return "";
    return json.substr(q1 + 1, q2 - q1 - 1);
}

std::vector<VehiclePick> extractPicksJson(const std::string& json) {
    std::vector<VehiclePick> picks;
    size_t pos = json.find("\"picks\"");
    if (pos == std::string::npos) return picks;
    size_t arrStart = json.find('[', pos);
    size_t arrEnd = json.find(']', arrStart);
    if (arrStart == std::string::npos || arrEnd == std::string::npos) return picks;

    size_t cur = arrStart;
    while (cur < arrEnd) {
        size_t objStart = json.find('{', cur);
        if (objStart == std::string::npos || objStart > arrEnd) break;
        size_t objEnd = json.find('}', objStart);
        if (objEnd == std::string::npos || objEnd > arrEnd) break;
        std::string obj = json.substr(objStart, objEnd - objStart + 1);
        int z = extractJsonInt(obj, "zone", 1);
        int idx = extractJsonInt(obj, "index", -1);
        picks.push_back({z == 2 ? SourceZone::WAITING : SourceZone::QUEUE, idx});
        cur = objEnd + 1;
    }
    return picks;
}

std::string readFileContent(const std::string& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return "";
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return ss.str();
}

void sendHttpResponse(SOCKET clientSock, int status, const std::string& statusText,
                      const std::string& contentType, const std::string& body) {
    std::ostringstream hdr;
    hdr << "HTTP/1.1 " << status << " " << statusText << "\r\n"
        << "Content-Type: " << contentType << "; charset=utf-8\r\n"
        << "Content-Length: " << body.size() << "\r\n"
        << "Cache-Control: no-store\r\n"
        << "Connection: close\r\n\r\n";
    std::string full = hdr.str() + body;
    size_t sent = 0;
    while (sent < full.size()) {
        int n = send(clientSock, full.data() + sent,
                     static_cast<int>(full.size() - sent), 0);
        if (n <= 0) break;
        sent += static_cast<size_t>(n);
    }
}

int runHttpServer(int port) {
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        std::cerr << "WSAStartup failed.\n";
        return 1;
    }

    SOCKET listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenSock == INVALID_SOCKET) {
        std::cerr << "Failed to create socket.\n";
        WSACleanup();
        return 1;
    }

    int opt = 1;
    setsockopt(listenSock, SOL_SOCKET, SO_REUSEADDR,
               reinterpret_cast<const char*>(&opt), sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(static_cast<u_short>(port));

    if (bind(listenSock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) ==
        SOCKET_ERROR) {
        std::cerr << "Failed to bind port " << port << ".\n";
        closesocket(listenSock);
        WSACleanup();
        return 1;
    }

    if (listen(listenSock, SOMAXCONN) == SOCKET_ERROR) {
        std::cerr << "Listen failed.\n";
        closesocket(listenSock);
        WSACleanup();
        return 1;
    }

    TollMasterEngine webEngine;
    webEngine.loadPdfPreset();
    VehicleQueue baselineQueue = webEngine.queue;

    std::cout << "Toll Master web server running at http://localhost:" << port
              << "\n"
              << std::flush;

    while (true) {
        SOCKET client = accept(listenSock, nullptr, nullptr);
        if (client == INVALID_SOCKET) continue;

        std::string req;
        char buf[4096];
        size_t headerEnd = std::string::npos;
        while ((headerEnd = req.find("\r\n\r\n")) == std::string::npos) {
            int n = recv(client, buf, sizeof(buf), 0);
            if (n <= 0) break;
            req.append(buf, n);
            if (req.size() > 1048576) break;
        }

        if (headerEnd != std::string::npos) {
            std::string headers = req.substr(0, headerEnd);
            std::string body = req.substr(headerEnd + 4);

            size_t contentLen = 0;
            std::string lowerHdr = headers;
            std::transform(lowerHdr.begin(), lowerHdr.end(), lowerHdr.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            size_t clPos = lowerHdr.find("content-length:");
            if (clPos != std::string::npos) {
                contentLen = static_cast<size_t>(std::max(
                    0, std::atoi(lowerHdr.c_str() + clPos + 15)));
            }
            while (body.size() < contentLen) {
                int n = recv(client, buf, sizeof(buf), 0);
                if (n <= 0) break;
                body.append(buf, n);
            }
            if (body.size() > contentLen) body.resize(contentLen);

            std::istringstream firstLine(headers);
            std::string method, path;
            firstLine >> method >> path;

            if (method == "GET" && (path == "/" || path == "/index.html")) {
                std::string html = readFileContent("web/index.html");
                if (html.empty()) html = readFileContent("../web/index.html");
                if (html.empty()) {
                    sendHttpResponse(client, 404, "Not Found", "text/plain",
                                     "web/index.html not found.");
                } else {
                    sendHttpResponse(client, 200, "OK", "text/html", html);
                }
            } else if (method == "GET" && path == "/api/state") {
                sendHttpResponse(client, 200, "OK", "application/json",
                                 serializeStateJson(webEngine));
            } else if (method == "POST" && path == "/api/game/level") {
                int lvl = extractJsonInt(body, "level", 1);
                if (lvl < 1 || lvl > 3) lvl = 1;
                webEngine.resetRoundStateOnly(baselineQueue, lvl);
                std::string resp = "{\"ok\":true,\"message\":\"Switched to Level " +
                                   std::to_string(lvl) + "\",\"state\":" +
                                   serializeStateJson(webEngine) + "}";
                sendHttpResponse(client, 200, "OK", "application/json", resp);
            } else if (method == "POST" && path == "/api/game/reset") {
                webEngine.resetRoundStateOnly(baselineQueue, webEngine.level);
                std::string resp = "{\"ok\":true,\"message\":\"Round reset for Level " +
                                   std::to_string(webEngine.level) + "\",\"state\":" +
                                   serializeStateJson(webEngine) + "}";
                sendHttpResponse(client, 200, "OK", "application/json", resp);
            } else if (method == "POST" && path == "/api/game/go") {
                auto picks = extractPicksJson(body);
                MoveResult res = webEngine.processRound(picks);
                std::string resp = std::string("{\"ok\":") + (res.ok ? "true" : "false") +
                                   ",\"message\":\"" + jsonEscape(res.message) +
                                   "\",\"state\":" + serializeStateJson(webEngine) + "}";
                sendHttpResponse(client, 200, "OK", "application/json", resp);
            } else if (method == "POST" && path == "/api/game/undo") {
                MoveResult res = webEngine.undoLastRound();
                std::string resp = std::string("{\"ok\":") + (res.ok ? "true" : "false") +
                                   ",\"message\":\"" + jsonEscape(res.message) +
                                   "\",\"state\":" + serializeStateJson(webEngine) + "}";
                sendHttpResponse(client, 200, "OK", "application/json", resp);
            } else if (method == "GET" && path == "/api/game/hint") {
                std::string resp = "{\"hint\":\"" +
                                   jsonEscape(webEngine.getGreedyHint()) + "\"}";
                sendHttpResponse(client, 200, "OK", "application/json", resp);
            } else if (method == "POST" && path == "/api/crud/create") {
                int typeVal = extractJsonInt(body, "type", 1);
                int idVal = extractJsonInt(body, "id", 0);
                VehicleType vt = (typeVal == 2) ? VehicleType::LONG : VehicleType::SMALL;
                bool ok = true;
                std::string msg;
                int idToUse = (idVal > 0) ? idVal : webEngine.nextAutoId++;
                if (idVal > 0 && webEngine.queue.findIndexById(idToUse) >= 0) {
                    ok = false;
                    msg = "Vehicle ID #" + std::to_string(idToUse) + " already exists.";
                } else {
                    if (idVal >= webEngine.nextAutoId) webEngine.nextAutoId = idVal + 1;
                    Vehicle v(idToUse, vt);
                    webEngine.queue.enqueue(v);
                    baselineQueue = webEngine.queue;
                    msg = "Enqueued " + v.code() + " (" + v.typeName() + ") at REAR.";
                }
                std::string resp = std::string("{\"ok\":") + (ok ? "true" : "false") +
                                   ",\"message\":\"" + jsonEscape(msg) +
                                   "\",\"state\":" + serializeStateJson(webEngine) + "}";
                sendHttpResponse(client, 200, "OK", "application/json", resp);
            } else if (method == "POST" && path == "/api/crud/update") {
                int id = extractJsonInt(body, "id", 0);
                int typeVal = extractJsonInt(body, "type", 1);
                VehicleType vt = (typeVal == 2) ? VehicleType::LONG : VehicleType::SMALL;
                bool ok = webEngine.queue.updateById(id, vt);
                std::string msg;
                if (ok) {
                    baselineQueue = webEngine.queue;
                    msg = "Updated Vehicle #" + std::to_string(id) + " to " +
                          (vt == VehicleType::SMALL ? "Small" : "Long") + ".";
                } else {
                    msg = "Vehicle #" + std::to_string(id) + " not found in queue.";
                }
                std::string resp = std::string("{\"ok\":") + (ok ? "true" : "false") +
                                   ",\"message\":\"" + jsonEscape(msg) +
                                   "\",\"state\":" + serializeStateJson(webEngine) + "}";
                sendHttpResponse(client, 200, "OK", "application/json", resp);
            } else if (method == "POST" && path == "/api/crud/delete") {
                std::string mode = extractJsonString(body, "mode");
                int id = extractJsonInt(body, "id", 0);
                Vehicle removed;
                bool ok = false;
                std::string msg;
                if (mode == "front") {
                    ok = webEngine.queue.dequeue(removed);
                    msg = ok ? ("Dequeued front vehicle " + removed.code() + ".")
                             : "Queue is already empty.";
                } else {
                    ok = webEngine.queue.removeById(id, removed);
                    msg = ok ? ("Deleted " + removed.code() + " from queue.")
                             : ("Vehicle #" + std::to_string(id) + " not found.");
                }
                if (ok) baselineQueue = webEngine.queue;
                std::string resp = std::string("{\"ok\":") + (ok ? "true" : "false") +
                                   ",\"message\":\"" + jsonEscape(msg) +
                                   "\",\"state\":" + serializeStateJson(webEngine) + "}";
                sendHttpResponse(client, 200, "OK", "application/json", resp);
            } else if (method == "POST" && path == "/api/crud/preset") {
                int savedLvl = webEngine.level;
                webEngine.loadPdfPreset();
                webEngine.level = savedLvl;
                webEngine.waitingLimit =
                    (savedLvl == 3) ? LEVEL3_WAITING_LIMIT : MAX_CAPACITY;
                baselineQueue = webEngine.queue;
                std::string resp = "{\"ok\":true,\"message\":\"Loaded PDF Preset (S#1, L#2, S#3, L#4, S#5, S#6).\",\"state\":" +
                                   serializeStateJson(webEngine) + "}";
                sendHttpResponse(client, 200, "OK", "application/json", resp);
            } else if (method == "GET" && path == "/api/greedy/demo") {
                std::ostringstream cap;
                std::streambuf* oldBuf = std::cout.rdbuf(cap.rdbuf());
                runGreedySimulator(webEngine);
                std::cout.rdbuf(oldBuf);
                sendHttpResponse(client, 200, "OK", "application/json",
                                 "{\"log\":\"" + jsonEscape(cap.str()) + "\"}");
            } else if (method == "GET" && path == "/api/tests") {
                std::ostringstream cap;
                std::streambuf* oldBuf = std::cout.rdbuf(cap.rdbuf());
                bool ok = runAutomatedTests();
                std::cout.rdbuf(oldBuf);
                std::string resp = std::string("{\"ok\":") + (ok ? "true" : "false") +
                                   ",\"output\":\"" + jsonEscape(cap.str()) + "\"}";
                sendHttpResponse(client, 200, "OK", "application/json", resp);
            } else {
                sendHttpResponse(client, 404, "Not Found", "application/json",
                                 "{\"error\":\"Not found\"}");
            }
        }
        closesocket(client);
    }

    closesocket(listenSock);
    WSACleanup();
    return 0;
}
#endif

// ----------------------------------------------------------------------------
// Main Menu
// ----------------------------------------------------------------------------
int main(int argc, char* argv[]) {
    if (argc > 1 && std::string(argv[1]) == "--test") {
        bool ok = runAutomatedTests();
        return ok ? 0 : 1;
    }
#ifdef _WIN32
    if (argc > 1 && std::string(argv[1]) == "--serve") {
        int port = 8080;
        if (argc > 2) {
            int p = std::atoi(argv[2]);
            if (p > 0 && p < 65536) port = p;
        }
        return runHttpServer(port);
    }
#endif

    TollMasterEngine engine;
    engine.loadPdfPreset();

    printBanner();

    while (true) {
        std::cout << "\n=== MAIN MENU ===\n";
        std::cout << "Loaded Queue (" << engine.queue.size()
                  << " vehicles): " << engine.queue.toDisplayString() << "\n";
        std::cout << "1. Manage Vehicle Queue (CRUD: Create, Read, Update, Delete)\n";
        std::cout << "2. Play Level 1 (Basic: Free Selection + Undo Stack)\n";
        std::cout << "3. Play Level 2 (Strategy: Optimal Rounds Target)\n";
        std::cout << "4. Play Level 3 (Advanced: Strict FIFO + Waiting Limit + Undo)\n";
        std::cout << "5. Greedy Auto-Solver Demo (Free vs Strict FIFO)\n";
        std::cout << "6. Run Automated Test Suite\n";
        std::cout << "0. Exit\n";

        int choice = -1;
        if (!readInt("Enter choice: ", choice)) break;

        switch (choice) {
            case 1:
                runCrudMenu(engine);
                break;
            case 2:
                playGame(engine, 1);
                break;
            case 3:
                playGame(engine, 2);
                break;
            case 4:
                playGame(engine, 3);
                break;
            case 5:
                runGreedySimulator(engine);
                break;
            case 6:
                runAutomatedTests();
                break;
            case 0:
                std::cout << "Goodbye! Thanks for playing Toll Master.\n";
                return 0;
            default:
                std::cout << "Invalid choice. Please select 0-6.\n";
                break;
        }
    }
    return 0;
}
