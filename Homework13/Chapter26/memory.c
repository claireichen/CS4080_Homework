#include <stdlib.h>

#include "common.h"
#include "compiler.h"
#include "memory.h"
#include "vm.h"

#ifdef DEBUG_LOG_GC
#include <stdio.h>
#include "debug.h"
#endif

#define GC_HEAP_GROW_FACTOR 2
#define REFERENCE_FULL_INTERVAL 10

void* reallocate(void* previous, size_t oldSize, size_t newSize) {
  vm.bytesAllocated += newSize - oldSize;

  if (newSize > oldSize) {
#ifdef DEBUG_STRESS_GC
    collectGarbage();
#endif

    if (vm.bytesAllocated > vm.nextGC) {
      collectGarbage();
    }
  }

  if (newSize == 0) {
    free(previous);
    return NULL;
  }

  return realloc(previous, newSize);
}
bool isObjectMarked(const Obj* object) {
#ifdef CLEAR_MARKS_AFTER_SWEEP
  return objIsMarked(object);
#else
  return objIsMarked(object) == vm.markValue;
#endif
}
void markObject(Obj* object) {
  if (object == NULL) return;
  if (isObjectMarked(object)) return;

#ifdef DEBUG_LOG_GC
  printf("%p mark ", (void*)object);
  printValue(OBJ_VAL(object));
  printf("\n");
#endif

#ifdef CLEAR_MARKS_AFTER_SWEEP
  setObjMarked(object, true);
#else
  setObjMarked(object, vm.markValue);
#endif

  if (vm.grayCapacity < vm.grayCount + 1) {
    vm.grayCapacity = GROW_CAPACITY(vm.grayCapacity);
    vm.grayStack = realloc(vm.grayStack,
                           sizeof(Obj*) * vm.grayCapacity);
  }

  vm.grayStack[vm.grayCount++] = object;
}
void markValue(Value value) {
  if (!IS_OBJ(value)) return;
  markObject(AS_OBJ(value));
}
static void markArray(ValueArray* array) {
  for (int i = 0; i < array->count; i++) {
    markValue(array->values[i]);
  }
}
static void blackenObject(Obj* object) {
#ifdef DEBUG_LOG_GC
  printf("%p blacken ", (void*)object);
  printValue(OBJ_VAL(object));
  printf("\n");
#endif

  switch (objType(object)) {
    case OBJ_CLOSURE: {
      ObjClosure* closure = (ObjClosure*)object;
      markObject((Obj*)closure->function);
      for (int i = 0; i < closure->upvalueCount; i++) {
        markObject((Obj*)closure->upvalues[i]);
      }
      break;
    }

    case OBJ_FUNCTION: {
      ObjFunction* function = (ObjFunction*)object;
      markObject((Obj*)function->name);
      markArray(&function->chunk.constants);
      break;
    }

    case OBJ_UPVALUE:
      markValue(((ObjUpvalue*)object)->closed);
      break;

    case OBJ_NATIVE:
    case OBJ_STRING:
      break;
  }
}
static void freeObject(Obj* object) {
#ifdef DEBUG_LOG_GC
  printf("%p free type %d\n", (void*)object, objType(object));
#endif

  switch (objType(object)) {
    case OBJ_CLOSURE: {
      ObjClosure* closure = (ObjClosure*)object;
      FREE_ARRAY(ObjUpvalue*, closure->upvalues, closure->upvalueCount);
      FREE(ObjClosure, object);
      break;
    }

    case OBJ_FUNCTION: {
      ObjFunction* function = (ObjFunction*)object;
      freeChunk(&function->chunk);
      FREE(ObjFunction, object);
      break;
    }

    case OBJ_NATIVE:
      FREE(ObjNative, object);
      break;

    case OBJ_STRING: {
      ObjString* string = (ObjString*)object;
      FREE_ARRAY(char, string->chars, string->length + 1);
      FREE(ObjString, object);
      break;
    }

    case OBJ_UPVALUE:
      FREE(ObjUpvalue, object);
      break;
  }
}
#ifndef MARK_SWEEP_ONLY
typedef struct {
  Obj* object;
  size_t references;
  bool queued;
  bool reclaim;
} ReferenceEntry;

typedef struct {
  int capacity;
  ReferenceEntry* entries;
  Obj** queue;
  int queueHead;
  int queueTail;
} ReferenceTable;

typedef void (*ReferenceVisitor)(Obj* object, void* context);

static size_t hashObjectPointer(const Obj* object) {
  uintptr_t value = (uintptr_t)object >> 3;
  return (size_t)(value * (uintptr_t)2654435761u);
}

static ReferenceEntry* findReferenceEntry(ReferenceTable* table,
                                          Obj* object) {
  size_t index = hashObjectPointer(object) & (size_t)(table->capacity - 1);
  for (;;) {
    ReferenceEntry* entry = &table->entries[index];
    if (entry->object == NULL || entry->object == object) return entry;
    index = (index + 1) & (size_t)(table->capacity - 1);
  }
}

static void visitValueReference(Value value, ReferenceVisitor visit,
                                void* context) {
  if (IS_OBJ(value)) visit(AS_OBJ(value), context);
}

static void visitObjectReferences(Obj* object, ReferenceVisitor visit,
                                  void* context) {
  switch (objType(object)) {
    case OBJ_CLOSURE: {
      ObjClosure* closure = (ObjClosure*)object;
      visit((Obj*)closure->function, context);
      for (int i = 0; i < closure->upvalueCount; i++) {
        if (closure->upvalues[i] != NULL) {
          visit((Obj*)closure->upvalues[i], context);
        }
      }
      break;
    }

    case OBJ_FUNCTION: {
      ObjFunction* function = (ObjFunction*)object;
      if (function->name != NULL) visit((Obj*)function->name, context);
      for (int i = 0; i < function->chunk.constants.count; i++) {
        visitValueReference(function->chunk.constants.values[i],
                            visit, context);
      }
      break;
    }

    case OBJ_UPVALUE:
      visitValueReference(((ObjUpvalue*)object)->closed, visit, context);
      break;

    case OBJ_NATIVE:
    case OBJ_STRING:
      break;
  }
}

static void retainReference(Obj* object, void* context) {
  if (object == NULL) return;
  ReferenceTable* table = (ReferenceTable*)context;
  findReferenceEntry(table, object)->references++;
}

static void countRootReferences(ReferenceTable* table) {
  for (Value* slot = vm.stack; slot < vm.stackTop; slot++) {
    visitValueReference(*slot, retainReference, table);
  }

  for (int i = 0; i < vm.frameCount; i++) {
    retainReference((Obj*)vm.frames[i].closure, table);
  }

  for (ObjUpvalue* upvalue = vm.openUpvalues;
       upvalue != NULL;
       upvalue = upvalue->next) {
    retainReference((Obj*)upvalue, table);
  }

  for (int i = 0; i < vm.globals.capacity; i++) {
    Entry* entry = &vm.globals.entries[i];
    if (entry->key == NULL) continue;
    retainReference((Obj*)entry->key, table);
    visitValueReference(entry->value, retainReference, table);
  }

  visitCompilerRoots(retainReference, table);
}

static void releaseReference(Obj* object, void* context) {
  if (object == NULL) return;
  ReferenceTable* table = (ReferenceTable*)context;
  ReferenceEntry* entry = findReferenceEntry(table, object);
  if (entry->references == 0) return;

  entry->references--;
  if (entry->references == 0 && !entry->queued) {
    entry->queued = true;
    table->queue[table->queueTail++] = object;
  }
}

static size_t collectReferenceGarbage(void) {
  int objectCount = 0;
  for (Obj* object = vm.objects;
       object != NULL;
       object = objNext(object)) {
    objectCount++;
  }
  if (objectCount == 0) return 0;

  ReferenceTable table;
  table.capacity = 8;
  while (table.capacity < objectCount * 2) table.capacity *= 2;
  table.entries = (ReferenceEntry*)calloc(
      (size_t)table.capacity, sizeof(ReferenceEntry));
  table.queue = (Obj**)malloc(sizeof(Obj*) * (size_t)objectCount);
  table.queueHead = 0;
  table.queueTail = 0;
  if (table.entries == NULL || table.queue == NULL) exit(1);

  for (Obj* object = vm.objects;
       object != NULL;
       object = objNext(object)) {
    findReferenceEntry(&table, object)->object = object;
  }

  countRootReferences(&table);
  for (Obj* object = vm.objects;
       object != NULL;
       object = objNext(object)) {
    visitObjectReferences(object, retainReference, &table);
  }

  for (int i = 0; i < table.capacity; i++) {
    ReferenceEntry* entry = &table.entries[i];
    if (entry->object != NULL && entry->references == 0) {
      entry->queued = true;
      table.queue[table.queueTail++] = entry->object;
    }
  }

  while (table.queueHead < table.queueTail) {
    Obj* object = table.queue[table.queueHead++];
    ReferenceEntry* entry = findReferenceEntry(&table, object);
    entry->reclaim = true;
    visitObjectReferences(object, releaseReference, &table);
  }

  size_t freed = 0;
  Obj* previous = NULL;
  Obj* object = vm.objects;
  while (object != NULL) {
    Obj* next = objNext(object);
    ReferenceEntry* entry = findReferenceEntry(&table, object);
    if (entry->reclaim) {
      if (objType(object) == OBJ_STRING) {
        tableDelete(&vm.strings, (ObjString*)object);
      }
      if (previous == NULL) {
        vm.objects = next;
      } else {
        setObjNext(previous, next);
      }
      freeObject(object);
      freed++;
    } else {
      previous = object;
    }
    object = next;
  }

  free(table.queue);
  free(table.entries);
  return freed;
}
#endif
static void markRoots() {
  for (Value* slot = vm.stack; slot < vm.stackTop; slot++) {
    markValue(*slot);
  }

  for (int i = 0; i < vm.frameCount; i++) {
    markObject((Obj*)vm.frames[i].closure);
  }

  for (ObjUpvalue* upvalue = vm.openUpvalues;
       upvalue != NULL;
       upvalue = upvalue->next) {
    markObject((Obj*)upvalue);
  }

  markTable(&vm.globals);
  markCompilerRoots();
}
static void traceReferences() {
  while (vm.grayCount > 0) {
    Obj* object = vm.grayStack[--vm.grayCount];
    blackenObject(object);
  }
}
static void sweep() {
  Obj* previous = NULL;
  Obj* object = vm.objects;
  while (object != NULL) {
    if (isObjectMarked(object)) {
#ifdef CLEAR_MARKS_AFTER_SWEEP
      setObjMarked(object, false);
#endif
      previous = object;
      object = objNext(object);
    } else {
      Obj* unreached = object;

      object = objNext(object);
      if (previous != NULL) {
        setObjNext(previous, object);
      } else {
        vm.objects = object;
      }

      freeObject(unreached);
      vm.sweepFreed++;
    }
  }
}
void collectGarbage() {
#ifdef DEBUG_LOG_GC
  printf("-- gc begin\n");
  size_t before = vm.bytesAllocated;
#endif

  vm.collectionCount++;

  bool runFullCollection = true;
#ifndef MARK_SWEEP_ONLY
  vm.referenceCollections++;
  vm.referenceFreed += collectReferenceGarbage();
  runFullCollection =
      vm.referenceCollections % REFERENCE_FULL_INTERVAL == 0;
#endif

  if (runFullCollection) {
    markRoots();
    traceReferences();
    tableRemoveWhite(&vm.strings);
    sweep();
    vm.fullCollections++;
#ifndef CLEAR_MARKS_AFTER_SWEEP
    vm.markValue = !vm.markValue;
#endif
  }

  vm.nextGC = vm.bytesAllocated * GC_HEAP_GROW_FACTOR;

#ifdef DEBUG_LOG_GC
  printf("-- gc end\n");
  printf("   collected %ld bytes (from %ld to %ld) next at %ld\n",
         before - vm.bytesAllocated, before, vm.bytesAllocated,
         vm.nextGC);
#endif
}
void freeObjects() {
  Obj* object = vm.objects;
  while (object != NULL) {
    Obj* next = objNext(object);
    freeObject(object);
    object = next;
  }

  free(vm.grayStack);
}
