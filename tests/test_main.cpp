#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <cstring>

#include "core/scanner.h"

int main(int argc, char** argv) {
  // The "live" suite reads the real journal of the system drive and needs administrator
  // rights. Without them, report "skipped" (77) to CTest instead of failing.
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--test-suite=live") == 0 && !usnlens::IsProcessElevated()) {
      std::puts("live tests skipped: not running elevated");
      return 77;
    }
  }
  doctest::Context ctx(argc, argv);
  return ctx.run();
}
