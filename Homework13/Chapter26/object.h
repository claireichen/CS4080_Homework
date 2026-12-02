#ifndef clox_object_h
#define clox_object_h

#include "common.h"
#include "chunk.h"
#include "value.h"

typedef enum {
  OBJ_CLOSURE,
  OBJ_FUNCTION,
  OBJ_NATIVE,
  OBJ_STRING,
  OBJ_UPVALUE
} ObjType;

#ifdef UNPACKED_OBJ_HEADER
struct sObj {
  ObjType type;
  bool isMarked;
  struct sObj* next;
};
#else
#define OBJ_NEXT_MASK ((uintptr_t)0x0000ffffffffffff)
#define OBJ_MARK_MASK ((uintptr_t)0x0001000000000000)
#define OBJ_TYPE_SHIFT 56

struct sObj {
  uintptr_t header;
};
#endif

static inline ObjType objType(const Obj* object) {
#ifdef UNPACKED_OBJ_HEADER
  return object->type;
#else
  return (ObjType)(object->header >> OBJ_TYPE_SHIFT);
#endif
}

static inline bool objIsMarked(const Obj* object) {
#ifdef UNPACKED_OBJ_HEADER
  return object->isMarked;
#else
  return (object->header & OBJ_MARK_MASK) != 0;
#endif
}

static inline Obj* objNext(const Obj* object) {
#ifdef UNPACKED_OBJ_HEADER
  return object->next;
#else
  return (Obj*)(object->header & OBJ_NEXT_MASK);
#endif
}

static inline void setObjMarked(Obj* object, bool isMarked) {
#ifdef UNPACKED_OBJ_HEADER
  object->isMarked = isMarked;
#else
  if (isMarked) {
    object->header |= OBJ_MARK_MASK;
  } else {
    object->header &= ~OBJ_MARK_MASK;
  }
#endif
}

static inline void setObjNext(Obj* object, Obj* next) {
#ifdef UNPACKED_OBJ_HEADER
  object->next = next;
#else
  object->header = (object->header & ~OBJ_NEXT_MASK) |
      ((uintptr_t)next & OBJ_NEXT_MASK);
#endif
}

static inline void initObjHeader(Obj* object, ObjType type, bool mark,
                                 Obj* next) {
#ifdef UNPACKED_OBJ_HEADER
  object->type = type;
  object->isMarked = mark;
  object->next = next;
#else
  object->header = ((uintptr_t)type << OBJ_TYPE_SHIFT) |
      (mark ? OBJ_MARK_MASK : 0) |
      ((uintptr_t)next & OBJ_NEXT_MASK);
#endif
}

#define OBJ_TYPE(value)         (objType(AS_OBJ(value)))

#define IS_CLOSURE(value)       isObjType(value, OBJ_CLOSURE)
#define IS_FUNCTION(value)      isObjType(value, OBJ_FUNCTION)
#define IS_NATIVE(value)        isObjType(value, OBJ_NATIVE)
#define IS_STRING(value)        isObjType(value, OBJ_STRING)

#define AS_CLOSURE(value)       ((ObjClosure*)AS_OBJ(value))
#define AS_FUNCTION(value)      ((ObjFunction*)AS_OBJ(value))
#define AS_NATIVE(value)        (((ObjNative*)AS_OBJ(value))->function)
#define AS_STRING(value)        ((ObjString*)AS_OBJ(value))
#define AS_CSTRING(value)       (((ObjString*)AS_OBJ(value))->chars)

typedef struct {
  Obj obj;
  int arity;
  int upvalueCount;
  Chunk chunk;
  ObjString* name;
} ObjFunction;

typedef Value (*NativeFn)(int argCount, Value* args);

typedef struct {
  Obj obj;
  NativeFn function;
} ObjNative;

struct sObjString {
  Obj obj;
  int length;
  char* chars;
  uint32_t hash;
};
typedef struct sUpvalue {
  Obj obj;
  Value* location;
  Value closed;
  struct sUpvalue* next;
} ObjUpvalue;
typedef struct {
  Obj obj;
  ObjFunction* function;
  ObjUpvalue** upvalues;
  int upvalueCount;
} ObjClosure;

ObjClosure* newClosure(ObjFunction* function);
ObjFunction* newFunction();
ObjNative* newNative(NativeFn function);
ObjString* takeString(char* chars, int length);
ObjString* copyString(const char* chars, int length);
ObjUpvalue* newUpvalue(Value* slot);
void printObject(Value value);
void printObjectHeaderInfo(void);

static inline bool isObjType(Value value, ObjType type) {
  return IS_OBJ(value) && objType(AS_OBJ(value)) == type;
}

#endif
