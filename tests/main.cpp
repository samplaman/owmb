#include "TestFramework.h"

// Optional first argument filters by suite, e.g. `owmb_tests SfzParser`.
int main(int argc, char** argv)
{
    return owtest::run(argc > 1 ? argv[1] : nullptr);
}
