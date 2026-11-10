#include <stdio.h>
#include <string.h>
#include <stdint.h>

static uint32_t fnv1a(const char *s) {
    uint32_t h = 0x811c9dc5u;
    while (*s) {
        h ^= (unsigned char)*s++;
        h *= 0x01000193u;
    }
    return h;
}

int main(void) {
    char buf[128] = {0};
    volatile int unlocked = 0;  

    printf("Password: ");
    fflush(stdout);
    if (!fgets(buf, sizeof(buf), stdin)) return 1;
    buf[strcspn(buf, "\n")] = '\0';

    if (fnv1a(buf) == 0x1a47e90bu) { 
        unlocked = 1;
    }

    if (!unlocked) {
        puts("[-] Access denied.");
        return 1;
    }

    puts("[+] Access granted. Welcome.");
    return 0;
}