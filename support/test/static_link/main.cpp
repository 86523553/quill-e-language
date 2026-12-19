#include <stdio.h>

extern "C" int quill_test_add(int a, int b);
extern "C" void quill_test_log(int n);

int main()
{
    printf("add=%d\n", quill_test_add(1, 2));
    quill_test_log(42);
    return 0;
}
