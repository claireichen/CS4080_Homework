#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "common.h"
#include "chunk.h"
#include "debug.h"
#include "memory.h"
#include "object.h"
#include "vm.h"

static void repl() {
  char line[1024];
  for (;;) {
    printf("> ");

    if (!fgets(line, sizeof(line), stdin)) {
      printf("\n");
      break;
    }

    interpret(line);
  }
}
static char* readFile(const char* path) {
  FILE* file = fopen(path, "rb");
  if (file == NULL) {
    fprintf(stderr, "Could not open file \"%s\".\n", path);
    exit(74);
  }

  fseek(file, 0L, SEEK_END);
  size_t fileSize = ftell(file);
  rewind(file);

  char* buffer = (char*)malloc(fileSize + 1);
  if (buffer == NULL) {
    fprintf(stderr, "Not enough memory to read \"%s\".\n", path);
    exit(74);
  }

  size_t bytesRead = fread(buffer, sizeof(char), fileSize, file);
  if (bytesRead < fileSize) {
    fprintf(stderr, "Could not read file \"%s\".\n", path);
    exit(74);
  }

  buffer[bytesRead] = '\0';

  fclose(file);
  return buffer;
}
static void runFile(const char* path) {
  char* source = readFile(path);
  InterpretResult result = interpret(source);
  free(source); // [owner]

  if (result == INTERPRET_COMPILE_ERROR) exit(65);
  if (result == INTERPRET_RUNTIME_ERROR) exit(70);
}
static void runMarkEpochBenchmark(void) {
  const int liveObjectCount = 10000;
  const int collectionCount = 5000;
  char name[32];

  for (int i = 0; i < liveObjectCount; i++) {
    int length = snprintf(name, sizeof(name), "live-object-%d", i);
    push(OBJ_VAL(copyString(name, length)));
  }

  clock_t start = clock();
  for (int i = 0; i < collectionCount; i++) {
    collectGarbage();
  }
  double elapsed = (double)(clock() - start) / CLOCKS_PER_SEC;

  printf("live objects: %d\n", liveObjectCount);
  printf("collections: %d\n", collectionCount);
#ifdef CLEAR_MARKS_AFTER_SWEEP
  printf("mark reset strategy: clear each live object\n");
#else
  printf("mark reset strategy: flip mark epoch\n");
#endif
  printf("elapsed: %.6f seconds\n", elapsed);
}
static void printGCStats(void) {
#ifdef MARK_SWEEP_ONLY
  printf("collector: mark-sweep\n");
#else
  printf("collector: hybrid reference counting + mark-sweep\n");
#endif
  printf("collection requests: %zu\n", vm.collectionCount);
  printf("reference-counting passes: %zu\n", vm.referenceCollections);
  printf("full mark-sweep passes: %zu\n", vm.fullCollections);
  printf("objects freed by reference counting: %zu\n", vm.referenceFreed);
  printf("objects freed by mark-sweep: %zu\n", vm.sweepFreed);
}

int main(int argc, const char* argv[]) {
  initVM();

  if (argc == 1) {
    repl();
  } else if (argc == 2 && strcmp(argv[1], "--object-header-info") == 0) {
    printObjectHeaderInfo();
  } else if (argc == 2 && strcmp(argv[1], "--mark-epoch-benchmark") == 0) {
    runMarkEpochBenchmark();
  } else if (argc == 2) {
    runFile(argv[1]);
  } else if (argc == 3 && strcmp(argv[1], "--gc-stats") == 0) {
    runFile(argv[2]);
    printGCStats();
  } else {
    fprintf(stderr,
        "Usage: clox [path | --gc-stats path | --object-header-info | "
        "--mark-epoch-benchmark]\n");
    exit(64);
  }

  freeVM();
  return 0;
}
