# Crackme Bóveda del Dragón: parcheo de MUL

> **Aviso:** todo esto es para aprendizaje, CTF, laboratorio propio o investigación autorizada.

**Qué vas a hacer:** compilar un juego en C puro (sin ensamblador) donde el oro se multiplica con la instrucción `MUL`, ver por qué es imposible ganar legítimamente y parchear una instrucción para conseguir la victoria, en 4 binarios (Linux 32/64 y Windows 32/64).

> **Herramientas:** `gcc`, MinGW-w64, `objdump`, `gdb`, `radare2`, `x32dbg`, `x64dbg`.

> **Estado de verificación:** todo lo de **Linux 64-bit** (listado, direcciones, parches y resultados) se probó en un binario real. En **Linux 32-bit** solo se comprobó que gcc genere las mismas instrucciones (`mul edx` seguido de `jo`); las direcciones las tienes que leer en tu binario. **Windows** no se pudo compilar aquí: sus pasos están escritos a partir de cómo codifica x86 estas instrucciones y se marcan "por confirmar".

---

## Índice

1. [El código fuente](#1-el-código-fuente)
2. [Lógica del reto](#2-lógica-del-reto)
3. [MUL en un juego](#3-mul-en-un-juego)
4. [Compilación de los 4 binarios](#4-compilación-de-los-4-binarios)
5. [Localizar las instrucciones](#5-localizar-las-instrucciones)
6. [Las 3 rutas de parcheo](#6-las-3-rutas-de-parcheo)
7. [Solucionario: Linux 32-bit](#7-solucionario-linux-32-bit)
8. [Solucionario: Linux 64-bit](#8-solucionario-linux-64-bit)
9. [Solucionario: Windows 32-bit](#9-solucionario-windows-32-bit)
10. [Solucionario: Windows 64-bit](#10-solucionario-windows-64-bit)
11. [Parchear sin debugger (opcional)](#11-parchear-sin-debugger-opcional)
12. [Tabla comparativa de los 4 casos](#12-tabla-comparativa-de-los-4-casos)
13. [Verificación cruzada](#13-verificación-cruzada)
14. [Ejercicios para practicar](#14-ejercicios-para-practicar)
15. [Troubleshooting](#15-troubleshooting)
16. [Encodings de MUL y de las instrucciones cercanas](#16-encodings-de-mul-y-de-las-instrucciones-cercanas)

---

## 1. El código fuente

Guárdalo como `crackme_mul.c`. Es C puro: no hay una sola línea de ensamblador.

```c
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
```

### Por qué se escribe así

**Por qué `__builtin_mul_overflow` y no un simple `oro * mult`.** Si escribes `oro * mult` con enteros de 32 bits, gcc genera `imul eax, edx` (la forma de dos operandos), no `mul`. La instrucción `mul` de un operando aparece cuando el compilador necesita el resultado de doble tamaño (`EDX:EAX`) o tiene que saber si hubo desborde. `__builtin_mul_overflow(a, b, &r)` hace justo eso: multiplica, guarda la mitad baja en `r` y devuelve si la mitad alta no era cero. Es una función incorporada de gcc (la entiende también MinGW), no ensamblador, y gcc la traduce a `mul` + una instrucción que lee `OF`.

**Por qué `volatile`.** Obliga a gcc a leer `oro` y `mult` de memoria en cada vuelta. Sin `volatile`, gcc podría calcular los valores de antemano o convertir la multiplicación por 3 en un `lea`, y no habría `mul` que parchear.

**Por qué `-Os`.** Con el desborde comprobado por el compilador, `-Os` produce una secuencia corta y regular: cargar, `mul`, `jo`, guardar. Es la secuencia que se estudia en la sección 5.

### Por qué es imposible ganar sin parchear

La meta es **3 000 000 000** monedas. Empiezas con 5 y cada `x` multiplica por 3. Un entero de 32 bits sin signo llega como máximo a **4 294 967 295** (2^32 − 1).

| Multiplicaciones | Oro (5 × 3^n) | Estado |
|---|---|---|
| 17 | 645 700 815 | cabe |
| 18 | 1 937 102 445 | cabe, pero no llega a la meta |
| 19 | 5 811 307 335 | **no cabe** en 32 bits: `OF = 1`, el cofre revienta |

Entre 1 937 102 445 y 5 811 307 335 el oro salta por encima de la meta sin pasar por ningún valor intermedio. Dentro del rango permitido, el máximo es 1 937 102 445, que es menor que 3 000 000 000. Con el programa original no se puede ganar.

---

## 2. Lógica del reto

**Cómo funciona el programa:**

1. Muestra tu oro, el multiplicador y la meta.
2. Lees un plan (una cadena de letras).
3. Por cada `x` del plan se multiplica `oro` por `mult` con `mul`. Cualquier otro carácter se ignora.
4. Si la multiplicación necesitó la mitad alta (`OF = 1`), el programa termina con "DESBORDE".
5. Al terminar el plan, si `oro >= 3 000 000 000` gana.

**Las 3 rutas, en una tabla:**

| Ruta | Qué se reemplaza | Por qué se reemplaza | Qué hace | Qué ocasiona |
|---|---|---|---|---|
| 1 | El salto `jo` (2 bytes) por dos `nop` | `jo` es lo que mata el juego cuando `OF = 1` | Deja de mirar la bandera de desborde | El oro se guarda truncado a 32 bits y da la vuelta; con 24 `x` termina en 3 398 409 317 y se gana |
| 2 | `mul edx` por `mul ebx` | Cambia el registro por el que se multiplica: ya no es `mult`, es la posición de la letra en el plan | `oro = oro × posición` en vez de `oro × 3` | Eliges en qué posiciones poner la `x` y puedes llegar a 3 193 344 000 sin desbordar |
| 3 | El valor `3` del multiplicador por `13` | Con 3 el oro se salta la meta; con 13 cae dentro del rango | `oro = oro × 13` en cada `x` | Con 8 `x` el oro queda en 4 078 653 605: sin desborde y por encima de la meta |

**Traza del programa original** (plan `xxx`):

| Paso | Acción | Oro |
|---|---|---|
| inicio | | 5 |
| 1 | `x` | 15 |
| 2 | `x` | 45 |
| 3 | `x` | 135 |
| fin | 135 < 3 000 000 000 | "No alcanza la meta" |

---

## 3. MUL en un juego

La instrucción `MUL` de un operando multiplica el acumulador por el registro que escribes y deja el resultado en el doble de tamaño. Con 32 bits: `EDX:EAX = EAX × registro`. En este juego eso se ve así:

```asm
mov eax, [oro]       ; el factor escondido va en EAX
mov edx, [mult]      ; el otro factor va en un registro
mul edx              ; EDX:EAX = EAX * EDX    (EDX se sobrescribe con la mitad alta)
jo  desborde         ; OF = 1 si la mitad alta (EDX) no es cero
mov [oro], eax       ; solo se guarda la mitad baja
```

Qué ilustra cada cosa de la teoría de `MUL`:

- **Un solo operando.** Solo se escribe `mul edx`. El otro factor es `EAX`, escondido.
- **Resultado de doble tamaño.** El producto completo es `EDX:EAX`. El programa solo guarda `EAX`; la mitad alta (`EDX`) se descarta.
- **Banderas `CF` y `OF`.** Valen 1 cuando `EDX` no es cero. Aquí `jo` las usa para detectar que el oro "no cabe".
- **`EDX` se sobrescribe.** Antes del `mul`, `EDX` contenía `mult`; después, contiene la mitad alta del resultado. Por eso el código nunca reutiliza `mult` desde `EDX`: lo recarga de memoria.
- **Sin signo.** `mul` trata los números como positivos. Por eso 5 811 307 335 se considera desborde, y no un número negativo.

Esto da tres puntos naturales para parchear: la **comprobación** del desborde (`jo`), el **operando** de `mul` (el registro) y el **dato** (el valor de `mult`).

---

## 4. Compilación de los 4 binarios

```bash
# ─── Linux 64-bit (ELF64) ─────────────────────────────
gcc -Os -fno-inline -no-pie -o crackme_mul64_linux crackme_mul.c

# ─── Linux 32-bit (ELF32) ─────────────────────────────
gcc -m32 -Os -fno-inline -no-pie -o crackme_mul32_linux crackme_mul.c

# ─── Windows 64-bit (PE32+) ───────────────────────────
x86_64-w64-mingw32-gcc -Os -fno-inline -static -no-pie \
    -o crackme_mul64.exe crackme_mul.c

# ─── Windows 32-bit (PE32) ────────────────────────────
i686-w64-mingw32-gcc -Os -fno-inline -static -no-pie \
    -o crackme_mul32.exe crackme_mul.c
```

Si te faltan toolchains en Linux: `sudo apt install gcc gcc-multilib mingw-w64`.

### Verificación

```bash
file crackme_mul64_linux            # ELF 64-bit
file crackme_mul32_linux            # ELF 32-bit
objdump -d -M intel crackme_mul64_linux | grep -E "\smul\s"
# debe aparecer una línea con "mul    edx"
```

Si ese `objdump` no muestra ningún `mul`, algo cambió en la compilación (por ejemplo, sin `-Os`). Revisa la sección 15.

### Prueba rápida (sin parchear)

```bash
echo "xxx" | ./crackme_mul64_linux
# [1] Multiplicas. Oro: 15
# [2] Multiplicas. Oro: 45
# [3] Multiplicas. Oro: 135
# Solo juntaste 135. No alcanza la meta.

echo "xxxxxxxxxxxxxxxxxxxxxxxx" | ./crackme_mul64_linux     # 24 x
# ...
# [18] Multiplicas. Oro: 1937102445
# [19] DESBORDE: el cofre revienta. GAME OVER.
```

---

## 5. Localizar las instrucciones

### 5.1 Lo que realmente genera gcc (Linux 64-bit, `-Os`)

Fragmento real de `objdump -d -M intel crackme_mul64_linux` (las direcciones pueden variar con tu versión de gcc):

```text
  40111a:  c7 04 24 05 00 00 00     mov    DWORD PTR [rsp],0x5        ; oro = 5
  401126:  c7 44 24 04 03 00 00 00  mov    DWORD PTR [rsp+0x4],0x3    ; mult = 3
  ...
  4011de:  3c 78                    cmp    al,0x78                    ; ¿es 'x'?
  4011e0:  74 0d                    je     4011ef
  4011e2:  48 ff c3                 inc    rbx                        ; i++ (NO es del juego)
  4011e5:  8a 44 1c 07              mov    al,BYTE PTR [rsp+rbx*1+0x7]
  4011e9:  84 c0                    test   al,al
  4011eb:  75 f1                    jne    4011de
  ...
  4011ef:  8b 04 24                 mov    eax,DWORD PTR [rsp]        ; EAX = oro
  4011f2:  8b 54 24 04              mov    edx,DWORD PTR [rsp+0x4]    ; EDX = mult
  4011f6:  f7 e2                    mul    edx                        ; EDX:EAX = EAX * EDX
  4011f8:  70 c8                    jo     4011c2                     ; si OF = 1 -> DESBORDE
  4011fa:  89 04 24                 mov    DWORD PTR [rsp],eax        ; oro = EAX (solo la mitad baja)
  4011fd:  8b 0c 24                 mov    ecx,DWORD PTR [rsp]
  401200:  89 da                    mov    edx,ebx                    ; EDX = i (para el printf)
  ...
  401213:  8b 04 24                 mov    eax,DWORD PTR [rsp]
  401216:  3d ff 5d d0 b2           cmp    eax,0xb2d05dff             ; oro > 2 999 999 999 (es decir, >= META)
  40121b:  76 10                    jbe    40122d                     ; si no llega -> "No alcanza"
```

Cosas que se ven en este listado:

- **`mul edx`** (`f7 e2`) es la multiplicación. Está en `0x4011f6`.
- **`jo`** (`70 c8`) en `0x4011f8` salta al mensaje de desborde.
- **`mov [rsp], eax`** guarda solo `EAX`: la mitad alta (`EDX`) se pierde.
- Con `-Os`, gcc direcciona la pila con `rsp` y guarda el índice del bucle en `rbx` (empieza en 1 y coincide con el número que se imprime entre corchetes). Esto se usa en la ruta 2.
- `oro` está en `[rsp]` y `mult` en `[rsp+4]`.
- El `inc rbx` (`48 ff c3`) es el `i++` del bucle. No tiene nada que ver con `MUL`: no lo toques.

### 5.2 Cómo distinguir cada instrucción

| Qué buscas | Cómo reconocerlo |
|---|---|
| La multiplicación | La única instrucción `mul` del programa: `f7 e2` (en el listado `mul edx`) |
| La comprobación de desborde | La instrucción justo después del `mul`: `jo` (`70 xx`) |
| El guardado del oro | `mov [mem], eax` justo después del `jo` |
| El valor de `mult` | La constante `3` en un `mov dword [...], 3` cerca del inicio de `main` |
| La meta | `cmp eax, 0xb2d05dff` (META − 1 = 2 999 999 999) seguido de `jbe` |

### 5.3 Los campos del ModRM de MUL

`mul edx` ocupa 2 bytes: el opcode `f7` y un byte ModRM (`e2`). El ModRM se divide en tres campos:

```text
ModRM  =  mod(2 bits) | reg(3 bits) | rm(3 bits)

e2     =  11          | 100         | 010
          registro      MUL (/4)      EDX
```

- **`mod = 11`:** el operando es un registro (no memoria).
- **`reg = 100`:** el opcode `f7` es un grupo de instrucciones y este campo decide cuál; `100` (el `/4`) es `MUL`.
- **`rm = 010`:** el registro del operando: `010` es `EDX`.

Cambiando solo `rm` se cambia el registro por el que se multiplica (ruta 2). Cambiando `reg` se cambia la operación (sección 16).

| `rm` | Registro | Byte ModRM de `mul` |
|---|---|---|
| 000 | `eax` | `e0` |
| 001 | `ecx` | `e1` |
| 010 | `edx` | `e2` |
| 011 | `ebx` | `e3` |
| 100 | `esp` | `e4` |
| 101 | `ebp` | `e5` |
| 110 | `esi` | `e6` |
| 111 | `edi` | `e7` |

### 5.4 Búsqueda rápida por bytes

La secuencia `f7 e2 70` (`mul edx` seguido de `jo`) es muy específica. En radare2:

```text
> /x f7e270
```

En x64dbg / x32dbg: Find Pattern (`Ctrl+B`) con `F7 E2 70`.

En el binario de Linux 64-bit aparece una sola vez, en `0x4011f6`. Si tu compilador eligió otro registro (por ejemplo `f7 e1`), busca solo `f7 e? 70`.

### 5.5 Encontrar qué instrucción modifica el oro (con el depurador)

Cuando no sepas cuál es la instrucción, deja que el hardware te la señale: un **watchpoint** (aviso de escritura) sobre la variable `oro`.

```text
gdb -q ./crackme_mul64_linux
(gdb) break puts
(gdb) run
(gdb) finish                       # vuelve a main; rsp ya vale lo de main
(gdb) delete 1                     # quita el breakpoint de puts
(gdb) set $oro = (unsigned *)$rsp  # oro está en [rsp] en este binario
(gdb) watch *$oro
(gdb) continue
Tu plan: x                          # escribes un plan con una x
Old value = 5
New value = 15
0x00000000004011fd in main ()
(gdb) x/i $pc-3
   0x4011fa <main+266>:   mov    %eax,(%rsp)
```

El watchpoint se dispara **después** de la escritura, así que la instrucción que escribió está justo antes de `$pc`. El `mul` está unas instrucciones antes: mira el listado de `objdump` en esa zona.

Para saber dónde está `oro` cuando no es `[rsp]`: es la variable que se inicializa con `5` y que `printf` muestra primero (`Oro: 5`).

### 5.6 Usar la dirección para modificar la instrucción (radare2)

El método es el mismo de las guías anteriores: encontrar la dirección y escribir en ella.

```text
$ cp crackme_mul64_linux crackme_mul64_linux_patched    # trabajar sobre una copia
$ r2 -w ./crackme_mul64_linux_patched
> aaa
> s main
> pdf~mul               # sin espacio entre pdf y ~
0x004011f6      f7e2           mul edx
> pdf~jo
0x004011f8      70c8           jo 0x4011c2
```

Con esas dos direcciones ya puedes escribir:

```text
> wx 9090 @ 0x004011f8            # ruta 1: dos nop sobre el jo
> pd 2 @ 0x004011f6               # comprobar
```

Reglas del método:

- `wa instrucción @ dirección` ensambla y escribe. **Los bytes escritos tienen que ser los mismos que ocupaba la instrucción original**: `wa` te los cuenta (`Written N byte(s)`).
- Un `nop` ocupa 1 byte, y `jo` ocupa 2: hay que escribir dos `nop`. Con `wx 9090 @ dirección` se escriben los dos de una vez; con `wa nop @ dirección` solo uno.
- `wa` **no entiende los nombres de variable** de radare2 (`var_a4h`, `var_4h`...). Si los escribes escribe 1 byte y no cambia nada. Usa siempre la forma real: `[rsp+4]`, `[ebp-0xa0]`.
- Comprueba con `pd 2 @ dirección` y, al salir, con `cmp -l` (sección 7.5).

---

## 6. Las 3 rutas de parcheo

### Ruta 1: quitar la comprobación de desborde

- **Qué se reemplaza:** el salto condicional `jo` (`70 c8`, 2 bytes) por dos `nop` (`90 90`).
- **Por qué se reemplaza:** `jo` es lo único que mata el juego: salta al mensaje de desborde cuando `OF = 1`. Sin ese salto, el programa nunca se entera de que el producto no cabía.
- **Cambio:** `70 c8` → `90 90`.
- **Qué hace:** el `mul` sigue calculando `EDX:EAX`, pero nadie mira la bandera. El código guarda solo `EAX` (la mitad baja), así que el oro queda truncado a 32 bits.
- **Qué ocasiona:** el oro "da la vuelta" en cada desborde (aritmética módulo 2^32). Con 24 `x` el oro termina en 3 398 409 317, que supera la meta.
- **Plan ganador:** 24 veces `x`.

```text
[18] Multiplicas. Oro: 1937102445
[19] Multiplicas. Oro: 1516340039     <- ya desbordó, pero no se detecta
...
[24] Multiplicas. Oro: 3398409317
VICTORIA. FLAG{mul_dragon_hoard}
```

No todos los números de `x` funcionan: el oro cambia de forma irregular al envolver. Con 24 queda por encima de la meta; con 25 o 26 puede quedar por debajo. Es lo normal: es aritmética modular.

### Ruta 2: multiplicar por la posición en vez de por el multiplicador

- **Qué se reemplaza:** el registro del operando de `mul`: `mul edx` (`f7 e2`) por `mul ebx` (`f7 e3`).
- **Por qué se reemplaza:** en este binario `ebx` guarda el índice del bucle (la posición de la letra en el plan, empezando en 1). Cambiar `e2` por `e3` cambia el campo `rm` del ModRM de `edx` a `ebx`.
- **Cambio:** un solo byte: `e2` → `e3`.
- **Qué hace:** la multiplicación pasa a ser `oro = oro × posición`. El `mult` que se cargaba en `edx` ya no se usa.
- **Qué ocasiona:** tú decides por qué número multiplica cada `x`, según dónde la escribas. Se puede llegar a un valor entre 3 000 000 000 y 4 294 967 295 sin desborde (el `jo` sigue activo y no salta).
- **Plan ganador:** `.xxxxxxxxxx....x` (un punto, diez `x` en las posiciones 2 a 11, cuatro puntos y una `x` en la posición 16). El oro es 5 × 2 × 3 × ... × 11 × 16 = 3 193 344 000.

```text
[2] Multiplicas. Oro: 10
[3] Multiplicas. Oro: 30
...
[11] Multiplicas. Oro: 199584000
[16] Multiplicas. Oro: 3193344000
VICTORIA. FLAG{mul_dragon_hoard}
```

Esta ruta **depende del compilador**: tienes que comprobar qué registro guarda el índice en tu binario (ver las secciones 7 a 10).

### Ruta 3: cambiar el valor del multiplicador

- **Qué se reemplaza:** el dato `3` de `mov dword [rsp+4], 3` (el valor inicial de `mult`) por `13` (`0d`).
- **Por qué se reemplaza:** con 3 el oro se salta la meta (sección 1). Con 13 la secuencia 5, 65, 845, ... cae dentro del rango.
- **Cambio:** un byte: `03` → `0d`.
- **Qué hace:** cada `x` multiplica por 13 en vez de por 3.
- **Qué ocasiona:** el oro no desborda y termina por encima de la meta: 5 × 13^8 = 4 078 653 605. Se verifica en la cabecera del juego (`Multiplicador: x13`).
- **Plan ganador:** 8 veces `x`.

```text
[7] Multiplicas. Oro: 313742585
[8] Multiplicas. Oro: 4078653605
VICTORIA. FLAG{mul_dragon_hoard}
```

### Resumen de qué byte tocar

| Ruta | Dirección (Linux 64) | Bytes originales | Bytes nuevos |
|---|---|---|---|
| 1. Quitar el `jo` | `0x4011f8` | `70 c8` | `90 90` |
| 2. `mul edx` por `mul ebx` | `0x4011f7` (segundo byte) | `e2` | `e3` |
| 3. Multiplicador 3 por 13 | `0x40112a` | `03` | `0d` |

### Parches que no sirven

Probados en el binario de Linux 64-bit:

| Parche | Resultado | Por qué no funciona |
|---|---|---|
| `mul edx` por `imul edx` (`f7 e2` por `f7 ea`) | sigue desbordando en el paso 19 | `imul` de un operando es la versión con signo: el primer límite es aún más bajo (2 147 483 647) y 5 × 3^18 (1 937 102 445) apenas cabe. Mismo comportamiento que el original |
| `mul edx` por `mul eax` (`f7 e2` por `f7 e0`) | muere en el paso 4 | multiplica el oro por sí mismo (5, 25, 625, 390 625, ...): crece demasiado deprisa y desborda en el paso 4 |
| `mov [rsp], eax` por `mov [rsp], edx` (`89 04 24` por `89 14 24`) | el oro queda en 0 | guarda la mitad **alta** del producto (`EDX`), que casi siempre es 0. Es la forma más clara de ver que `EDX:EAX` son dos mitades |

---

## 7. Solucionario: Linux 32-bit

| | |
|---|---|
| **Binario** | `crackme_mul32_linux` |
| **Herramienta** | radare2 |
| **Arquitectura** | i386, `esp`/`ebp`, argumentos en pila |

> **Nota de verificación:** en 32-bit gcc genera la misma pareja `mul edx` (`f7 e2`) y `jo` (`70 xx`), con el oro y el multiplicador en `[ebp-0x...]`. Los desplazamientos y las direcciones cambian de una versión de gcc a otra: léelas en tu propio binario con `pdf~mul`.

### 7.1 Localizar las instrucciones y variables

```text
$ cp crackme_mul32_linux crackme_mul32_linux_patched
$ r2 -w ./crackme_mul32_linux_patched
> aaa
> s main
> pdf~mul              # sin espacio entre pdf y ~
> pdf~jo
> pdf~0x3              # busca el 'mov dword [...], 3' del multiplicador
```

Anota tres cosas de tu `pdf` (alrededor del `mul`):

- **`ADDR_JO`**: la dirección de `jo` (2 bytes `70 xx`).
- **`ADDR_MUL`**: la dirección de `mul edx` (2 bytes `f7 e2`). El byte del registro está en `ADDR_MUL + 1`.
- **`ADDR_MULT`**: la dirección del `mov dword [ebp-0x...], 3` que inicializa `mult` (7 o 10 bytes; el valor `3` es el byte que va después del desplazamiento).

Para la ruta 2 necesitas saber qué registro guarda la posición del bucle. Búscalo mirando el `printf` que imprime `[%d] Multiplicas...`: el número `i + 1` es el que se mete en la pila justo antes del `call printf` (en un `push` de ese registro). En un binario de ejemplo era `edi`.

### 7.2 Ruta 1: quitar la comprobación de desborde

Se reemplaza `jo` por dos `nop`. El `mul` calcula el producto pero ya nadie mira `OF`, así que el oro da la vuelta a 32 bits.

```text
> wx 9090 @ ADDR_JO
> pd 2 @ ADDR_JO
```

### 7.3 Ruta 2: multiplicar por la posición

Se reemplaza el registro del operando de `mul` por el que guarda la posición. Solo cambia el segundo byte (el ModRM). Valores: `eax` = `e0`, `ecx` = `e1`, `edx` = `e2`, `ebx` = `e3`, `esi` = `e6`, `edi` = `e7`.

```text
> wx e7 @ ADDR_MUL+1        # si la posición está en edi: mul edi
> pd 1 @ ADDR_MUL
```

Si tu posición está en `ebx`, usa `e3`; en `esi`, `e6`. Comprueba siempre que el `pd 1` muestra `mul <registro>`.

### 7.4 Ruta 3: cambiar el valor del multiplicador

```text
> pd 1 @ ADDR_MULT          # confirmar: mov dword [ebp-0x...], 3
> wx 0d @ ADDR_MULT+N       # N = posición del byte "03" dentro de la instrucción
```

Para evitar contar bytes, usa `wa` con el desplazamiento real que ves en el `pdf` (ejemplo con un desplazamiento de `-0xa0`):

```text
> wa mov dword [ebp-0xa0], 0xd @ ADDR_MULT
INFO: Written 10 byte(s) (mov dword [ebp-0xa0], 0xd) = wx c7856... @ ADDR_MULT
```

El número de bytes que dice `wa` tiene que coincidir con el que tenía la instrucción original.

> Aplica **solo una** ruta por copia del binario. Para probar las tres, haz una copia por ruta (`cp crackme_mul32_linux p1`, `p2`, `p3`).

### 7.5 Guardar y ejecutar

**Guardar.** Como abriste la copia con `-w`, cada `wa`/`wx` ya está escrito en el archivo. Antes de salir comprueba que no quede nada pendiente:

```text
> wc         # lista cambios pendientes; si no lista nada, ya está todo escrito
> wci        # solo si wc listó cambios: los escribe en el archivo
> q          # salir
```

**Comprobar que se guardó.** `cmp -l` imprime una línea por cada byte distinto (posición en decimal desde 1 y valores en octal):

```bash
cmp -l crackme_mul32_linux crackme_mul32_linux_patched
# ruta 1: dos líneas:  <pos> 160 220   y   <pos+1> <xx> 220     (70 -> 90, xx -> 90)
# ruta 2: una línea:   <pos> 342 3<NN>   (e2 -> el ModRM del registro que elegiste; ebx: 343, edi: 347)
# ruta 3: una línea:   <pos> 3 15        (03 -> 0d)
```

Si no sale nada, el parche no se escribió.

**Ejecutar.**

```bash
chmod +x crackme_mul32_linux_patched
echo "xxxxxxxxxxxxxxxxxxxxxxxx" | ./crackme_mul32_linux_patched     # ruta 1 (24 x)
echo ".xxxxxxxxxx....x"         | ./crackme_mul32_linux_patched     # ruta 2
echo "xxxxxxxx"                 | ./crackme_mul32_linux_patched     # ruta 3 (8 x)
# -> VICTORIA. FLAG{mul_dragon_hoard}
```

---

## 8. Solucionario: Linux 64-bit

| | |
|---|---|
| **Binario** | `crackme_mul64_linux` |
| **Herramienta** | radare2 |
| **Arquitectura** | x86-64, pila con `rsp` |

Todas las direcciones de esta sección se verificaron en un binario real compilado con `-Os -fno-inline -no-pie`. Las tuyas pueden variar: confírmalas con `pdf~mul` antes de escribir.

### 8.1 Localizar las instrucciones y variables

```text
$ cp crackme_mul64_linux crackme_mul64_linux_patched
$ r2 -w ./crackme_mul64_linux_patched
> aaa
> s main
> pdf~mul
0x004011f6      f7e2           mul edx
> pdf~jo
0x004011f8      70c8           jo 0x4011c2
```

| Qué | Dirección | Bytes |
|---|---|---|
| `mov dword [rsp+4], 3` (multiplicador) | `0x00401126` | `c7 44 24 04 03 00 00 00` (el `03` está en `0x0040112a`) |
| `mul edx` | `0x004011f6` | `f7 e2` |
| `jo` | `0x004011f8` | `70 c8` |
| `mov [rsp], eax` | `0x004011fa` | `89 04 24` |
| `cmp eax, 0xb2d05dff` | `0x00401216` | `3d ff 5d d0 b2` |
| `inc rbx` (i++, NO tocar) | `0x004011e2` | `48 ff c3` |

El desplazamiento en el archivo es `dirección - 0x400000` (ELF no-PIE; se verifica con `readelf -lW`).

### 8.2 Ruta 1: quitar la comprobación de desborde

Se reemplaza `jo` por dos `nop`: `mul` calcula el producto, pero el desborde ya no detiene el juego y el oro da la vuelta a 32 bits.

```text
> wx 9090 @ 0x004011f8
> pd 3 @ 0x004011f6
            0x004011f6      f7e2           mul edx
            0x004011f8      90             nop
            0x004011f9      90             nop
```

Plan ganador: 24 veces `x`.

### 8.3 Ruta 2: multiplicar por la posición

Se reemplaza `mul edx` por `mul ebx`. En este binario `ebx` guarda la posición de la letra (empieza en 1). Cambia un solo byte: el ModRM, de `e2` a `e3`.

```text
> wa mul ebx @ 0x004011f6
INFO: Written 2 byte(s) (mul ebx) = wx f7e3 @ 0x004011f6
> pd 1 @ 0x004011f6
            0x004011f6      f7e3           mul ebx
```

Plan ganador: `.xxxxxxxxxx....x`.

### 8.4 Ruta 3: cambiar el valor del multiplicador

Se reemplaza el `3` de `mov dword [rsp+4], 3` por `13`. Hay que escribir la instrucción completa (8 bytes) para que `wa` no cambie el tamaño.

```text
> wa mov dword [rsp+4], 0xd @ 0x00401126
INFO: Written 8 byte(s) (mov dword [rsp+4], 0xd) = wx c74424040d000000 @ 0x00401126
> pd 1 @ 0x00401126
            0x00401126      c74424040d..   mov dword [rsp + 4], 0xd
```

Alternativa de un byte: `wx 0d @ 0x0040112a`. Plan ganador: 8 veces `x`.

> Aplica **solo una** ruta por copia del binario.

### 8.5 Guardar y ejecutar

**Guardar.**

```text
> wc         # lista cambios pendientes; si no lista nada, ya está todo escrito
> wci        # solo si wc listó cambios
> q
```

**Comprobar que se guardó.** Resultados reales de `cmp -l`:

```bash
cmp -l crackme_mul64_linux crackme_mul64_linux_patched
# ruta 1:   4601 160 220
#           4602 310 220           (70 -> 90 y c8 -> 90)
# ruta 2:   4600 342 343           (e2 -> e3)
# ruta 3:   4395   3  15           (03 -> 0d)
```

**Ejecutar.**

```bash
chmod +x crackme_mul64_linux_patched
echo "xxxxxxxxxxxxxxxxxxxxxxxx" | ./crackme_mul64_linux_patched     # ruta 1
echo ".xxxxxxxxxx....x"         | ./crackme_mul64_linux_patched     # ruta 2
echo "xxxxxxxx"                 | ./crackme_mul64_linux_patched     # ruta 3
# -> VICTORIA. FLAG{mul_dragon_hoard}
```

---

## 9. Solucionario: Windows 32-bit

| | |
|---|---|
| **Binario** | `crackme_mul32.exe` |
| **Herramienta** | x32dbg |
| **Estado** | por confirmar (no se pudo compilar ni ejecutar en este entorno) |

### 9.1 Abrir e ir a `main`

1. Abre `crackme_mul32.exe` en x32dbg. Se detiene en el punto de entrada del sistema.
2. Pulsa `F9` una vez para llegar al punto de entrada del programa (o ve directamente a `main` buscando la cadena `BOVEDA DEL DRAGON`: clic derecho en el desensamblado, Search for, Current Module, String references).
3. Haz doble clic en esa cadena: te lleva al código de `main`.

### 9.2 Localizar las instrucciones

- `Ctrl+F` y busca `mul`, o usa la búsqueda binaria (**Find Pattern**, `Ctrl+B`) con `F7 E2 70`.
- Debes ver `mul edx` seguido de `jo`. Si el registro es otro (`F7 E1`, `F7 E3`...), cambia el patrón a `F7 E? 70`.
- El multiplicador: busca `mov dword ptr [...], 3` cerca del inicio de `main`.
- Recuerda: el `inc` del bucle (el `i++`) no tiene nada que ver con `MUL`.

### 9.3 Ruta 1: quitar la comprobación de desborde

Se reemplaza `jo` por dos `nop`: el desborde ya no detiene el juego y el oro da la vuelta a 32 bits.

1. Selecciona la línea `jo ...` y pulsa `Espacio` (Assemble).
2. Escribe `nop` y Enter. El depurador rellena con `nop` los bytes que sobran (opción "Fill with NOPs", activa por defecto), así que `jo` (2 bytes) queda como `nop` `nop`.
3. Comprueba en el desensamblado que no queda ningún byte suelto del `jo` original.

Plan ganador: 24 veces `x`.

### 9.4 Ruta 2: multiplicar por la posición

Se reemplaza el registro de `mul edx` por el registro que guarda la posición (tabla de la sección 5.3).

1. Selecciona `mul edx`, `Espacio`.
2. Escribe `mul <registro>` (`mul ebx`, `mul esi` o `mul edi`, el que guarde la posición en tu binario).

Para saber el registro: mira qué registro se mete en la pila (`push`) como argumento `[%d]` del `printf` de "Multiplicas". Plan ganador: `.xxxxxxxxxx....x`.

### 9.5 Ruta 3: cambiar el valor del multiplicador

1. Selecciona el `mov dword ptr [...], 3` del multiplicador y pulsa `Espacio`.
2. Escribe `mov dword ptr [<misma dirección>], 0xD` (copia la dirección que ya tenía).

Plan ganador: 8 veces `x`.

### 9.6 Ejecutar y guardar

- Prueba con `F9` y escribiendo el plan en la consola del programa.
- Para guardar: `Ctrl+P` (ventana Patches), **Patch File**, elige un nombre nuevo (por ejemplo `crackme_mul32_patched.exe`). El original queda intacto.
- Comprueba con `cmp -l crackme_mul32.exe crackme_mul32_patched.exe` (en Linux, o con Wine/Git Bash en Windows): debe haber una línea por cada byte cambiado.

---

## 10. Solucionario: Windows 64-bit

| | |
|---|---|
| **Binario** | `crackme_mul64.exe` |
| **Herramienta** | x64dbg |
| **Estado** | por confirmar (no se pudo compilar ni ejecutar en este entorno) |

### 10.1 Abrir e ir a `main`

Igual que en Windows 32-bit, pero con x64dbg: abre el `.exe`, `F9` hasta el punto de entrada del programa y busca la cadena `BOVEDA DEL DRAGON` en las referencias de cadenas.

### 10.2 Localizar las instrucciones

- Find Pattern (`Ctrl+B`) con `F7 E2 70`.
- En 64-bit gcc usa el mismo `mul edx` (`f7 e2`) que en Linux: el prefijo `REX` solo hace falta para registros de 64 bits.
- El multiplicador: `mov dword ptr [rsp+4], 3` en la zona de inicialización de `main`.

### 10.3 Ruta 1: quitar la comprobación de desborde

Se reemplaza `jo` por dos `nop`. Selecciona `jo ...`, `Espacio`, escribe `nop`, Enter; repite en la siguiente línea si queda un byte sin sustituir. Plan: 24 veces `x`.

### 10.4 Ruta 2: multiplicar por la posición

Se reemplaza el registro de `mul edx`: `Espacio` y escribe `mul ebx`. En 64-bit el índice del bucle suele estar en `ebx` (como en Linux), pero compruébalo mirando qué registro se pasa como argumento del `printf` que imprime `[%d]`. Plan: `.xxxxxxxxxx....x`.

### 10.5 Ruta 3: cambiar el valor del multiplicador

Selecciona el `mov dword ptr [rsp+4], 3`, `Espacio`, escribe `mov dword ptr [rsp+4], 0xD`. Plan: 8 veces `x`.

### 10.6 Ejecutar y guardar

Igual que en Windows 32-bit: `F9` para ejecutar y `Ctrl+P` → Patch File para guardar en un archivo nuevo.

---

## 11. Parchear sin debugger (opcional)

Si no tienes radare2 ni depurador, puedes parchear el archivo con un script de Python. Este ejemplo es para el binario **Linux 64-bit**. Antes de escribir comprueba que los bytes originales son los esperados (el `assert`): si no lo son, el script se detiene y no toca nada.

```python
#!/usr/bin/env python3
import shutil, sys

SRC = "crackme_mul64_linux"

# (nombre, [(offset_en_archivo, byte_original, byte_nuevo), ...])
RUTAS = {
    "ruta1": [(0x11f8, 0x70, 0x90), (0x11f9, 0xc8, 0x90)],   # jo -> nop nop
    "ruta2": [(0x11f7, 0xe2, 0xe3)],                          # mul edx -> mul ebx
    "ruta3": [(0x112a, 0x03, 0x0d)],                          # multiplicador 3 -> 13
}

ruta = sys.argv[1]
dst = f"{SRC}_{ruta}"
shutil.copy(SRC, dst)
data = bytearray(open(dst, "rb").read())
for off, viejo, nuevo in RUTAS[ruta]:
    assert data[off] == viejo, f"offset {off:#x}: esperaba {viejo:#x}, hay {data[off]:#x}"
    data[off] = nuevo
open(dst, "wb").write(data)
print("OK:", dst)
```

```bash
python3 parchea.py ruta1
chmod +x crackme_mul64_linux_ruta1
echo "xxxxxxxxxxxxxxxxxxxxxxxx" | ./crackme_mul64_linux_ruta1
```

Los offsets son `dirección - 0x400000`. Para otro binario, calcula los tuyos con `pdf~mul` y `readelf -lW`.

---

## 12. Tabla comparativa de los 4 casos

| Aspecto | Linux 32 | Linux 64 | Windows 32 | Windows 64 |
|---|---|---|---|---|
| **Formato** | ELF32 | ELF64 | PE32 | PE32+ |
| **Debugger** | r2 / gdb | r2 / gdb | x32dbg | x64dbg |
| **La multiplicación** | `f7 e2` (`mul edx`, comprobado) | `f7 e2` (verificado) | por confirmar | `f7 e2` (esperado) |
| **La comprobación** | `70 xx` (`jo`) | `70 c8` (verificado) | por confirmar | `70 xx` (esperado) |
| **Parche 1 (quitar `jo`)** | `70 xx` → `90 90` | `70 c8` → `90 90` | igual que Linux 32 | igual que Linux 64 |
| **Parche 2 (`mul edx` por `mul ebx`)** | ModRM `e2` → registro del índice | `e2` → `e3` | igual que Linux 32 | igual que Linux 64 |
| **Parche 3 (multiplicador 13)** | `03` → `0d` en el `mov` | `03` → `0d` (+1: `0x40112a`) | igual que Linux 32 | igual que Linux 64 |

Los datos de **Linux 64** están verificados con ejecuciones reales. En **Linux 32** solo se verificó el patrón de instrucciones. Las columnas de Windows son lo esperado según cómo codifica x86 estas instrucciones (sección 16); confírmalo con tu `objdump` o tu depurador.

**Lo que NO cambia:** la secuencia cargar, `mul`, `jo`, guardar, y la lógica de cada ruta.

**Lo que SÍ cambia:** las direcciones y los desplazamientos de las variables, el registro que guarda el índice del bucle (importante para la ruta 2) y el depurador.

---

## 13. Verificación cruzada

Después de parchear, ejecuta el binario con el plan correspondiente y comprueba el resultado esperado:

| Binario | Plan | Resultado esperado |
|---|---|---|
| original | `xxx` | `Solo juntaste 135. No alcanza la meta.` |
| original | 24 veces `x` | `[19] DESBORDE: el cofre revienta. GAME OVER.` |
| ruta 1 | 24 veces `x` | `[24] Multiplicas. Oro: 3398409317` y `VICTORIA` |
| ruta 2 | `.xxxxxxxxxx....x` | `[16] Multiplicas. Oro: 3193344000` y `VICTORIA` |
| ruta 3 | 8 veces `x` | `[8] Multiplicas. Oro: 4078653605` y `VICTORIA` |

Y estas dos comprobaciones sobre el binario:

```bash
cmp -l original parcheado        # una línea por cada byte cambiado (ruta 1: dos líneas)
objdump -d -M intel parcheado | grep -A2 "mul "   # ver cómo quedó
```

---

## 14. Ejercicios para practicar

1. **Calcula el plan de la ruta 1.** Dado `oro = 5 × 3^n mod 2^32`, ¿para qué valores de `n` entre 1 y 60 el resultado supera 3 000 000 000? *Respuesta:* 24, 30, 34, 36, 40 y 48 (se calcula con un bucle de Python).
2. **Otra posición para la ruta 2.** Encuentra un plan distinto que también gane con `mul ebx`. *Pista:* el producto de las posiciones debe estar entre 600 000 000 y 858 993 459 (5 × producto entre 3 000 000 000 y 4 294 967 295).
3. **Otro multiplicador para la ruta 3.** Usa un script para encontrar los valores de `mult` entre 2 y 40 con los que algún 5 × mult^n cae dentro del rango. *Respuesta:* 13, 18 y 30.
4. **Quita el `mul`.** Cambia `mul edx` (`f7 e2`) por `add eax, edx` (`01 d0`) y prueba. ¿Gana? *Respuesta:* no: el oro crece de 3 en 3 (5, 8, 11, ...), nunca alcanza la meta con un plan de menos de 128 letras.
5. **Ve las dos mitades.** Con el parche `mov [rsp], edx` (`89 04 24` → `89 14 24`), ¿qué oro se imprime y por qué? *Respuesta:* 0, porque `EDX` es la mitad alta de 5 × 3 = 15.
6. **Cambia la operación con el campo `reg`.** `f7 e2` es `mul edx`. ¿Qué es `f7 f2`? *Respuesta:* `div edx` (campo `reg = 110`). Pruébalo: el programa termina con `Floating point exception` (`SIGFPE`, código de salida 136), porque `div` divide `EDX:EAX` entre `EDX` y el cociente no cabe en 32 bits.

---

## 15. Troubleshooting

| Problema | Causa | Solución |
|---|---|---|
| No aparece ningún `mul` en el desensamblado | Compilaste sin `-Os`, o con otro compilador que usa `imul` | Recompila con el comando de la sección 4 y mira con `objdump -d -M intel | grep mul` |
| Veo `imul` en vez de `mul` | El `*` normal de C usa `imul`; solo `__builtin_mul_overflow` o un producto de 64 bits fuerza `mul` | Comprueba que el código tiene `__builtin_mul_overflow` |
| Veo `seto`/`setc` en vez de `jo` | Tu versión de gcc guarda la bandera en un registro y compara después | Busca el `test`/`jne` que sigue al `seto`. Parchea ese salto (mismo efecto que quitar `jo`) |
| `pdf ~mul` da `Unknown fkey` | Espacio entre `pdf` y `~` | Escribe `pdf~mul` pegado |
| `wa` escribió 1 byte y no cambió nada | Usaste un nombre de variable (`var_...`) en la instrucción | Escribe el desplazamiento real (`[rsp+4]`, `[ebp-0xa0]`) |
| Mi parche de la ruta 1 no gana | Probaste una cantidad de `x` que da un valor bajo al envolver | Usa 24 (con 5 × 3^n módulo 2^32: 24, 30, 34, 36, 40, 48) |
| Mi parche de la ruta 2 muere en seguida | El registro no es el que guarda la posición en tu binario | Revisa qué registro se pasa como argumento del `printf` de "Multiplicas" y usa su ModRM (tabla de 5.3) |
| `cmp -l` no muestra nada | El parche no se escribió | Repite con `wx`/`wa` y comprueba con `wc`/`wci` antes de `q` |
| "formato de ejecutable incorrecto" | Ejecutas un binario de otra arquitectura | Usa `file` y ejecuta el de tu sistema (Linux 64 en Linux 64; los `.exe` con Wine o en Windows) |

---

## 16. Encodings de MUL y de las instrucciones cercanas

### El grupo de opcodes `f7`

`MUL` no tiene un opcode propio: forma parte del grupo `f7 /n`, donde el campo `reg` (`/n`) del ModRM decide la operación. Con registros de 32 bits:

| `/n` | Operación | Ejemplo con `edx` (`rm = 010`) | Bytes |
|---|---|---|---|
| `/0` | `test r/m32, imm32` | `test edx, imm32` | `f7 c2 ...` |
| `/2` | `not` | `not edx` | `f7 d2` |
| `/3` | `neg` | `neg edx` | `f7 da` |
| `/4` | **`mul`** (sin signo) | `mul edx` | `f7 e2` |
| `/5` | `imul` (un operando, con signo) | `imul edx` | `f7 ea` |
| `/6` | `div` (sin signo) | `div edx` | `f7 f2` |
| `/7` | `idiv` (con signo) | `idiv edx` | `f7 fa` |

El ModRM es `11 | reg | rm`: con `mod = 11` y `reg = 100`, el byte vale `0xe0 + rm`.

### `mul` según el registro

| Instrucción | Bytes |
|---|---|
| `mul eax` | `f7 e0` |
| `mul ecx` | `f7 e1` |
| `mul edx` | `f7 e2` |
| `mul ebx` | `f7 e3` |
| `mul esi` | `f7 e6` |
| `mul edi` | `f7 e7` |
| `mul cl` (8 bits) | `f6 e1` |
| `mul cx` (16 bits) | `66 f7 e1` |

El tamaño del operando se decide con el opcode: `f6` para 8 bits, `f7` para 16 y 32 bits (con el prefijo `66` para 16).

### Memoria como operando

`mul dword ptr [rsp+4]` también existe: `mod` cambia a `01` (con desplazamiento de 1 byte) y `rm = 100` indica que sigue un byte SIB. Por eso `mul` también se puede aplicar a una variable sin cargarla antes en un registro.

### Los saltos y `nop` de esta guía

| Instrucción | Bytes | Nota |
|---|---|---|
| `jo rel8` | `70 xx` | 2 bytes: salta si `OF = 1` |
| `jno rel8` | `71 xx` | salta si `OF = 0` |
| `jc` / `jb rel8` | `72 xx` | salta si `CF = 1` |
| `nop` | `90` | 1 byte |
| `jo rel32` | `0f 80 xx xx xx xx` | forma larga (6 bytes) |

Para anular un salto corto de 2 bytes se escriben **dos** `nop` (`90 90`). Con `mul`, `CF` y `OF` valen lo mismo, así que `jo` y `jc` hacen lo mismo aquí.

### Resumen de los parches de esta guía

| Parche | Bytes |
|---|---|
| `jo` → `nop nop` | `70 c8` → `90 90` |
| `mul edx` → `mul ebx` | `f7 e2` → `f7 e3` |
| `mov dword [rsp+4], 3` → `mov dword [rsp+4], 13` | `c7 44 24 04 03 00 00 00` → `c7 44 24 04 0d 00 00 00` |
| `mul edx` → `imul edx` (no funciona) | `f7 e2` → `f7 ea` |
| `mul edx` → `mul eax` (no funciona) | `f7 e2` → `f7 e0` |
| `mov [rsp], eax` → `mov [rsp], edx` (no funciona) | `89 04 24` → `89 14 24` |