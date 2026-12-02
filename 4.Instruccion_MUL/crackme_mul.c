#include <stdio.h>
#include <string.h>

#define META 3000000000u

int main(void) {
    char buf[128] = {0};
    volatile unsigned oro  = 5;    /* tu oro inicial */
    volatile unsigned mult = 3;    /* multiplicador de la bóveda */

    puts("=== BOVEDA DEL DRAGON ===");
    printf("Oro: %u | Multiplicador: x%u | Meta: %u\n", oro, mult, META);
    puts("Acciones: x = multiplicar el oro");
    printf("Tu plan: ");
    fflush(stdout);
    if (!fgets(buf, sizeof(buf), stdin)) return 1;
    buf[strcspn(buf, "\n")] = '\0';

    for (int i = 0; buf[i]; i++) {
        if (buf[i] != 'x') continue;
        unsigned nuevo;
        if (__builtin_mul_overflow(oro, mult, &nuevo)) {
            printf("[%d] DESBORDE: el cofre revienta. GAME OVER.\n", i + 1);
            return 1;
        }
        oro = nuevo;
        printf("[%d] Multiplicas. Oro: %u\n", i + 1, oro);
    }

    if (oro >= META) {
        puts("VICTORIA. FLAG{mul_dragon_hoard}");
        return 0;
    }
    printf("Solo juntaste %u. No alcanza la meta.\n", oro);
    return 1;
}
