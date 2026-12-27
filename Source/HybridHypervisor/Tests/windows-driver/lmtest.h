/* What the test driver tells the program that asks it. */
#define LM_RUN 0x222000 /* CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_ANY_ACCESS) */
typedef struct {
    char name[72];
    int ok, number; /* number: print it as a decimal number */
    unsigned long long got, want;
} LmLine;
typedef struct {
    unsigned count;
    LmLine line[60];
} LmReport;
