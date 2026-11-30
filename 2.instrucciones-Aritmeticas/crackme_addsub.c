#include <stdio.h>
#include <string.h>
#include <stdint.h>

int main(void) {
    char buf[128] = {0};
    volatile int unlocked = 0;
    volatile int count = 0;
    volatile int check = 0;

    printf("Password: ");
    fflush(stdout);
    if (!fgets(buf, sizeof(buf), stdin)) return 1;
    buf[strcspn(buf, "\n")] = '\0';


    for (int i = 0; buf[i]; i++) {
        if (buf[i] >= 'A' && buf[i] <= 'Z') {
            count = count + 1;
        }
    }


    check = count - 5;


    if (check >= 0) {
        unlocked = 1;
    }

    if (!unlocked) {
        puts("[-] Access denied.");
        return 1;
    }
    puts("[+] Access granted. Welcome.");
    return 0;
}