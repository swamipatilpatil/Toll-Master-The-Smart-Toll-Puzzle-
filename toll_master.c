#include <ctype.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

/* ============================================================================
 * Game 7: Toll Master (The Smart Toll Puzzle) - Pure C11 Implementation
 * Data Structures:
 *   - Linked-List Queue (FIFO) for waiting vehicles at the toll plaza
 *   - Linked-List Stack (LIFO) for Undo history snapshots
 *   - Fixed-Capacity Arrays for Waiting Area (Pass 1 Long vehicles) & Exited
 *   - Greedy Strategy Engine for optimal minimum-round computation & hints
 * ============================================================================ */

#define GATE_CAPACITY 2
#define MAX_CAPACITY 128
#define LEVEL3_WAITING_LIMIT 2
#define MAX_MSG_LEN 256

typedef enum {
    VEHICLE_SMALL = 1,
    VEHICLE_LONG = 2
} VehicleType;

typedef struct {
    int id;
    VehicleType type;
    int remainingPasses;
} Vehicle;

static Vehicle make_vehicle(int id, VehicleType type) {
    Vehicle v;
    v.id = id;
    v.type = type;
    v.remainingPasses = (type == VEHICLE_SMALL) ? 1 : 2;
    return v;
}

static int vehicle_unit_cost(const Vehicle *v) {
    return (v->type == VEHICLE_SMALL) ? 1 : 2;
}

static const char *vehicle_type_name(const Vehicle *v) {
    return (v->type == VEHICLE_SMALL) ? "Small" : "Long";
}

static void vehicle_code(const Vehicle *v, char *buf, size_t bufSize) {
    snprintf(buf, bufSize, "%s#%d",
             (v->type == VEHICLE_SMALL) ? "S" : "L", v->id);
}

/* ----------------------------------------------------------------------------
 * Dynamic String Builder (for safe formatting & JSON construction in C)
 * ---------------------------------------------------------------------------- */
typedef struct {
    char *data;
    size_t len;
    size_t cap;
} StrBuf;

static void sb_init(StrBuf *sb) {
    sb->cap = 256;
    sb->len = 0;
    sb->data = (char *)malloc(sb->cap);
    if (sb->data) {
        sb->data[0] = '\0';
    }
}

static void sb_free(StrBuf *sb) {
    free(sb->data);
    sb->data = NULL;
    sb->len = 0;
    sb->cap = 0;
}

static void sb_reserve(StrBuf *sb, size_t extra) {
    if (!sb->data) sb_init(sb);
    if (sb->len + extra + 1 <= sb->cap) return;
    size_t newCap = sb->cap;
    while (newCap < sb->len + extra + 1) {
        newCap *= 2;
    }
    char *grown = (char *)realloc(sb->data, newCap);
    if (grown) {
        sb->data = grown;
        sb->cap = newCap;
    }
}

static void sb_append_n(StrBuf *sb, const char *str, size_t n) {
    sb_reserve(sb, n);
    if (sb->data && sb->len + n + 1 <= sb->cap) {
        memcpy(sb->data + sb->len, str, n);
        sb->len += n;
        sb->data[sb->len] = '\0';
    }
}

static void sb_append(StrBuf *sb, const char *str) {
    if (str) sb_append_n(sb, str, strlen(str));
}

static void sb_appendf(StrBuf *sb, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    va_list copy;
    va_copy(copy, args);
    int needed = vsnprintf(NULL, 0, fmt, copy);
    va_end(copy);

    if (needed > 0) {
        sb_reserve(sb, (size_t)needed);
        if (sb->data && sb->len + (size_t)needed + 1 <= sb->cap) {
            vsnprintf(sb->data + sb->len, (size_t)needed + 1, fmt, args);
            sb->len += (size_t)needed;
        }
    }
    va_end(args);
}

/* ----------------------------------------------------------------------------
 * Linked-List Implementation of FIFO Queue
 * ---------------------------------------------------------------------------- */
typedef struct QNode {
    Vehicle data;
    struct QNode *next;
} QNode;

typedef struct {
    QNode *frontPtr;
    QNode *rearPtr;
    int count;
} VehicleQueue;

static void queue_init(VehicleQueue *q) {
    q->frontPtr = NULL;
    q->rearPtr = NULL;
    q->count = 0;
}

static void queue_clear(VehicleQueue *q) {
    QNode *curr = q->frontPtr;
    while (curr != NULL) {
        QNode *tmp = curr;
        curr = curr->next;
        free(tmp);
    }
    q->frontPtr = NULL;
    q->rearPtr = NULL;
    q->count = 0;
}

static bool queue_is_empty(const VehicleQueue *q) {
    return q->count == 0;
}

static int queue_size(const VehicleQueue *q) {
    return q->count;
}

static void queue_enqueue(VehicleQueue *q, Vehicle v) {
    QNode *node = (QNode *)malloc(sizeof(QNode));
    if (!node) return;
    node->data = v;
    node->next = NULL;
    if (q->rearPtr == NULL) {
        q->frontPtr = q->rearPtr = node;
    } else {
        q->rearPtr->next = node;
        q->rearPtr = node;
    }
    q->count++;
}

static void queue_copy(VehicleQueue *dest, const VehicleQueue *src) {
    if (dest == src) return;
    queue_clear(dest);
    QNode *curr = src->frontPtr;
    while (curr != NULL) {
        queue_enqueue(dest, curr->data);
        curr = curr->next;
    }
}

static bool queue_dequeue(VehicleQueue *q, Vehicle *out) {
    if (queue_is_empty(q)) return false;
    QNode *tmp = q->frontPtr;
    if (out) *out = tmp->data;
    q->frontPtr = q->frontPtr->next;
    if (q->frontPtr == NULL) {
        q->rearPtr = NULL;
    }
    free(tmp);
    q->count--;
    return true;
}

static bool queue_peek_front(const VehicleQueue *q, Vehicle *out) {
    if (queue_is_empty(q)) return false;
    *out = q->frontPtr->data;
    return true;
}

static bool queue_peek_second(const VehicleQueue *q, Vehicle *out) {
    if (q->count < 2 || q->frontPtr == NULL || q->frontPtr->next == NULL) {
        return false;
    }
    *out = q->frontPtr->next->data;
    return true;
}

static bool queue_get_at(const VehicleQueue *q, int index, Vehicle *out) {
    if (index < 0 || index >= q->count) return false;
    QNode *curr = q->frontPtr;
    for (int i = 0; i < index; ++i) {
        curr = curr->next;
    }
    *out = curr->data;
    return true;
}

static int queue_find_index_by_id(const VehicleQueue *q, int id) {
    QNode *curr = q->frontPtr;
    int idx = 0;
    while (curr != NULL) {
        if (curr->data.id == id) return idx;
        curr = curr->next;
        idx++;
    }
    return -1;
}

static bool queue_update_by_id(VehicleQueue *q, int id, VehicleType newType) {
    QNode *curr = q->frontPtr;
    while (curr != NULL) {
        if (curr->data.id == id) {
            curr->data.type = newType;
            curr->data.remainingPasses = (newType == VEHICLE_SMALL) ? 1 : 2;
            return true;
        }
        curr = curr->next;
    }
    return false;
}

static bool queue_remove_at(VehicleQueue *q, int index, Vehicle *removed) {
    if (index < 0 || index >= q->count) return false;
    if (index == 0) {
        return queue_dequeue(q, removed);
    }
    QNode *prev = q->frontPtr;
    for (int i = 0; i < index - 1; ++i) {
        prev = prev->next;
    }
    QNode *target = prev->next;
    if (removed) *removed = target->data;
    prev->next = target->next;
    if (target == q->rearPtr) {
        q->rearPtr = prev;
    }
    free(target);
    q->count--;
    return true;
}

static bool queue_remove_by_id(VehicleQueue *q, int id, Vehicle *removed) {
    int idx = queue_find_index_by_id(q, id);
    if (idx < 0) return false;
    return queue_remove_at(q, idx, removed);
}

static int queue_to_array(const VehicleQueue *q, Vehicle *arr, int maxLen) {
    int i = 0;
    QNode *curr = q->frontPtr;
    while (curr != NULL && i < maxLen) {
        arr[i++] = curr->data;
        curr = curr->next;
    }
    return i;
}

static void queue_format_display(const VehicleQueue *q, StrBuf *sb) {
    if (queue_is_empty(q)) {
        sb_append(sb, "[EMPTY]");
        return;
    }
    sb_append(sb, "[FRONT] ");
    QNode *curr = q->frontPtr;
    while (curr != NULL) {
        char code[24];
        vehicle_code(&curr->data, code, sizeof(code));
        sb_appendf(sb, "%s(p=%d)", code, curr->data.remainingPasses);
        if (curr->next != NULL) sb_append(sb, " -> ");
        curr = curr->next;
    }
    sb_append(sb, " [REAR]");
}

/* ----------------------------------------------------------------------------
 * Snapshot & Linked-List Implementation of LIFO Undo Stack
 * ---------------------------------------------------------------------------- */
typedef struct {
    VehicleQueue queueState;
    Vehicle waitingArea[MAX_CAPACITY];
    int waitingCount;
    Vehicle exited[MAX_CAPACITY];
    int exitedCount;
    int roundNumber;
    char moveDescription[128];
} GameSnapshot;

typedef struct SNode {
    GameSnapshot data;
    struct SNode *next;
} SNode;

typedef struct {
    SNode *topPtr;
    int count;
} UndoStack;

static void stack_init(UndoStack *st) {
    st->topPtr = NULL;
    st->count = 0;
}

static void stack_clear(UndoStack *st) {
    SNode *curr = st->topPtr;
    while (curr != NULL) {
        SNode *tmp = curr;
        curr = curr->next;
        queue_clear(&tmp->data.queueState);
        free(tmp);
    }
    st->topPtr = NULL;
    st->count = 0;
}

static bool stack_is_empty(const UndoStack *st) {
    return st->count == 0;
}

static int stack_size(const UndoStack *st) {
    return st->count;
}

static void stack_push(UndoStack *st, const GameSnapshot *snap) {
    SNode *node = (SNode *)malloc(sizeof(SNode));
    if (!node) return;
    queue_init(&node->data.queueState);
    queue_copy(&node->data.queueState, &snap->queueState);
    node->data.waitingCount = snap->waitingCount;
    for (int i = 0; i < snap->waitingCount; ++i) {
        node->data.waitingArea[i] = snap->waitingArea[i];
    }
    node->data.exitedCount = snap->exitedCount;
    for (int i = 0; i < snap->exitedCount; ++i) {
        node->data.exited[i] = snap->exited[i];
    }
    node->data.roundNumber = snap->roundNumber;
    snprintf(node->data.moveDescription, sizeof(node->data.moveDescription),
             "%s", snap->moveDescription);

    node->next = st->topPtr;
    st->topPtr = node;
    st->count++;
}

static bool stack_pop(UndoStack *st, GameSnapshot *out) {
    if (stack_is_empty(st)) return false;
    SNode *tmp = st->topPtr;
    st->topPtr = tmp->next;
    st->count--;

    queue_init(&out->queueState);
    queue_copy(&out->queueState, &tmp->data.queueState);
    out->waitingCount = tmp->data.waitingCount;
    for (int i = 0; i < tmp->data.waitingCount; ++i) {
        out->waitingArea[i] = tmp->data.waitingArea[i];
    }
    out->exitedCount = tmp->data.exitedCount;
    for (int i = 0; i < tmp->data.exitedCount; ++i) {
        out->exited[i] = tmp->data.exited[i];
    }
    out->roundNumber = tmp->data.roundNumber;
    snprintf(out->moveDescription, sizeof(out->moveDescription),
             "%s", tmp->data.moveDescription);

    queue_clear(&tmp->data.queueState);
    free(tmp);
    return true;
}

static void stack_format_display(const UndoStack *st, StrBuf *sb) {
    if (stack_is_empty(st)) {
        sb_append(sb, "[EMPTY]");
        return;
    }
    sb_append(sb, "[TOP] ");
    SNode *curr = st->topPtr;
    while (curr != NULL) {
        sb_appendf(sb, "R%d(%s)", curr->data.roundNumber + 1,
                   curr->data.moveDescription);
        if (curr->next != NULL) sb_append(sb, " -> ");
        curr = curr->next;
    }
}

/* ----------------------------------------------------------------------------
 * Toll Master Game Engine
 * ---------------------------------------------------------------------------- */
typedef enum {
    ZONE_QUEUE = 1,
    ZONE_WAITING = 2
} SourceZone;

typedef struct {
    SourceZone zone;
    int index; /* 0-based index */
} VehiclePick;

typedef struct {
    bool ok;
    char message[MAX_MSG_LEN];
} MoveResult;

typedef struct {
    VehicleQueue queue;
    Vehicle waitingArea[MAX_CAPACITY];
    int waitingCount;
    Vehicle exited[MAX_CAPACITY];
    int exitedCount;
    UndoStack undoStack;
    int roundNumber;
    int level; /* 1: Basic, 2: Strategy, 3: Strict FIFO + Waiting Limit */
    int waitingLimit;
    int nextAutoId;
} TollMasterEngine;

static void engine_init(TollMasterEngine *eng) {
    queue_init(&eng->queue);
    eng->waitingCount = 0;
    eng->exitedCount = 0;
    stack_init(&eng->undoStack);
    eng->roundNumber = 0;
    eng->level = 1;
    eng->waitingLimit = MAX_CAPACITY;
    eng->nextAutoId = 1;
}

static void engine_destroy(TollMasterEngine *eng) {
    queue_clear(&eng->queue);
    stack_clear(&eng->undoStack);
}

static void engine_reset_round_state(TollMasterEngine *eng,
                                     const VehicleQueue *initialQueue,
                                     int selectedLevel) {
    queue_copy(&eng->queue, initialQueue);
    eng->waitingCount = 0;
    eng->exitedCount = 0;
    stack_clear(&eng->undoStack);
    eng->roundNumber = 0;
    eng->level = selectedLevel;
    eng->waitingLimit =
        (selectedLevel == 3) ? LEVEL3_WAITING_LIMIT : MAX_CAPACITY;
}

static void engine_load_pdf_preset(TollMasterEngine *eng) {
    queue_clear(&eng->queue);
    eng->waitingCount = 0;
    eng->exitedCount = 0;
    stack_clear(&eng->undoStack);
    eng->roundNumber = 0;
    /* PDF Page 8 verified example: S#1, L#2, S#3, L#4, S#5, S#6 */
    queue_enqueue(&eng->queue, make_vehicle(1, VEHICLE_SMALL));
    queue_enqueue(&eng->queue, make_vehicle(2, VEHICLE_LONG));
    queue_enqueue(&eng->queue, make_vehicle(3, VEHICLE_SMALL));
    queue_enqueue(&eng->queue, make_vehicle(4, VEHICLE_LONG));
    queue_enqueue(&eng->queue, make_vehicle(5, VEHICLE_SMALL));
    queue_enqueue(&eng->queue, make_vehicle(6, VEHICLE_SMALL));
    eng->nextAutoId = 7;
}

static bool engine_is_won(const TollMasterEngine *eng) {
    return queue_is_empty(&eng->queue) && eng->waitingCount == 0 &&
           eng->exitedCount > 0;
}

static void engine_capture_snapshot(const TollMasterEngine *eng,
                                    const char *desc,
                                    GameSnapshot *out) {
    queue_init(&out->queueState);
    queue_copy(&out->queueState, &eng->queue);
    out->waitingCount = eng->waitingCount;
    for (int i = 0; i < eng->waitingCount; ++i) {
        out->waitingArea[i] = eng->waitingArea[i];
    }
    out->exitedCount = eng->exitedCount;
    for (int i = 0; i < eng->exitedCount; ++i) {
        out->exited[i] = eng->exited[i];
    }
    out->roundNumber = eng->roundNumber;
    snprintf(out->moveDescription, sizeof(out->moveDescription), "%s", desc);
}

static void engine_restore_snapshot(TollMasterEngine *eng,
                                    const GameSnapshot *snap) {
    queue_copy(&eng->queue, &snap->queueState);
    eng->waitingCount = snap->waitingCount;
    for (int i = 0; i < snap->waitingCount; ++i) {
        eng->waitingArea[i] = snap->waitingArea[i];
    }
    eng->exitedCount = snap->exitedCount;
    for (int i = 0; i < snap->exitedCount; ++i) {
        eng->exited[i] = snap->exited[i];
    }
    eng->roundNumber = snap->roundNumber;
}

/* Theoretical minimum for Free Selection: ceil(S / 2) + 2 * L */
static int compute_free_selection_min_rounds(const VehicleQueue *q,
                                             int waitCount) {
    int smallCount = 0;
    int longPass1Count = 0;
    QNode *curr = q->frontPtr;
    while (curr != NULL) {
        if (curr->data.type == VEHICLE_SMALL) {
            smallCount++;
        } else {
            longPass1Count++;
        }
        curr = curr->next;
    }
    int smallRounds = (smallCount + 1) / 2;
    int longRounds = longPass1Count * 2 + waitCount;
    return smallRounds + longRounds;
}

/* Greedy simulation for Strict FIFO (with waiting limit) */
static int compute_strict_fifo_min_rounds(const VehicleQueue *initialQ,
                                          int initialWaitCount,
                                          const Vehicle *initialWaitArr,
                                          int waitLimit) {
    (void)initialWaitArr;
    VehicleQueue simQ;
    queue_init(&simQ);
    queue_copy(&simQ, initialQ);

    int simWaitCount = initialWaitCount;
    int rounds = 0;
    while (!queue_is_empty(&simQ) || simWaitCount > 0) {
        if (queue_is_empty(&simQ)) {
            simWaitCount--;
            rounds++;
            continue;
        }
        Vehicle front;
        queue_peek_front(&simQ, &front);
        if (front.type == VEHICLE_SMALL) {
            Vehicle second;
            if (queue_peek_second(&simQ, &second) &&
                second.type == VEHICLE_SMALL) {
                queue_dequeue(&simQ, &front);
                queue_dequeue(&simQ, &second);
            } else {
                queue_dequeue(&simQ, &front);
            }
            rounds++;
        } else {
            if (simWaitCount < waitLimit) {
                queue_dequeue(&simQ, &front);
                simWaitCount++;
                rounds++;
            } else {
                simWaitCount--;
                rounds++;
            }
        }
    }
    queue_clear(&simQ);
    return rounds;
}

static int engine_best_possible_rounds(const TollMasterEngine *eng) {
    if (eng->level == 3) {
        return compute_strict_fifo_min_rounds(&eng->queue, eng->waitingCount,
                                              eng->waitingArea,
                                              eng->waitingLimit);
    }
    return compute_free_selection_min_rounds(&eng->queue, eng->waitingCount);
}

static MoveResult engine_process_round(TollMasterEngine *eng,
                                       const VehiclePick *picks,
                                       int pickCount) {
    MoveResult res;
    res.ok = false;

    if (pickCount <= 0) {
        snprintf(res.message, sizeof(res.message),
                 "Invalid round: select at least 1 vehicle.");
        return res;
    }
    if (pickCount > 2) {
        snprintf(res.message, sizeof(res.message),
                 "Invalid round: gate can take at most 2 small vehicles.");
        return res;
    }
    if (pickCount == 2 && picks[0].zone == picks[1].zone &&
        picks[0].index == picks[1].index) {
        snprintf(res.message, sizeof(res.message),
                 "Invalid round: cannot select the same vehicle twice.");
        return res;
    }

    Vehicle chosen[2];
    for (int i = 0; i < pickCount; ++i) {
        if (picks[i].zone == ZONE_QUEUE) {
            if (!queue_get_at(&eng->queue, picks[i].index, &chosen[i])) {
                snprintf(res.message, sizeof(res.message),
                         "Invalid queue selection index.");
                return res;
            }
        } else {
            if (picks[i].index < 0 || picks[i].index >= eng->waitingCount) {
                snprintf(res.message, sizeof(res.message),
                         "Invalid waiting-area selection index.");
                return res;
            }
            chosen[i] = eng->waitingArea[picks[i].index];
        }
    }

    int totalUnits = 0;
    for (int i = 0; i < pickCount; ++i) {
        totalUnits += vehicle_unit_cost(&chosen[i]);
    }
    if (totalUnits > GATE_CAPACITY) {
        if (pickCount == 2 &&
            (chosen[0].type == VEHICLE_LONG || chosen[1].type == VEHICLE_LONG)) {
            snprintf(res.message, sizeof(res.message),
                     "Invalid round: Gate capacity is 2 units. Cannot mix Long "
                     "(2u) with another vehicle or pass 2 Longs.");
            return res;
        }
        snprintf(res.message, sizeof(res.message),
                 "Invalid round: Gate capacity exceeded (max 2 units).");
        return res;
    }

    if (eng->level == 3) {
        if (pickCount == 1) {
            if (picks[0].zone == ZONE_QUEUE && picks[0].index != 0) {
                snprintf(res.message, sizeof(res.message),
                         "Level 3 Strict FIFO: you can only pick the FRONT "
                         "vehicle from the queue (or a vehicle in Waiting "
                         "Area).");
                return res;
            }
        } else {
            if (picks[0].zone != ZONE_QUEUE || picks[1].zone != ZONE_QUEUE) {
                snprintf(res.message, sizeof(res.message),
                         "Level 3 Strict FIFO: waiting area only holds Long "
                         "vehicles.");
                return res;
            }
            int minIdx = (picks[0].index < picks[1].index) ? picks[0].index
                                                           : picks[1].index;
            int maxIdx = (picks[0].index > picks[1].index) ? picks[0].index
                                                           : picks[1].index;
            if (minIdx != 0 || maxIdx != 1) {
                snprintf(res.message, sizeof(res.message),
                         "Level 3 Strict FIFO: two Small vehicles can pass "
                         "together only if they are the first two adjacent "
                         "vehicles at the front of the queue.");
                return res;
            }
        }

        if (pickCount == 1 && picks[0].zone == ZONE_QUEUE &&
            chosen[0].type == VEHICLE_LONG &&
            eng->waitingCount >= eng->waitingLimit) {
            snprintf(res.message, sizeof(res.message),
                     "Level 3 Waiting Limit reached (%d vehicles max)! "
                     "Complete Pass 2 for a vehicle in the Waiting Area first.",
                     eng->waitingLimit);
            return res;
        }
    }

    /* Build move description & push snapshot to Undo Stack BEFORE mutating */
    char desc[128] = "";
    size_t descPos = 0;
    for (int i = 0; i < pickCount; ++i) {
        char code[24];
        vehicle_code(&chosen[i], code, sizeof(code));
        if (i > 0) {
            descPos += (size_t)snprintf(desc + descPos, sizeof(desc) - descPos,
                                        " + ");
        }
        if (chosen[i].type == VEHICLE_LONG) {
            descPos += (size_t)snprintf(
                desc + descPos, sizeof(desc) - descPos, "%s%s", code,
                (picks[i].zone == ZONE_QUEUE) ? "(P1)" : "(P2)");
        } else {
            descPos += (size_t)snprintf(desc + descPos, sizeof(desc) - descPos,
                                        "%s", code);
        }
    }

    GameSnapshot snap;
    engine_capture_snapshot(eng, desc, &snap);
    stack_push(&eng->undoStack, &snap);
    queue_clear(&snap.queueState);

    /* Remove picks in descending index order per zone */
    int qIndices[2];
    int qCount = 0;
    int wIndices[2];
    int wCount = 0;
    for (int i = 0; i < pickCount; ++i) {
        if (picks[i].zone == ZONE_QUEUE) {
            qIndices[qCount++] = picks[i].index;
        } else {
            wIndices[wCount++] = picks[i].index;
        }
    }
    if (qCount == 2 && qIndices[0] < qIndices[1]) {
        int tmp = qIndices[0];
        qIndices[0] = qIndices[1];
        qIndices[1] = tmp;
    }
    if (wCount == 2 && wIndices[0] < wIndices[1]) {
        int tmp = wIndices[0];
        wIndices[0] = wIndices[1];
        wIndices[1] = tmp;
    }

    StrBuf out;
    sb_init(&out);
    sb_appendf(&out, "Round %d cleared: ", eng->roundNumber + 1);
    bool firstOut = true;

    for (int i = 0; i < qCount; ++i) {
        Vehicle removed;
        queue_remove_at(&eng->queue, qIndices[i], &removed);
        char code[24];
        vehicle_code(&removed, code, sizeof(code));
        if (!firstOut) sb_append(&out, ", ");
        if (removed.type == VEHICLE_SMALL) {
            removed.remainingPasses = 0;
            if (eng->exitedCount < MAX_CAPACITY) {
                eng->exited[eng->exitedCount++] = removed;
            }
            sb_appendf(&out, "%s exited", code);
        } else {
            removed.remainingPasses = 1;
            if (eng->waitingCount < MAX_CAPACITY) {
                eng->waitingArea[eng->waitingCount++] = removed;
            }
            sb_appendf(&out, "%s completed Pass 1 -> moved to Waiting Area",
                       code);
        }
        firstOut = false;
    }

    for (int i = 0; i < wCount; ++i) {
        int idx = wIndices[i];
        Vehicle v = eng->waitingArea[idx];
        for (int j = idx; j < eng->waitingCount - 1; ++j) {
            eng->waitingArea[j] = eng->waitingArea[j + 1];
        }
        eng->waitingCount--;
        v.remainingPasses = 0;
        if (eng->exitedCount < MAX_CAPACITY) {
            eng->exited[eng->exitedCount++] = v;
        }
        char code[24];
        vehicle_code(&v, code, sizeof(code));
        if (!firstOut) sb_append(&out, ", ");
        sb_appendf(&out, "%s completed Pass 2 -> EXITED", code);
        firstOut = false;
    }

    eng->roundNumber++;
    res.ok = true;
    snprintf(res.message, sizeof(res.message), "%s", out.data);
    sb_free(&out);
    return res;
}

static MoveResult engine_undo_last_round(TollMasterEngine *eng) {
    MoveResult res;
    GameSnapshot prev;
    if (!stack_pop(&eng->undoStack, &prev)) {
        res.ok = false;
        snprintf(res.message, sizeof(res.message),
                 "Undo Stack is empty! Nothing to undo.");
        return res;
    }
    engine_restore_snapshot(eng, &prev);
    res.ok = true;
    snprintf(res.message, sizeof(res.message),
             "Undid move (%s). Restored to Round %d.",
             prev.moveDescription, eng->roundNumber);
    queue_clear(&prev.queueState);
    return res;
}

static void engine_get_greedy_hint(const TollMasterEngine *eng,
                                   char *buf,
                                   size_t bufSize) {
    if (queue_is_empty(&eng->queue) && eng->waitingCount == 0) {
        snprintf(buf, bufSize, "All vehicles have already exited!");
        return;
    }

    char c1[24], c2[24];
    if (eng->level == 3) {
        if (queue_is_empty(&eng->queue)) {
            vehicle_code(&eng->waitingArea[0], c1, sizeof(c1));
            snprintf(buf, bufSize,
                     "Greedy Hint: Pass %s from Waiting Area (Pass 2 -> Exit).",
                     c1);
            return;
        }
        Vehicle front;
        queue_peek_front(&eng->queue, &front);
        vehicle_code(&front, c1, sizeof(c1));
        if (front.type == VEHICLE_SMALL) {
            Vehicle second;
            if (queue_peek_second(&eng->queue, &second) &&
                second.type == VEHICLE_SMALL) {
                vehicle_code(&second, c2, sizeof(c2));
                snprintf(buf, bufSize,
                         "Greedy Hint: Pair adjacent front Small cars: %s + %s "
                         "(2 units).",
                         c1, c2);
            } else {
                snprintf(buf, bufSize,
                         "Greedy Hint: Pass front Small car %s (1 unit; next "
                         "is Long or end).",
                         c1);
            }
            return;
        }
        if (eng->waitingCount >= eng->waitingLimit) {
            vehicle_code(&eng->waitingArea[0], c1, sizeof(c1));
            snprintf(buf, bufSize,
                     "Greedy Hint: Waiting Area full! Pass %s from Waiting "
                     "Area (Pass 2).",
                     c1);
            return;
        }
        snprintf(buf, bufSize,
                 "Greedy Hint: Pass front Long vehicle %s (Pass 1 -> Waiting "
                 "Area).",
                 c1);
        return;
    }

    Vehicle items[MAX_CAPACITY];
    int n = queue_to_array(&eng->queue, items, MAX_CAPACITY);
    int smallIdx[MAX_CAPACITY];
    int sCount = 0;
    for (int i = 0; i < n; ++i) {
        if (items[i].type == VEHICLE_SMALL) {
            smallIdx[sCount++] = i;
        }
    }
    if (sCount >= 2) {
        vehicle_code(&items[smallIdx[0]], c1, sizeof(c1));
        vehicle_code(&items[smallIdx[1]], c2, sizeof(c2));
        snprintf(buf, bufSize,
                 "Greedy Hint: Pair two Small vehicles: %s + %s (2 units).",
                 c1, c2);
    } else if (sCount == 1) {
        vehicle_code(&items[smallIdx[0]], c1, sizeof(c1));
        snprintf(buf, bufSize,
                 "Greedy Hint: Pass remaining Small vehicle %s (1 unit).", c1);
    } else if (eng->waitingCount > 0) {
        vehicle_code(&eng->waitingArea[0], c1, sizeof(c1));
        snprintf(buf, bufSize,
                 "Greedy Hint: Finish Pass 2 for %s from Waiting Area (2 "
                 "units).",
                 c1);
    } else {
        vehicle_code(&items[0], c1, sizeof(c1));
        snprintf(buf, bufSize,
                 "Greedy Hint: Start Pass 1 for %s from Queue (2 units).", c1);
    }
}

static void print_plaza_state(const TollMasterEngine *eng) {
    StrBuf qBuf, sBuf;
    sb_init(&qBuf);
    sb_init(&sBuf);
    queue_format_display(&eng->queue, &qBuf);
    stack_format_display(&eng->undoStack, &sBuf);

    printf("\n+--------------------------------------------------------------+\n");
    printf("| TOLL PLAZA STATUS   Round: %2d | Level %d | Gate Cap: 2 units  |\n",
           eng->roundNumber, eng->level);
    printf("+--------------------------------------------------------------+\n");
    printf("  QUEUE (FIFO) : %s\n", qBuf.data);

    printf("  WAITING AREA : ");
    if (eng->waitingCount == 0) {
        printf("[EMPTY]");
    } else {
        for (int i = 0; i < eng->waitingCount; ++i) {
            char code[24];
            vehicle_code(&eng->waitingArea[i], code, sizeof(code));
            printf("[%d] %s(passes left: 1)", i + 1, code);
            if (i + 1 < eng->waitingCount) printf(" | ");
        }
    }
    if (eng->level == 3) {
        printf("  (Limit: %d/%d)", eng->waitingCount, eng->waitingLimit);
    }
    printf("\n");

    printf("  EXITED (%d)   : ", eng->exitedCount);
    if (eng->exitedCount == 0) {
        printf("[NONE]");
    } else {
        for (int i = 0; i < eng->exitedCount; ++i) {
            char code[24];
            vehicle_code(&eng->exited[i], code, sizeof(code));
            printf("%s", code);
            if (i + 1 < eng->exitedCount) printf(", ");
        }
    }
    printf("\n");
    printf("  UNDO STACK   : %s\n", sBuf.data);
    printf("+--------------------------------------------------------------+\n");

    sb_free(&qBuf);
    sb_free(&sBuf);
}

/* ----------------------------------------------------------------------------
 * Input Helpers
 * ---------------------------------------------------------------------------- */
static bool read_int(const char *prompt, int *out) {
    while (1) {
        printf("%s", prompt);
        fflush(stdout);
        int rc = scanf("%d", out);
        if (rc == 1) return true;
        if (rc == EOF) return false;
        int ch;
        while ((ch = getchar()) != '\n' && ch != EOF) {
        }
        printf("  Invalid number. Please try again.\n");
    }
}

static void print_banner(void) {
    printf("\n==============================================================\n");
    printf("         TOLL MASTER: THE SMART TOLL PUZZLE (Game 7)          \n");
    printf("   Data Structures: Linked-List Queue + Linked-List Undo Stack\n");
    printf("                    + Fixed Arrays + Greedy Optimizer         \n");
    printf("==============================================================\n");
}

/* ----------------------------------------------------------------------------
 * CRUD Menu for Vehicle Queue Management
 * ---------------------------------------------------------------------------- */
static void run_crud_menu(TollMasterEngine *engine) {
    while (1) {
        StrBuf qBuf;
        sb_init(&qBuf);
        queue_format_display(&engine->queue, &qBuf);
        printf("\n--- VEHICLE QUEUE MANAGEMENT (CRUD) ---\n");
        printf("Current Queue (%d vehicles): %s\n", queue_size(&engine->queue),
               qBuf.data);
        sb_free(&qBuf);

        printf("1. [CREATE] Enqueue a new vehicle (Small or Long)\n");
        printf("2. [READ]   View queue details & optimal round estimate\n");
        printf("3. [UPDATE] Update a vehicle's type by ID\n");
        printf("4. [DELETE] Remove a vehicle by ID (or Dequeue Front)\n");
        printf("5. [PRESET] Load PDF example (S#1, L#2, S#3, L#4, S#5, S#6)\n");
        printf("6. [CLEAR]  Empty the entire queue\n");
        printf("0. Back to Main Menu\n");

        int choice = -1;
        if (!read_int("Select option: ", &choice)) return;

        if (choice == 0) {
            return;
        } else if (choice == 1) {
            if (queue_size(&engine->queue) >= MAX_CAPACITY) {
                printf("  Error: Queue reached max capacity (%d).\n",
                       MAX_CAPACITY);
                continue;
            }
            int typeChoice = 0;
            if (!read_int("Vehicle type (1 = Small [1u, 1 pass], 2 = Long [2u, 2 passes]): ",
                          &typeChoice))
                return;
            if (typeChoice != 1 && typeChoice != 2) {
                printf("  Error: Invalid vehicle type.\n");
                continue;
            }
            char idPrompt[96];
            snprintf(idPrompt, sizeof(idPrompt),
                     "Enter positive Vehicle ID (or 0 for auto ID #%d): ",
                     engine->nextAutoId);
            int customId = 0;
            if (!read_int(idPrompt, &customId)) return;

            int idToUse = (customId > 0) ? customId : engine->nextAutoId++;
            if (customId > 0 &&
                queue_find_index_by_id(&engine->queue, idToUse) >= 0) {
                printf("  Error: Vehicle ID #%d already exists in queue.\n",
                       idToUse);
                continue;
            }
            if (customId >= engine->nextAutoId) {
                engine->nextAutoId = customId + 1;
            }
            Vehicle v = make_vehicle(
                idToUse, (typeChoice == 1) ? VEHICLE_SMALL : VEHICLE_LONG);
            queue_enqueue(&engine->queue, v);
            char code[24];
            vehicle_code(&v, code, sizeof(code));
            printf("  [OK] Enqueued %s (%s, %d pass(es)) at REAR.\n", code,
                   vehicle_type_name(&v), v.remainingPasses);
        } else if (choice == 2) {
            Vehicle items[MAX_CAPACITY];
            int n = queue_to_array(&engine->queue, items, MAX_CAPACITY);
            printf("\n  --- QUEUE INSPECTION (FIFO) ---\n");
            if (n == 0) {
                printf("  Queue is empty.\n");
            } else {
                int sCount = 0, lCount = 0;
                for (int i = 0; i < n; ++i) {
                    char code[24];
                    vehicle_code(&items[i], code, sizeof(code));
                    printf("  Pos %d : %-5s | Type: %-5s | Gate Units: %d | Passes Needed: %d\n",
                           i + 1, code, vehicle_type_name(&items[i]),
                           vehicle_unit_cost(&items[i]),
                           items[i].remainingPasses);
                    if (items[i].type == VEHICLE_SMALL) sCount++;
                    else lCount++;
                }
                int freeMin = compute_free_selection_min_rounds(&engine->queue, 0);
                int fifoMin = compute_strict_fifo_min_rounds(
                    &engine->queue, 0, NULL, LEVEL3_WAITING_LIMIT);
                printf("  Summary: S=%d, L=%d | Total Passes: %d\n", sCount,
                       lCount, sCount + 2 * lCount);
                printf("  Greedy Optimal Rounds -> Free Selection: %d | Strict FIFO (limit 2): %d\n",
                       freeMin, fifoMin);
            }
        } else if (choice == 3) {
            if (queue_is_empty(&engine->queue)) {
                printf("  Queue is empty. Nothing to update.\n");
                continue;
            }
            int id = 0;
            if (!read_int("Enter Vehicle ID to update: ", &id)) return;
            if (queue_find_index_by_id(&engine->queue, id) < 0) {
                printf("  Error: Vehicle #%d not found.\n", id);
                continue;
            }
            int newType = 0;
            if (!read_int("New type (1 = Small, 2 = Long): ", &newType)) return;
            if (newType != 1 && newType != 2) {
                printf("  Error: Invalid vehicle type.\n");
                continue;
            }
            VehicleType t = (newType == 1) ? VEHICLE_SMALL : VEHICLE_LONG;
            queue_update_by_id(&engine->queue, id, t);
            printf("  [OK] Updated Vehicle #%d to %s.\n", id,
                   (t == VEHICLE_SMALL) ? "Small (1 pass)" : "Long (2 passes)");
        } else if (choice == 4) {
            if (queue_is_empty(&engine->queue)) {
                printf("  Queue is empty. Nothing to delete.\n");
                continue;
            }
            int mode = 0;
            if (!read_int("1 = Dequeue Front (FIFO), 2 = Delete by Vehicle ID: ",
                          &mode))
                return;
            Vehicle removed;
            if (mode == 1) {
                queue_dequeue(&engine->queue, &removed);
                char code[24];
                vehicle_code(&removed, code, sizeof(code));
                printf("  [OK] Dequeued front vehicle: %s.\n", code);
            } else if (mode == 2) {
                int id = 0;
                if (!read_int("Enter Vehicle ID to delete: ", &id)) return;
                if (queue_remove_by_id(&engine->queue, id, &removed)) {
                    char code[24];
                    vehicle_code(&removed, code, sizeof(code));
                    printf("  [OK] Deleted %s from queue.\n", code);
                } else {
                    printf("  Error: Vehicle #%d not found.\n", id);
                }
            } else {
                printf("  Invalid choice.\n");
            }
        } else if (choice == 5) {
            engine_load_pdf_preset(engine);
            StrBuf qb;
            sb_init(&qb);
            queue_format_display(&engine->queue, &qb);
            printf("  [OK] Loaded PDF preset: %s\n", qb.data);
            sb_free(&qb);
        } else if (choice == 6) {
            queue_clear(&engine->queue);
            engine->nextAutoId = 1;
            printf("  [OK] Queue cleared.\n");
        } else {
            printf("  Invalid option.\n");
        }
    }
}

/* ----------------------------------------------------------------------------
 * Interactive Gameplay Loop (Levels 1, 2, 3)
 * ---------------------------------------------------------------------------- */
static void play_game(TollMasterEngine *masterEngine, int selectedLevel) {
    if (queue_is_empty(&masterEngine->queue)) {
        printf("\n  Queue is currently empty. Loading PDF preset...\n");
        engine_load_pdf_preset(masterEngine);
    }

    TollMasterEngine game;
    engine_init(&game);
    engine_reset_round_state(&game, &masterEngine->queue, selectedLevel);
    int bestRounds = engine_best_possible_rounds(&game);

    printf("\n==============================================================\n");
    printf("  STARTING TOLL MASTER - LEVEL %d", selectedLevel);
    if (selectedLevel == 1) printf(" (Basic: Free Selection)");
    if (selectedLevel == 2) printf(" (Strategy: Beat/Match Optimal)");
    if (selectedLevel == 3)
        printf(" (Advanced: Strict FIFO + Waiting Limit 2 + Undo)");
    printf("\n  Theoretical Best Rounds: %d\n", bestRounds);
    printf("==============================================================\n");

    while (!engine_is_won(&game)) {
        print_plaza_state(&game);
        printf("  Actions:\n");
        printf("    1. GO! Select vehicle(s) to pass the gate (2u cap)\n");
        printf("    2. UNDO last round (Stack POP)\n");
        printf("    3. Greedy Hint\n");
        printf("    4. Return to Main Menu\n");

        int action = 0;
        if (!read_int("Choose action: ", &action)) {
            engine_destroy(&game);
            return;
        }

        if (action == 4) {
            printf("  Returning to Main Menu.\n");
            engine_destroy(&game);
            return;
        } else if (action == 2) {
            MoveResult res = engine_undo_last_round(&game);
            printf("  %s\n", res.message);
            continue;
        } else if (action == 3) {
            char hint[256];
            engine_get_greedy_hint(&game, hint, sizeof(hint));
            printf("  %s\n", hint);
            continue;
        } else if (action != 1) {
            printf("  Invalid action.\n");
            continue;
        }

        Vehicle qArr[MAX_CAPACITY];
        int qLen = queue_to_array(&game.queue, qArr, MAX_CAPACITY);
        printf("\n  Available Queue Vehicles:\n");
        for (int i = 0; i < qLen; ++i) {
            char code[24];
            vehicle_code(&qArr[i], code, sizeof(code));
            printf("    Q%d -> %s (%s, %du)\n", i + 1, code,
                   vehicle_type_name(&qArr[i]), vehicle_unit_cost(&qArr[i]));
        }
        if (game.waitingCount > 0) {
            printf("  Available Waiting Area Vehicles (Pass 2 -> Exit):\n");
            for (int i = 0; i < game.waitingCount; ++i) {
                char code[24];
                vehicle_code(&game.waitingArea[i], code, sizeof(code));
                printf("    W%d -> %s (Long Pass 2, 2u)\n", i + 1, code);
            }
        }

        int countToPick = 0;
        if (!read_int("How many vehicles for this round (1 or 2)? ",
                      &countToPick)) {
            engine_destroy(&game);
            return;
        }
        if (countToPick != 1 && countToPick != 2) {
            printf("  Invalid count. Pick 1 or 2.\n");
            continue;
        }

        VehiclePick picks[2];
        bool inputOk = true;
        for (int p = 0; p < countToPick; ++p) {
            int zoneChoice = 1;
            if (game.waitingCount > 0) {
                char zp[64];
                snprintf(zp, sizeof(zp),
                         "Pick #%d zone (1 = Queue, 2 = Waiting Area): ",
                         p + 1);
                if (!read_int(zp, &zoneChoice)) {
                    engine_destroy(&game);
                    return;
                }
            }
            if (zoneChoice != 1 && zoneChoice != 2) {
                printf("  Invalid zone.\n");
                inputOk = false;
                break;
            }
            char pp[48];
            snprintf(pp, sizeof(pp), "Pick #%d position (1-based): ", p + 1);
            int pos = 0;
            if (!read_int(pp, &pos)) {
                engine_destroy(&game);
                return;
            }
            picks[p].zone = (zoneChoice == 1) ? ZONE_QUEUE : ZONE_WAITING;
            picks[p].index = pos - 1;
        }
        if (!inputOk) continue;

        MoveResult res = engine_process_round(&game, picks, countToPick);
        printf("  %s %s\n", res.ok ? "[GO!]" : "[REJECTED]", res.message);
    }

    print_plaza_state(&game);
    int diff = game.roundNumber - bestRounds;
    int score = 1000 - diff * 150;
    if (score < 100) score = 100;

    printf("\n**************************************************************\n");
    printf("  CONGRATULATIONS! ALL VEHICLES EXITED THE TOLL PLAZA!        \n");
    printf("  Level Completed     : Level %d\n", game.level);
    printf("  Rounds Used         : %d\n", game.roundNumber);
    printf("  Best Possible Rounds: %d\n", bestRounds);
    printf("  Efficiency Score    : %d / 1000", score);
    if (diff == 0) printf(" (PERFECT GREEDY OPTIMAL!)");
    printf("\n**************************************************************\n");

    engine_destroy(&game);
}

/* ----------------------------------------------------------------------------
 * Greedy Auto-Solver Demo (Free Selection vs Strict FIFO)
 * ---------------------------------------------------------------------------- */
static void run_greedy_simulator_buf(const TollMasterEngine *masterEngine,
                                     StrBuf *out) {
    TollMasterEngine demo;
    engine_init(&demo);
    if (queue_is_empty(&masterEngine->queue)) {
        engine_load_pdf_preset(&demo);
        sb_append(out,
                  "\nQueue was empty; running simulation on PDF Preset...\n");
    } else {
        engine_reset_round_state(&demo, &masterEngine->queue, 1);
    }

    VehicleQueue originalQ;
    queue_init(&originalQ);
    queue_copy(&originalQ, &demo.queue);

    StrBuf qDisp;
    sb_init(&qDisp);
    queue_format_display(&originalQ, &qDisp);
    sb_append(out, "\n=== GREEDY AUTO-SOLVER COMPARISON ===\n");
    sb_appendf(out, "Initial Queue: %s\n", qDisp.data);
    sb_free(&qDisp);

    /* Mode A: Free Selection Greedy */
    {
        TollMasterEngine sim;
        engine_init(&sim);
        engine_reset_round_state(&sim, &originalQ, 2);
        sb_appendf(out,
                   "\n--- Mode A: Free Selection Greedy (Optimal = %d rounds) ---\n",
                   engine_best_possible_rounds(&sim));
        while (!engine_is_won(&sim)) {
            Vehicle items[MAX_CAPACITY];
            int n = queue_to_array(&sim.queue, items, MAX_CAPACITY);
            int smallIdx[MAX_CAPACITY];
            int sCount = 0;
            for (int i = 0; i < n; ++i) {
                if (items[i].type == VEHICLE_SMALL) {
                    smallIdx[sCount++] = i;
                }
            }
            MoveResult res;
            VehiclePick picks[2];
            if (sCount >= 2) {
                picks[0].zone = ZONE_QUEUE;
                picks[0].index = smallIdx[0];
                picks[1].zone = ZONE_QUEUE;
                picks[1].index = smallIdx[1];
                res = engine_process_round(&sim, picks, 2);
            } else if (sCount == 1) {
                picks[0].zone = ZONE_QUEUE;
                picks[0].index = smallIdx[0];
                res = engine_process_round(&sim, picks, 1);
            } else if (sim.waitingCount > 0) {
                picks[0].zone = ZONE_WAITING;
                picks[0].index = 0;
                res = engine_process_round(&sim, picks, 1);
            } else {
                picks[0].zone = ZONE_QUEUE;
                picks[0].index = 0;
                res = engine_process_round(&sim, picks, 1);
            }
            sb_appendf(out, "  %s\n", res.message);
        }
        sb_appendf(out, "  => Free Selection finished in %d rounds.\n",
                   sim.roundNumber);
        engine_destroy(&sim);
    }

    /* Mode B: Strict FIFO Greedy */
    {
        TollMasterEngine sim;
        engine_init(&sim);
        engine_reset_round_state(&sim, &originalQ, 3);
        sb_appendf(out,
                   "\n--- Mode B: Strict FIFO Greedy (Wait Limit = 2, Optimal = %d rounds) ---\n",
                   engine_best_possible_rounds(&sim));
        while (!engine_is_won(&sim)) {
            MoveResult res;
            VehiclePick picks[2];
            if (queue_is_empty(&sim.queue)) {
                picks[0].zone = ZONE_WAITING;
                picks[0].index = 0;
                res = engine_process_round(&sim, picks, 1);
            } else {
                Vehicle front;
                queue_peek_front(&sim.queue, &front);
                if (front.type == VEHICLE_SMALL) {
                    Vehicle second;
                    if (queue_peek_second(&sim.queue, &second) &&
                        second.type == VEHICLE_SMALL) {
                        picks[0].zone = ZONE_QUEUE;
                        picks[0].index = 0;
                        picks[1].zone = ZONE_QUEUE;
                        picks[1].index = 1;
                        res = engine_process_round(&sim, picks, 2);
                    } else {
                        picks[0].zone = ZONE_QUEUE;
                        picks[0].index = 0;
                        res = engine_process_round(&sim, picks, 1);
                    }
                } else {
                    if (sim.waitingCount < sim.waitingLimit) {
                        picks[0].zone = ZONE_QUEUE;
                        picks[0].index = 0;
                        res = engine_process_round(&sim, picks, 1);
                    } else {
                        picks[0].zone = ZONE_WAITING;
                        picks[0].index = 0;
                        res = engine_process_round(&sim, picks, 1);
                    }
                }
            }
            sb_appendf(out, "  %s\n", res.message);
        }
        sb_appendf(out, "  => Strict FIFO finished in %d rounds.\n",
                   sim.roundNumber);
        engine_destroy(&sim);
    }

    queue_clear(&originalQ);
    engine_destroy(&demo);
}

/* ----------------------------------------------------------------------------
 * Automated Test Suite (23 Unit & Integration Tests)
 * ---------------------------------------------------------------------------- */
static void test_check(StrBuf *out, int *passed, int *total, bool cond,
                       const char *name) {
    (*total)++;
    if (cond) {
        (*passed)++;
        sb_appendf(out, "  [PASS] %s\n", name);
    } else {
        sb_appendf(out, "  [FAIL] %s\n", name);
    }
}

static bool run_automated_tests_buf(StrBuf *out) {
    int passed = 0;
    int total = 0;

    sb_append(out, "\n=== RUNNING AUTOMATED TEST SUITE ===\n");

    /* Test 1: Queue FIFO & CRUD */
    {
        VehicleQueue q;
        queue_init(&q);
        Vehicle vOut;
        test_check(out, &passed, &total, !queue_dequeue(&q, &vOut),
                   "Queue underflow returns false on empty queue");
        queue_enqueue(&q, make_vehicle(10, VEHICLE_SMALL));
        queue_enqueue(&q, make_vehicle(20, VEHICLE_LONG));
        queue_enqueue(&q, make_vehicle(30, VEHICLE_SMALL));
        test_check(out, &passed, &total, queue_size(&q) == 3,
                   "Queue enqueue updates size to 3");
        test_check(out, &passed, &total,
                   queue_update_by_id(&q, 20, VEHICLE_SMALL),
                   "Queue CRUD Update changes L#20 to Small");
        Vehicle v = {0};
        bool gotUpdated = queue_get_at(&q, 1, &v);
        test_check(out, &passed, &total,
                   gotUpdated && v.type == VEHICLE_SMALL &&
                       v.remainingPasses == 1,
                   "Updated vehicle has Small type & 1 pass");
        test_check(out, &passed, &total,
                   queue_remove_by_id(&q, 20, &vOut) && vOut.id == 20 &&
                       queue_size(&q) == 2,
                   "Queue CRUD Delete removes middle element ID #20");
        queue_dequeue(&q, &vOut);
        test_check(out, &passed, &total, vOut.id == 10,
                   "Queue FIFO dequeue returns first element (#10)");
        queue_dequeue(&q, &vOut);
        test_check(out, &passed, &total, vOut.id == 30 && queue_is_empty(&q),
                   "Queue FIFO dequeue returns last element (#30) and empties queue");
        queue_clear(&q);
    }

    /* Test 2: Stack LIFO & Undo Restoration */
    {
        TollMasterEngine eng;
        engine_init(&eng);
        engine_load_pdf_preset(&eng);
        eng.level = 1;
        VehiclePick p1 = {ZONE_QUEUE, 0};
        MoveResult r1 = engine_process_round(&eng, &p1, 1);
        test_check(out, &passed, &total,
                   r1.ok && eng.roundNumber == 1 && eng.exitedCount == 1,
                   "Round 1 clears S#1 to exited array");
        MoveResult r2 = engine_process_round(&eng, &p1, 1);
        test_check(out, &passed, &total,
                   r2.ok && eng.roundNumber == 2 && eng.waitingCount == 1 &&
                       stack_size(&eng.undoStack) == 2,
                   "Round 2 moves L#2 to waiting area & pushes to Undo Stack");
        MoveResult u1 = engine_undo_last_round(&eng);
        test_check(out, &passed, &total,
                   u1.ok && eng.roundNumber == 1 && eng.waitingCount == 0 &&
                       queue_size(&eng.queue) == 5,
                   "Stack POP Undo restores Round 1 state accurately");
        MoveResult u2 = engine_undo_last_round(&eng);
        test_check(out, &passed, &total,
                   u2.ok && eng.roundNumber == 0 && eng.exitedCount == 0 &&
                       queue_size(&eng.queue) == 6,
                   "Stack POP Undo restores initial Round 0 state");
        MoveResult u3 = engine_undo_last_round(&eng);
        test_check(out, &passed, &total, !u3.ok,
                   "Stack underflow Undo on empty stack fails safely");
        engine_destroy(&eng);
    }

    /* Test 3: Gate Capacity Validation */
    {
        TollMasterEngine eng;
        engine_init(&eng);
        engine_load_pdf_preset(&eng);
        eng.level = 1;
        VehiclePick badMixPicks[2] = {{ZONE_QUEUE, 0}, {ZONE_QUEUE, 1}};
        MoveResult badMix = engine_process_round(&eng, badMixPicks, 2);
        test_check(out, &passed, &total, !badMix.ok,
                   "Gate rejects 1 Small + 1 Long (3 units > 2)");

        VehiclePick badLongPicks[2] = {{ZONE_QUEUE, 1}, {ZONE_QUEUE, 3}};
        MoveResult badTwoLong = engine_process_round(&eng, badLongPicks, 2);
        test_check(out, &passed, &total, !badTwoLong.ok,
                   "Gate rejects 2 Long vehicles (4 units > 2)");

        VehiclePick okSmallPicks[2] = {{ZONE_QUEUE, 0}, {ZONE_QUEUE, 2}};
        MoveResult okTwoSmall = engine_process_round(&eng, okSmallPicks, 2);
        test_check(out, &passed, &total, okTwoSmall.ok && eng.exitedCount == 2,
                   "Gate accepts 2 Small vehicles (2 units) in Level 1");
        engine_destroy(&eng);
    }

    /* Test 4: PDF Verified Example - Free Selection = 6 rounds, Strict FIFO = 7 */
    {
        TollMasterEngine eng;
        engine_init(&eng);
        engine_load_pdf_preset(&eng);
        eng.level = 2;
        test_check(out, &passed, &total, engine_best_possible_rounds(&eng) == 6,
                   "PDF example Free Selection minimum is 6 rounds");

        VehiclePick f1[2] = {{ZONE_QUEUE, 0}, {ZONE_QUEUE, 2}};
        VehiclePick f2[2] = {{ZONE_QUEUE, 2}, {ZONE_QUEUE, 3}};
        VehiclePick fq0 = {ZONE_QUEUE, 0};
        VehiclePick fw0 = {ZONE_WAITING, 0};
        engine_process_round(&eng, f1, 2);
        engine_process_round(&eng, f2, 2);
        engine_process_round(&eng, &fq0, 1);
        engine_process_round(&eng, &fq0, 1);
        engine_process_round(&eng, &fw0, 1);
        engine_process_round(&eng, &fw0, 1);
        test_check(out, &passed, &total,
                   engine_is_won(&eng) && eng.roundNumber == 6,
                   "PDF example finishes in 6 rounds with Free Selection");
        engine_destroy(&eng);

        TollMasterEngine fifo;
        engine_init(&fifo);
        engine_load_pdf_preset(&fifo);
        engine_reset_round_state(&fifo, &fifo.queue, 3);
        test_check(out, &passed, &total,
                   engine_best_possible_rounds(&fifo) == 7,
                   "PDF example Strict FIFO minimum is 7 rounds");

        VehiclePick badFifo[2] = {{ZONE_QUEUE, 0}, {ZONE_QUEUE, 2}};
        MoveResult badFifoRes = engine_process_round(&fifo, badFifo, 2);
        test_check(out, &passed, &total, !badFifoRes.ok,
                   "Level 3 Strict FIFO rejects pairing non-adjacent Small cars");

        VehiclePick pairFront[2] = {{ZONE_QUEUE, 0}, {ZONE_QUEUE, 1}};
        engine_process_round(&fifo, &fq0, 1);       /* R1: S#1 */
        engine_process_round(&fifo, &fq0, 1);       /* R2: L#2 (P1) */
        engine_process_round(&fifo, &fq0, 1);       /* R3: S#3 */
        engine_process_round(&fifo, &fq0, 1);       /* R4: L#4 (P1) */
        engine_process_round(&fifo, pairFront, 2);  /* R5: S#5 + S#6 */
        engine_process_round(&fifo, &fw0, 1);       /* R6: L#2 (P2) */
        engine_process_round(&fifo, &fw0, 1);       /* R7: L#4 (P2) */
        test_check(out, &passed, &total,
                   engine_is_won(&fifo) && fifo.roundNumber == 7,
                   "PDF example finishes in 7 rounds under Level 3 Strict FIFO");
        engine_destroy(&fifo);
    }

    /* Test 5: Level 3 Waiting Area Limit Enforcement */
    {
        TollMasterEngine eng;
        engine_init(&eng);
        queue_enqueue(&eng.queue, make_vehicle(1, VEHICLE_LONG));
        queue_enqueue(&eng.queue, make_vehicle(2, VEHICLE_LONG));
        queue_enqueue(&eng.queue, make_vehicle(3, VEHICLE_LONG));
        engine_reset_round_state(&eng, &eng.queue, 3);

        VehiclePick fq0 = {ZONE_QUEUE, 0};
        VehiclePick fw0 = {ZONE_WAITING, 0};
        engine_process_round(&eng, &fq0, 1);
        engine_process_round(&eng, &fq0, 1);
        MoveResult blocked = engine_process_round(&eng, &fq0, 1);
        test_check(out, &passed, &total, !blocked.ok,
                   "Level 3 blocks 3rd Long Pass 1 when Waiting Area is full (2/2)");
        MoveResult clearWait = engine_process_round(&eng, &fw0, 1);
        test_check(out, &passed, &total,
                   clearWait.ok && eng.waitingCount == 1,
                   "Completing Pass 2 frees a Waiting Area slot");
        MoveResult unblocked = engine_process_round(&eng, &fq0, 1);
        test_check(out, &passed, &total,
                   unblocked.ok && eng.waitingCount == 2,
                   "3rd Long can now enter Waiting Area after slot freed");
        engine_destroy(&eng);
    }

    sb_appendf(out, "  Result: %d/%d tests passed.\n", passed, total);
    return passed == total;
}

static bool run_automated_tests(void) {
    StrBuf sb;
    sb_init(&sb);
    bool ok = run_automated_tests_buf(&sb);
    printf("%s", sb.data);
    sb_free(&sb);
    return ok;
}

/* ----------------------------------------------------------------------------
 * Built-in HTTP Server (--serve [port]) using Winsock2
 * ---------------------------------------------------------------------------- */
#ifdef _WIN32
static void sb_append_json_escaped(StrBuf *sb, const char *s) {
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        switch (*p) {
            case '"': sb_append(sb, "\\\""); break;
            case '\\': sb_append(sb, "\\\\"); break;
            case '\b': sb_append(sb, "\\b"); break;
            case '\f': sb_append(sb, "\\f"); break;
            case '\n': sb_append(sb, "\\n"); break;
            case '\r': sb_append(sb, "\\r"); break;
            case '\t': sb_append(sb, "\\t"); break;
            default:
                if (*p < 0x20) {
                    sb_appendf(sb, "\\u%04x", (unsigned int)*p);
                } else {
                    char ch = (char)*p;
                    sb_append_n(sb, &ch, 1);
                }
        }
    }
}

static void sb_append_vehicle_json(StrBuf *sb, const Vehicle *v) {
    char code[24];
    vehicle_code(v, code, sizeof(code));
    sb_appendf(sb,
               "{\"id\":%d,\"type\":%d,\"typeName\":\"%s\",\"code\":\"",
               v->id, (v->type == VEHICLE_SMALL) ? 1 : 2,
               vehicle_type_name(v));
    sb_append_json_escaped(sb, code);
    sb_appendf(sb, "\",\"units\":%d,\"passes\":%d}", vehicle_unit_cost(v),
               v->remainingPasses);
}

static void sb_append_state_json(StrBuf *sb, const TollMasterEngine *eng) {
    Vehicle qArr[MAX_CAPACITY];
    int qLen = queue_to_array(&eng->queue, qArr, MAX_CAPACITY);
    int smallCount = 0, longCount = 0;
    for (int i = 0; i < qLen; ++i) {
        if (qArr[i].type == VEHICLE_SMALL) smallCount++;
        else longCount++;
    }
    int bestRounds = engine_best_possible_rounds(eng);
    int freeOpt = compute_free_selection_min_rounds(&eng->queue,
                                                    eng->waitingCount);
    int fifoOpt = compute_strict_fifo_min_rounds(&eng->queue, eng->waitingCount,
                                                 eng->waitingArea,
                                                 LEVEL3_WAITING_LIMIT);
    int diff = eng->roundNumber - bestRounds;
    int score = 1000 - diff * 150;
    if (score < 100) score = 100;

    sb_appendf(
        sb,
        "{\"level\":%d,\"round\":%d,\"waitingLimit\":%d,\"bestRounds\":%d,"
        "\"freeOptimal\":%d,\"fifoOptimal\":%d,\"smallCount\":%d,"
        "\"longCount\":%d,\"won\":%s,\"score\":%d,\"queue\":[",
        eng->level, eng->roundNumber, eng->waitingLimit, bestRounds, freeOpt,
        fifoOpt, smallCount, longCount, engine_is_won(eng) ? "true" : "false",
        score);

    for (int i = 0; i < qLen; ++i) {
        if (i > 0) sb_append(sb, ",");
        sb_append_vehicle_json(sb, &qArr[i]);
    }
    sb_append(sb, "],\"waiting\":[");
    for (int i = 0; i < eng->waitingCount; ++i) {
        if (i > 0) sb_append(sb, ",");
        sb_append_vehicle_json(sb, &eng->waitingArea[i]);
    }
    sb_append(sb, "],\"exited\":[");
    for (int i = 0; i < eng->exitedCount; ++i) {
        if (i > 0) sb_append(sb, ",");
        sb_append_vehicle_json(sb, &eng->exited[i]);
    }
    sb_append(sb, "],\"undoStack\":[");
    SNode *curr = eng->undoStack.topPtr;
    int idx = 0;
    while (curr != NULL) {
        if (idx > 0) sb_append(sb, ",");
        sb_appendf(sb, "{\"round\":%d,\"move\":\"", curr->data.roundNumber);
        sb_append_json_escaped(sb, curr->data.moveDescription);
        sb_append(sb, "\"}");
        curr = curr->next;
        idx++;
    }
    sb_append(sb, "]}");
}

static int extract_json_int(const char *json, const char *key, int fallback) {
    char pattern[64];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *pos = strstr(json, pattern);
    if (!pos) return fallback;
    pos = strchr(pos + strlen(pattern), ':');
    if (!pos) return fallback;
    pos++;
    while (*pos == ' ' || *pos == '\t') pos++;
    bool neg = false;
    if (*pos == '-') {
        neg = true;
        pos++;
    }
    if (*pos < '0' || *pos > '9') return fallback;
    int val = 0;
    while (*pos >= '0' && *pos <= '9') {
        val = val * 10 + (*pos - '0');
        pos++;
    }
    return neg ? -val : val;
}

static void extract_json_string(const char *json, const char *key, char *out,
                                size_t outSize) {
    out[0] = '\0';
    char pattern[64];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *pos = strstr(json, pattern);
    if (!pos) return;
    pos = strchr(pos + strlen(pattern), ':');
    if (!pos) return;
    const char *q1 = strchr(pos + 1, '"');
    if (!q1) return;
    const char *q2 = strchr(q1 + 1, '"');
    if (!q2) return;
    size_t len = (size_t)(q2 - (q1 + 1));
    if (len >= outSize) len = outSize - 1;
    memcpy(out, q1 + 1, len);
    out[len] = '\0';
}

static int extract_picks_json(const char *json, VehiclePick *picks, int maxPicks) {
    const char *pos = strstr(json, "\"picks\"");
    if (!pos) return 0;
    const char *arrStart = strchr(pos, '[');
    if (!arrStart) return 0;
    const char *arrEnd = strchr(arrStart, ']');
    if (!arrEnd) return 0;

    int count = 0;
    const char *cur = arrStart;
    while (cur < arrEnd && count < maxPicks) {
        const char *objStart = strchr(cur, '{');
        if (!objStart || objStart > arrEnd) break;
        const char *objEnd = strchr(objStart, '}');
        if (!objEnd || objEnd > arrEnd) break;
        size_t objLen = (size_t)(objEnd - objStart + 1);
        char obj[128];
        if (objLen >= sizeof(obj)) objLen = sizeof(obj) - 1;
        memcpy(obj, objStart, objLen);
        obj[objLen] = '\0';

        int z = extract_json_int(obj, "zone", 1);
        int idx = extract_json_int(obj, "index", -1);
        picks[count].zone = (z == 2) ? ZONE_WAITING : ZONE_QUEUE;
        picks[count].index = idx;
        count++;
        cur = objEnd + 1;
    }
    return count;
}

static bool read_file_content(const char *path, StrBuf *out) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
        sb_append_n(out, buf, n);
    }
    fclose(fp);
    return true;
}

static void send_http_response(SOCKET clientSock, int status,
                               const char *statusText, const char *contentType,
                               const char *body, size_t bodyLen) {
    StrBuf resp;
    sb_init(&resp);
    sb_appendf(&resp,
               "HTTP/1.1 %d %s\r\n"
               "Content-Type: %s; charset=utf-8\r\n"
               "Content-Length: %zu\r\n"
               "Cache-Control: no-store\r\n"
               "Connection: close\r\n\r\n",
               status, statusText, contentType, bodyLen);
    sb_append_n(&resp, body, bodyLen);

    size_t sent = 0;
    while (sent < resp.len) {
        int n = send(clientSock, resp.data + sent,
                     (int)(resp.len - sent), 0);
        if (n <= 0) break;
        sent += (size_t)n;
    }
    sb_free(&resp);
}

static const char *strcasestr_local(const char *haystack, const char *needle) {
    size_t nlen = strlen(needle);
    if (nlen == 0) return haystack;
    for (; *haystack; ++haystack) {
        size_t i = 0;
        while (i < nlen &&
               tolower((unsigned char)haystack[i]) ==
                   tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return haystack;
    }
    return NULL;
}

static int run_http_server(int port) {
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        fprintf(stderr, "WSAStartup failed.\n");
        return 1;
    }

    SOCKET listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenSock == INVALID_SOCKET) {
        fprintf(stderr, "Failed to create socket.\n");
        WSACleanup();
        return 1;
    }

    int opt = 1;
    setsockopt(listenSock, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt,
               sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons((u_short)port);

    if (bind(listenSock, (struct sockaddr *)&addr, sizeof(addr)) ==
        SOCKET_ERROR) {
        fprintf(stderr, "Failed to bind port %d.\n", port);
        closesocket(listenSock);
        WSACleanup();
        return 1;
    }

    if (listen(listenSock, SOMAXCONN) == SOCKET_ERROR) {
        fprintf(stderr, "Listen failed.\n");
        closesocket(listenSock);
        WSACleanup();
        return 1;
    }

    TollMasterEngine webEngine;
    engine_init(&webEngine);
    engine_load_pdf_preset(&webEngine);

    VehicleQueue baselineQueue;
    queue_init(&baselineQueue);
    queue_copy(&baselineQueue, &webEngine.queue);

    printf("Toll Master (C11) web server running at http://localhost:%d\n",
           port);
    fflush(stdout);

    while (1) {
        SOCKET client = accept(listenSock, NULL, NULL);
        if (client == INVALID_SOCKET) continue;

        StrBuf req;
        sb_init(&req);
        char buf[4096];
        const char *hdrEnd = NULL;
        while ((hdrEnd = strstr(req.data, "\r\n\r\n")) == NULL) {
            int n = recv(client, buf, sizeof(buf), 0);
            if (n <= 0) break;
            sb_append_n(&req, buf, (size_t)n);
            if (req.len > 1048576) break;
        }

        if (hdrEnd != NULL) {
            size_t headerLen = (size_t)(hdrEnd - req.data);
            size_t bodyStart = headerLen + 4;

            size_t contentLen = 0;
            char *hdrCopy = (char *)malloc(headerLen + 1);
            if (hdrCopy) {
                memcpy(hdrCopy, req.data, headerLen);
                hdrCopy[headerLen] = '\0';
                const char *cl = strcasestr_local(hdrCopy, "content-length:");
                if (cl) {
                    int parsed = atoi(cl + 15);
                    if (parsed > 0) contentLen = (size_t)parsed;
                }
            }

            while (req.len - bodyStart < contentLen) {
                int n = recv(client, buf, sizeof(buf), 0);
                if (n <= 0) break;
                sb_append_n(&req, buf, (size_t)n);
            }

            char method[16] = "";
            char path[256] = "";
            if (hdrCopy) {
                sscanf(hdrCopy, "%15s %255s", method, path);
            }
            const char *body =
                (req.len >= bodyStart) ? (req.data + bodyStart) : "";

            if (strcmp(method, "GET") == 0 &&
                (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0)) {
                StrBuf html;
                sb_init(&html);
                if (!read_file_content("web/index.html", &html)) {
                    read_file_content("../web/index.html", &html);
                }
                if (html.len == 0) {
                    const char *nf = "web/index.html not found.";
                    send_http_response(client, 404, "Not Found", "text/plain",
                                       nf, strlen(nf));
                } else {
                    send_http_response(client, 200, "OK", "text/html",
                                       html.data, html.len);
                }
                sb_free(&html);
            } else if (strcmp(method, "GET") == 0 &&
                       strcmp(path, "/api/state") == 0) {
                StrBuf js;
                sb_init(&js);
                sb_append_state_json(&js, &webEngine);
                send_http_response(client, 200, "OK", "application/json",
                                   js.data, js.len);
                sb_free(&js);
            } else if (strcmp(method, "POST") == 0 &&
                       strcmp(path, "/api/game/level") == 0) {
                int lvl = extract_json_int(body, "level", 1);
                if (lvl < 1 || lvl > 3) lvl = 1;
                engine_reset_round_state(&webEngine, &baselineQueue, lvl);
                StrBuf js;
                sb_init(&js);
                sb_appendf(&js,
                           "{\"ok\":true,\"message\":\"Switched to Level "
                           "%d\",\"state\":",
                           lvl);
                sb_append_state_json(&js, &webEngine);
                sb_append(&js, "}");
                send_http_response(client, 200, "OK", "application/json",
                                   js.data, js.len);
                sb_free(&js);
            } else if (strcmp(method, "POST") == 0 &&
                       strcmp(path, "/api/game/reset") == 0) {
                engine_reset_round_state(&webEngine, &baselineQueue,
                                         webEngine.level);
                StrBuf js;
                sb_init(&js);
                sb_appendf(&js,
                           "{\"ok\":true,\"message\":\"Round reset for Level "
                           "%d\",\"state\":",
                           webEngine.level);
                sb_append_state_json(&js, &webEngine);
                sb_append(&js, "}");
                send_http_response(client, 200, "OK", "application/json",
                                   js.data, js.len);
                sb_free(&js);
            } else if (strcmp(method, "POST") == 0 &&
                       strcmp(path, "/api/game/go") == 0) {
                VehiclePick picks[4];
                int pCount = extract_picks_json(body, picks, 4);
                MoveResult res =
                    engine_process_round(&webEngine, picks, pCount);
                StrBuf js;
                sb_init(&js);
                sb_appendf(&js, "{\"ok\":%s,\"message\":\"",
                           res.ok ? "true" : "false");
                sb_append_json_escaped(&js, res.message);
                sb_append(&js, "\",\"state\":");
                sb_append_state_json(&js, &webEngine);
                sb_append(&js, "}");
                send_http_response(client, 200, "OK", "application/json",
                                   js.data, js.len);
                sb_free(&js);
            } else if (strcmp(method, "POST") == 0 &&
                       strcmp(path, "/api/game/undo") == 0) {
                MoveResult res = engine_undo_last_round(&webEngine);
                StrBuf js;
                sb_init(&js);
                sb_appendf(&js, "{\"ok\":%s,\"message\":\"",
                           res.ok ? "true" : "false");
                sb_append_json_escaped(&js, res.message);
                sb_append(&js, "\",\"state\":");
                sb_append_state_json(&js, &webEngine);
                sb_append(&js, "}");
                send_http_response(client, 200, "OK", "application/json",
                                   js.data, js.len);
                sb_free(&js);
            } else if (strcmp(method, "GET") == 0 &&
                       strcmp(path, "/api/game/hint") == 0) {
                char hint[256];
                engine_get_greedy_hint(&webEngine, hint, sizeof(hint));
                StrBuf js;
                sb_init(&js);
                sb_append(&js, "{\"hint\":\"");
                sb_append_json_escaped(&js, hint);
                sb_append(&js, "\"}");
                send_http_response(client, 200, "OK", "application/json",
                                   js.data, js.len);
                sb_free(&js);
            } else if (strcmp(method, "POST") == 0 &&
                       strcmp(path, "/api/crud/create") == 0) {
                int typeVal = extract_json_int(body, "type", 1);
                int idVal = extract_json_int(body, "id", 0);
                VehicleType vt =
                    (typeVal == 2) ? VEHICLE_LONG : VEHICLE_SMALL;
                bool ok = true;
                char msg[128];
                int idToUse =
                    (idVal > 0) ? idVal : webEngine.nextAutoId++;
                if (queue_size(&webEngine.queue) >= MAX_CAPACITY) {
                    ok = false;
                    snprintf(msg, sizeof(msg),
                             "Queue is at max capacity (%d).", MAX_CAPACITY);
                } else if (idVal > 0 &&
                           queue_find_index_by_id(&webEngine.queue, idToUse) >=
                               0) {
                    ok = false;
                    snprintf(msg, sizeof(msg),
                             "Vehicle ID #%d already exists.", idToUse);
                } else {
                    if (idVal >= webEngine.nextAutoId) {
                        webEngine.nextAutoId = idVal + 1;
                    }
                    Vehicle v = make_vehicle(idToUse, vt);
                    queue_enqueue(&webEngine.queue, v);
                    queue_copy(&baselineQueue, &webEngine.queue);
                    char code[24];
                    vehicle_code(&v, code, sizeof(code));
                    snprintf(msg, sizeof(msg),
                             "Enqueued %s (%s) at REAR.", code,
                             vehicle_type_name(&v));
                }
                StrBuf js;
                sb_init(&js);
                sb_appendf(&js, "{\"ok\":%s,\"message\":\"",
                           ok ? "true" : "false");
                sb_append_json_escaped(&js, msg);
                sb_append(&js, "\",\"state\":");
                sb_append_state_json(&js, &webEngine);
                sb_append(&js, "}");
                send_http_response(client, 200, "OK", "application/json",
                                   js.data, js.len);
                sb_free(&js);
            } else if (strcmp(method, "POST") == 0 &&
                       strcmp(path, "/api/crud/update") == 0) {
                int id = extract_json_int(body, "id", 0);
                int typeVal = extract_json_int(body, "type", 1);
                VehicleType vt =
                    (typeVal == 2) ? VEHICLE_LONG : VEHICLE_SMALL;
                bool ok = queue_update_by_id(&webEngine.queue, id, vt);
                char msg[128];
                if (ok) {
                    queue_copy(&baselineQueue, &webEngine.queue);
                    snprintf(msg, sizeof(msg),
                             "Updated Vehicle #%d to %s.", id,
                             (vt == VEHICLE_SMALL) ? "Small" : "Long");
                } else {
                    snprintf(msg, sizeof(msg),
                             "Vehicle #%d not found in queue.", id);
                }
                StrBuf js;
                sb_init(&js);
                sb_appendf(&js, "{\"ok\":%s,\"message\":\"",
                           ok ? "true" : "false");
                sb_append_json_escaped(&js, msg);
                sb_append(&js, "\",\"state\":");
                sb_append_state_json(&js, &webEngine);
                sb_append(&js, "}");
                send_http_response(client, 200, "OK", "application/json",
                                   js.data, js.len);
                sb_free(&js);
            } else if (strcmp(method, "POST") == 0 &&
                       strcmp(path, "/api/crud/delete") == 0) {
                char mode[32];
                extract_json_string(body, "mode", mode, sizeof(mode));
                int id = extract_json_int(body, "id", 0);
                Vehicle removed;
                bool ok = false;
                char msg[128];
                if (strcmp(mode, "front") == 0) {
                    ok = queue_dequeue(&webEngine.queue, &removed);
                    if (ok) {
                        char code[24];
                        vehicle_code(&removed, code, sizeof(code));
                        snprintf(msg, sizeof(msg),
                                 "Dequeued front vehicle %s.", code);
                    } else {
                        snprintf(msg, sizeof(msg), "Queue is already empty.");
                    }
                } else {
                    ok = queue_remove_by_id(&webEngine.queue, id, &removed);
                    if (ok) {
                        char code[24];
                        vehicle_code(&removed, code, sizeof(code));
                        snprintf(msg, sizeof(msg),
                                 "Deleted %s from queue.", code);
                    } else {
                        snprintf(msg, sizeof(msg),
                                 "Vehicle #%d not found.", id);
                    }
                }
                if (ok) queue_copy(&baselineQueue, &webEngine.queue);
                StrBuf js;
                sb_init(&js);
                sb_appendf(&js, "{\"ok\":%s,\"message\":\"",
                           ok ? "true" : "false");
                sb_append_json_escaped(&js, msg);
                sb_append(&js, "\",\"state\":");
                sb_append_state_json(&js, &webEngine);
                sb_append(&js, "}");
                send_http_response(client, 200, "OK", "application/json",
                                   js.data, js.len);
                sb_free(&js);
            } else if (strcmp(method, "POST") == 0 &&
                       strcmp(path, "/api/crud/preset") == 0) {
                int savedLvl = webEngine.level;
                engine_load_pdf_preset(&webEngine);
                webEngine.level = savedLvl;
                webEngine.waitingLimit = (savedLvl == 3) ? LEVEL3_WAITING_LIMIT
                                                         : MAX_CAPACITY;
                queue_copy(&baselineQueue, &webEngine.queue);
                StrBuf js;
                sb_init(&js);
                sb_append(&js,
                          "{\"ok\":true,\"message\":\"Loaded PDF Preset (S#1, "
                          "L#2, S#3, L#4, S#5, S#6).\",\"state\":");
                sb_append_state_json(&js, &webEngine);
                sb_append(&js, "}");
                send_http_response(client, 200, "OK", "application/json",
                                   js.data, js.len);
                sb_free(&js);
            } else if (strcmp(method, "GET") == 0 &&
                       strcmp(path, "/api/greedy/demo") == 0) {
                StrBuf log;
                sb_init(&log);
                run_greedy_simulator_buf(&webEngine, &log);
                StrBuf js;
                sb_init(&js);
                sb_append(&js, "{\"log\":\"");
                sb_append_json_escaped(&js, log.data);
                sb_append(&js, "\"}");
                send_http_response(client, 200, "OK", "application/json",
                                   js.data, js.len);
                sb_free(&log);
                sb_free(&js);
            } else if (strcmp(method, "GET") == 0 &&
                       strcmp(path, "/api/tests") == 0) {
                StrBuf testOut;
                sb_init(&testOut);
                bool ok = run_automated_tests_buf(&testOut);
                StrBuf js;
                sb_init(&js);
                sb_appendf(&js, "{\"ok\":%s,\"output\":\"",
                           ok ? "true" : "false");
                sb_append_json_escaped(&js, testOut.data);
                sb_append(&js, "\"}");
                send_http_response(client, 200, "OK", "application/json",
                                   js.data, js.len);
                sb_free(&testOut);
                sb_free(&js);
            } else {
                const char *nf = "{\"error\":\"Not found\"}";
                send_http_response(client, 404, "Not Found",
                                   "application/json", nf, strlen(nf));
            }
            free(hdrCopy);
        }
        sb_free(&req);
        closesocket(client);
    }

    queue_clear(&baselineQueue);
    engine_destroy(&webEngine);
    closesocket(listenSock);
    WSACleanup();
    return 0;
}
#endif

/* ----------------------------------------------------------------------------
 * Main Menu
 * ---------------------------------------------------------------------------- */
int main(int argc, char *argv[]) {
    if (argc > 1 && strcmp(argv[1], "--test") == 0) {
        return run_automated_tests() ? 0 : 1;
    }
#ifdef _WIN32
    if (argc > 1 && strcmp(argv[1], "--serve") == 0) {
        int port = 8080;
        if (argc > 2) {
            int p = atoi(argv[2]);
            if (p > 0 && p < 65536) port = p;
        }
        return run_http_server(port);
    }
#endif

    TollMasterEngine engine;
    engine_init(&engine);
    engine_load_pdf_preset(&engine);

    print_banner();

    while (1) {
        StrBuf qBuf;
        sb_init(&qBuf);
        queue_format_display(&engine.queue, &qBuf);
        printf("\n=== MAIN MENU ===\n");
        printf("Loaded Queue (%d vehicles): %s\n", queue_size(&engine.queue),
               qBuf.data);
        sb_free(&qBuf);

        printf("1. Manage Vehicle Queue (CRUD: Create, Read, Update, Delete)\n");
        printf("2. Play Level 1 (Basic: Free Selection + Undo Stack)\n");
        printf("3. Play Level 2 (Strategy: Optimal Rounds Target)\n");
        printf("4. Play Level 3 (Advanced: Strict FIFO + Waiting Limit + Undo)\n");
        printf("5. Greedy Auto-Solver Demo (Free vs Strict FIFO)\n");
        printf("6. Run Automated Test Suite\n");
        printf("0. Exit\n");

        int choice = -1;
        if (!read_int("Enter choice: ", &choice)) break;

        switch (choice) {
            case 1:
                run_crud_menu(&engine);
                break;
            case 2:
                play_game(&engine, 1);
                break;
            case 3:
                play_game(&engine, 2);
                break;
            case 4:
                play_game(&engine, 3);
                break;
            case 5: {
                StrBuf log;
                sb_init(&log);
                run_greedy_simulator_buf(&engine, &log);
                printf("%s", log.data);
                sb_free(&log);
                break;
            }
            case 6:
                run_automated_tests();
                break;
            case 0:
                printf("Goodbye! Thanks for playing Toll Master.\n");
                engine_destroy(&engine);
                return 0;
            default:
                printf("Invalid choice. Please select 0-6.\n");
                break;
        }
    }

    engine_destroy(&engine);
    return 0;
}
