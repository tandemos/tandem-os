#include "../../kernel/compat/gpu.c"
#undef T
#undef F
#include "stubs.h"
void eng_cores(int n) { ncores_ = n; }
