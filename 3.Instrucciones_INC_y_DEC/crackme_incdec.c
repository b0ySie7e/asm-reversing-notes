#include <stdio.h>
#include <string.h>

int main(void) {
    char buf[128] = {0};
    volatile int hp      = 3;    /* tu vida */
    volatile int boss    = 20;   /* vida del jefe */
    volatile int potions = 2;    /* pociones disponibles */

    puts("=== BOSS FIGHT ===");
    printf("Tu HP: %d | Jefe: %d | Pociones: %d\n", hp, boss, potions);
    puts("Acciones: a = atacar, p = pocion");
    printf("Tu plan: ");
    fflush(stdout);
    if (!fgets(buf, sizeof(buf), stdin)) return 1;
    buf[strcspn(buf, "\n")] = '\0';

    for (int i = 0; buf[i]; i++) {
        char c = buf[i];
        if (c == 'a') {
            boss--;                       /* tu golpe baja la vida del jefe */
            printf("[%d] Atacas. Jefe: %d\n", i + 1, boss);
            if (boss <= 0) break;
            hp--;                         /* el jefe contraataca */
            printf("[%d] El jefe contraataca. Tu HP: %d\n", i + 1, hp);
        } else if (c == 'p') {
            if (potions > 0) {
                hp++;                     /* la pocion te cura */
                potions--;                /* gastas una pocion */
                printf("[%d] Bebes una pocion. Tu HP: %d, pociones: %d\n", i + 1, hp, potions);
            } else {
                printf("[%d] No te quedan pociones.\n", i + 1);
            }
        }
        if (hp <= 0) {
            puts("Has muerto. GAME OVER.");
            return 1;
        }
    }

    if (boss <= 0) {
        puts("VICTORIA. FLAG{inc_dec_boss_slayer}");
        return 0;
    }
    printf("El jefe sigue en pie (%d). Derrota.\n", boss);
    return 1;
}