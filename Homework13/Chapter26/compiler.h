#ifndef clox_compiler_h
#define clox_compiler_h

#include "object.h"
#include "vm.h"

ObjFunction* compile(const char* source);
void markCompilerRoots();
void visitCompilerRoots(void (*visit)(Obj* object, void* context),
                        void* context);

#endif
