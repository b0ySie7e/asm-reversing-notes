# Crackme Boss Fight: parcheo de INC y DEC

> **Aviso:** todo esto es para aprendizaje, CTF, laboratorio propio o investigación autorizada.
>
> **Temática:** un minijuego de consola escrito en **C puro**. Tienes 3 puntos de vida, un jefe tiene 20 y solo cuentas con 2 pociones. Jugando limpio es **imposible** ganar. Tu misión: encontrar las instrucciones `INC` y `DEC` que manejan las vidas y parchear **una sola** para ganar.
>
> **Objetivo del parcheo:** modificar **una sola instrucción** `INC` o `DEC`, sin tocar ninguna comparación ni salto. Se presentan 3 parches típicos, todos de **1 byte**.
>
> **Targets:** Linux 32/64 y Windows 32/64.
>
> **Herramientas:** `gcc`, MinGW-w64, `objdump`, `gdb`, `radare2`, `x32dbg`, `x64dbg`.

---

## Índice

1. [El código fuente](#1-el-código-fuente)
2. [Lógica del reto](#2-lógica-del-reto)
3. [INC y DEC en un juego](#3-inc-y-dec-en-un-juego)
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
16. [Encodings de INC/DEC](#16-encodings-de-incdec)

---

## 1. El código fuente

Guárdalo como `crackme_incdec.c`. Es C normal, sin ensamblador:

```c
#include <stdio.h>
#include <string.h>

int main(void) {
    char buf[128] = {0};
    volatile int hp      = 3;    
    volatile int boss    = 20;  
    volatile int potions = 2;    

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
            boss--;                       
            printf("[%d] Atacas. Jefe: %d\n", i + 1, boss);
            if (boss <= 0) break;
            hp--;                        
            printf("[%d] El jefe contraataca. Tu HP: %d\n", i + 1, hp);
        } else if (c == 'p') {
            if (potions > 0) {
                hp++; 
                potions--;                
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
```

**Cómo se juega:** escribes un plan en una sola línea. Cada carácter es un turno: `a` ataca, `p` bebe una poción y cualquier otro carácter se ignora.

**Por qué es imposible ganar sin parchear:** para matar al jefe hacen falta 20 ataques. Los primeros 19 provocan un contraataque (el último mata al jefe antes de que pueda responder), así que te cuestan 19 de vida. Tu reserva total es 3 de vida más 2 pociones, es decir, 5. No hay forma de sobrevivir. Se comprobó con un modelo del juego probando todas las combinaciones de hasta 12 turnos, y el razonamiento vale para cualquier longitud.

**Por qué se compila con `-Os`:** en C, `boss--` y `hp++` no dicen qué instrucción usar. Con `-O0`, gcc genera `sub`/`add` (se comprobó: el `i++` del `for` sale como `add ..., 1`). Con `-Os` (optimizar el tamaño) gcc prefiere `inc` y `dec`, que ocupan menos bytes que `add reg, 1` y `sub reg, 1`. Por eso la sección 4 compila con `-Os`: no cambia el código, solo hace que el compilador elija las instrucciones que queremos estudiar.

**Por qué `volatile`:** obliga a que `hp`, `boss` y `potions` se **lean y escriban en la memoria en cada operación**. Sin él, el compilador podría mantenerlas en registros o calcular el resultado en tiempo de compilación, y las instrucciones `INC`/`DEC` no aparecerían donde las buscamos. Con `volatile`, cada `boss--` se convierte en tres instrucciones: **cargar** el valor, **operar** (`dec`) y **guardar** el resultado.

---

## 2. Lógica del reto

El programa tiene **cuatro** operaciones del juego, más el contador del bucle:

| Operación en C | Qué hace en el juego | Variable |
|---|---|---|
| `boss--` | Tu ataque baja la vida del jefe | `boss` |
| `hp--` | El contraataque te baja la vida | `hp` |
| `hp++` | La poción te cura | `hp` |
| `potions--` | Gastas una poción | `potions` |

Reglas del juego:

- Atacar (`a`): `boss--`. Si `boss <= 0` el jefe cae y el bucle termina. Si no, contraataca: `hp--`.
- Poción (`p`): si quedan, `hp++` y `potions--`. Si no, no pasa nada.
- Tras cada turno, si `hp <= 0` mueres (**GAME OVER**).
- Al terminar el plan, si `boss <= 0` → **VICTORIA** y aparece la flag. Si no, derrota.

Las comparaciones (`boss <= 0`, `potions > 0`, `hp <= 0`) son `test` más un salto condicional. No hace falta tocarlas: basta con modificar uno de los `INC`/`DEC`.

### Las 3 formas de romperlo (todas de 1 byte)

| # | Qué se reemplaza | Por qué se reemplaza | Qué hace | Qué ocasiona |
|:---:|---|---|---|---|
| 1 | El `dec eax` (`ff c8`) del contraataque | `inc eax` (`ff c0`) | En cada contraataque, en vez de restar 1 a `hp`, le suma 1 | La vida sube con cada contraataque y nunca llega a 0. Puedes atacar las 20 veces que hacen falta |
| 2 | El `dec eax` (`ff c8`) de las pociones | `inc eax` (`ff c0`) | Al beber una poción, en vez de restar 1 a `potions`, le suma 1 | El contador de pociones sube en vez de bajar y nunca llega a 0. Puedes beber tantas pociones como quieras |
| 3 | El `dec eax` (`ff c8`) del contraataque | `dec ecx` (`ff c9`) | El `dec` se hace sobre `ecx` y no sobre `eax`, así que lo que se guarda en `hp` es el valor de antes | `hp` no cambia con los contraataques. No mueres y puedes atacar las 20 veces |

Hay parches que **no** sirven, por ejemplo cambiar el `DEC` de tu ataque por `INC` (el jefe se curaría con cada golpe). Se explica en la sección 6.

### Traza de ejemplo

Resultado de cada variante con distintos planes (`V` = victoria, `D` = derrota o muerte). Verificado compilando con `-Os` y parcheando la versión Linux 64-bit.

| Plan | Original | Ruta 1 | Ruta 2 | Ruta 3 | `dec boss` → `inc boss` (no sirve) |
|---|:---:|:---:|:---:|:---:|:---:|
| *(vacío)* | D | D | D | D | D |
| `ppp` | D | D | D | D | D |
| `aaaaa` (5 ataques) | D | D | D | D | D |
| `a` × 10 | D | D | D | D | D |
| `a` × 19 | D | D | D | D | D |
| `a` × 20 | D | V | D | V | D |
| `ap` × 20 (40 turnos) | D | V | V | V | D |

---

## 3. INC y DEC en un juego

Los videojuegos guardan vida, munición, dinero o puntos como **números en memoria**, y casi siempre los cambian con `INC` y `DEC` (o `ADD`/`SUB`). Por eso, para cambiar cómo se modifica un valor del juego, el procedimiento habitual es:

1. Encontrar la dirección donde está el número (la vida, por ejemplo).
2. Averiguar **qué instrucción escribe** en esa dirección.
3. Cambiar esa instrucción (de `DEC` a `INC`, o a `NOP`) para que el valor no baje.

Repaso de lo que importa para este reto:

- **`INC`** suma 1 al operando y **`DEC`** resta 1. Tienen **un solo operando** y el 1 va implícito. Es el "contador de personas" de la puerta: `+1` o `-1`.
- Con un registro (`inc eax`) operan sobre el registro. Con memoria (`inc dword ptr [mem]`) cambian el dato directamente en la RAM.
- Modifican `ZF`, `SF` y `OF`, pero **no tocan `CF`**.

| Bandera | ¿La modifican INC/DEC? |
|---|:---:|
| `ZF` (cero) | Sí |
| `SF` (signo) | Sí |
| `OF` (desbordamiento con signo) | Sí |
| `CF` (acarreo) | **No** |

En este juego las banderas que deja `INC`/`DEC` no se usan: antes de cada comparación el programa vuelve a **leer** la variable (`mov eax, [hp]`) y hace `test eax, eax`.

**El patrón cargar, operar, guardar.** Como las variables son `volatile`, cada operación del juego genera tres instrucciones:

```asm
mov  eax, DWORD PTR [hp]       ; cargar
dec  eax                       ; operar   <-- la que parcheamos
mov  DWORD PTR [hp], eax       ; guardar
```

Esto tiene dos consecuencias para los parches: (1) el `INC`/`DEC` es una instrucción de **registro** y mide solo **2 bytes** (`ff c0` o `ff c8`); (2) como el resultado solo se guarda si la instrucción de después lo guarda, cambiar el **registro** sobre el que opera el `dec` hace que el resultado se pierda (ruta 3).

- **Variables con signo:** `hp`, `boss` y `potions` son `int` y pueden quedar negativas. Las comparaciones `<= 0` lo tratan bien.

---

## 4. Compilación de los 4 binarios

```bash
# ─── Linux 64-bit (ELF64) ─────────────────────────────
gcc -Os -fno-inline -no-pie -o crackme_incdec64_linux crackme_incdec.c

# ─── Linux 32-bit (ELF32) ─────────────────────────────
gcc -m32 -Os -fno-inline -no-pie -o crackme_incdec32_linux crackme_incdec.c

# ─── Windows 64-bit (PE32+) ───────────────────────────
x86_64-w64-mingw32-gcc -Os -fno-inline -static -no-pie -o crackme_incdec64.exe crackme_incdec.c

# ─── Windows 32-bit (PE32) ────────────────────────────
i686-w64-mingw32-gcc -Os -fno-inline -static -no-pie -o crackme_incdec32.exe crackme_incdec.c
```

Si te faltan toolchains en Linux: `sudo apt install gcc gcc-multilib mingw-w64`.

La diferencia con las guías anteriores es `-Os` en lugar de `-O0`. Si compilas con `-O0`, gcc usa `add`/`sub` y **no encontrarás ningún `inc`/`dec`** del juego.

### Verificación

```bash
file crackme_incdec*
```

Salida esperada:

```text
crackme_incdec32.exe:   PE32 executable (console) Intel 80386, for MS Windows
crackme_incdec64.exe:   PE32+ executable (console) x86-64, for MS Windows
crackme_incdec32_linux: ELF 32-bit LSB executable, Intel 80386, ...
crackme_incdec64_linux: ELF 64-bit LSB executable, x86-64, ...
```

Los `.exe` solo se ejecutan en Windows o con Wine (`wine crackme_incdec64.exe`). En Linux, ejecutarlos directamente da `formato de ejecutable incorrecto`.

### Prueba rápida (sin parchear)

```bash
echo "aaaaa" | ./crackme_incdec64_linux    # → Has muerto. GAME OVER.
echo "ppp"   | ./crackme_incdec64_linux    # → El jefe sigue en pie (20). Derrota.
echo "ap"    | ./crackme_incdec64_linux    # → El jefe sigue en pie (19). Derrota.
```

---

## 5. Localizar las instrucciones

Vuelca `main` y localiza las instrucciones:

```bash
objdump -d -M intel crackme_incdec64_linux | sed -n '/<main>:/,/^$/p'
```

### 5.1 Lo que realmente genera gcc (Linux 64-bit, `-Os`)

Fragmento real del desensamblado (las direcciones pueden variar según tu versión de gcc; las líneas `...` son código que no se muestra):

```asm
; --- inicialización de las variables ---
40111c:  c7 44 24 0c 03 ..     mov    DWORD PTR [rsp+0xc],0x3       ; hp = 3
401129:  c7 44 24 10 14 ..     mov    DWORD PTR [rsp+0x10],0x14     ; boss = 20
401131:  c7 44 24 14 02 ..     mov    DWORD PTR [rsp+0x14],0x2      ; potions = 2

; --- if (c == 'a') ---
4011d7:  3c 61                 cmp    al,0x61                       ; 'a'
4011d9:  0f 85 87 00 00 00     jne    401266
4011df:  8b 44 24 10          mov    eax,DWORD PTR [rsp+0x10]      ; carga boss
...
4011f1:  ff c8                 dec    eax                           ; <-- DEC del ataque (boss)
4011f3:  89 44 24 10          mov    DWORD PTR [rsp+0x10],eax      ; guarda boss
...
401206:  85 c0                 test   eax,eax
401208:  7e 44                 jle    40124e                        ; si boss <= 0, sale del bucle
40120a:  8b 44 24 0c          mov    eax,DWORD PTR [rsp+0xc]       ; carga hp
...
40121c:  ff c8                 dec    eax                           ; <-- DEC del contraataque (hp)
40121e:  89 44 24 0c          mov    DWORD PTR [rsp+0xc],eax       ; guarda hp
...
401231:  48 ff c3             inc    rbx                           ; i++ del for (NO es del juego)

; --- else if (c == 'p') ---
401266:  3c 70                 cmp    al,0x70                       ; 'p'
401270:  85 c0                 test   eax,eax
401272:  7e 32                 jle    4012a6                        ; si potions <= 0, no bebe
401274:  8b 44 24 0c          mov    eax,DWORD PTR [rsp+0xc]       ; carga hp
...
401284:  ff c0                 inc    eax                           ; <-- INC de la pocion (hp)
401286:  89 44 24 0c          mov    DWORD PTR [rsp+0xc],eax       ; guarda hp
40128a:  8b 44 24 14          mov    eax,DWORD PTR [rsp+0x14]      ; carga potions
40128e:  ff c8                 dec    eax                           ; <-- DEC de la pocion (potions)
401290:  89 44 24 14          mov    DWORD PTR [rsp+0x14],eax      ; guarda potions
```

Mapa de variables (de este binario de ejemplo):

| Variable | Posición | Valor inicial |
|---|---|:---:|
| `hp` | `rsp+0xc` | 3 |
| `boss` | `rsp+0x10` | 20 (`0x14`) |
| `potions` | `rsp+0x14` | 2 |
| `buf` | `rsp+0x18` | |
| `i` | registro `rbx` | |
| `c` | registro `al` | |

Observaciones:

- Con `-Os`, gcc direcciona la pila con `rsp` (no con `rbp`) y guarda `i` y `c` en registros. Las tres variables del juego siguen en memoria por culpa de `volatile`.
- Los **valores iniciales** (3, `0x14`, 2) delatan qué variable es cuál.
- Las cuatro instrucciones del juego son **`dec eax`** (`ff c8`) o **`inc eax`** (`ff c0`), cada una entre su **carga** (`mov eax, [..]`) y su **guardado** (`mov [..], eax`).
- Si tu compilador coloca las variables en otro sitio, lo único que cambia son los desplazamientos. Busca por patrón: carga, `dec`/`inc`, guardado.

### 5.2 Cómo distinguir cada instrucción

| Instrucción | Variable | Contexto | Bytes (en el ejemplo) |
|---|---|---|---|
| `dec eax` del ataque | `boss` | Tras `cmp al,0x61` (`'a'`). Carga y guarda `[rsp+0x10]` | `ff c8` |
| `dec eax` del contraataque | `hp` | Tras el `test`/`jle` de `boss <= 0`. Carga y guarda `[rsp+0xc]` | `ff c8` |
| `inc eax` de la poción | `hp` | Tras `cmp al,0x70` (`'p'`) y `potions > 0`. Carga y guarda `[rsp+0xc]` | `ff c0` |
| `dec eax` de la poción | `potions` | Justo después del `inc` de la poción. Carga y guarda `[rsp+0x14]` | `ff c8` |

Los tres `dec eax` son **idénticos** (`ff c8`): lo único que los distingue es la variable que cargan y guardan alrededor. Mira siempre el `mov eax, [..]` anterior y el `mov [..], eax` posterior.

Trampa: el `inc rbx` (`48 ff c3`) es el `i++` del `for`. **No** es ninguna de las instrucciones del juego. Si lo tocas, el bucle recorre el plan de otra forma.

### 5.3 Diferencia visual clave

| Instrucción | Opcode | ModRM | Significado |
|---|:---:|:---:|---|
| `inc eax` | `ff` | `c0` | mod=11 (registro), reg=000 (INC), rm=000 (eax) |
| `dec eax` | `ff` | `c8` | mod=11 (registro), reg=001 (DEC), rm=000 (eax) |
| `dec ecx` | `ff` | `c9` | mod=11 (registro), reg=001 (DEC), rm=001 (ecx) |

- El campo **`reg`** decide la operación (INC o DEC). Cambiarlo es la ruta 1 y la 2 (`c8` → `c0`).
- El campo **`rm`** decide el registro. Cambiarlo es la ruta 3 (`c8` → `c9`: de `eax` a `ecx`).

### 5.4 Búsqueda rápida por bytes

- **radare2:** `/x ffc8` (DEC de `eax`) y `/x ffc0` (INC de `eax`). Descarta las coincidencias que no estén en `main` o que no estén rodeadas de `mov eax, [..]` y `mov [..], eax`.
- **x64dbg / x32dbg:** **Find Pattern** (`Ctrl+B`) en el desensamblador con `FF C8` o `FF C0`.
- **objdump:** `objdump -d -M intel BINARIO | grep -E "(inc|dec) +(eax|rbx)"`.

### 5.5 Encontrar qué instrucción modifica la vida (con el depurador)

En vez de leer todo el desensamblado, puedes preguntarle al depurador **quién escribe en la variable `hp`**. Con gdb se hace con un *watchpoint*:

```text
$ gdb ./crackme_incdec64_linux
(gdb) set disassembly-flavor intel
(gdb) break fgets
(gdb) run <<< "a"                      # el programa recibe "a" como plan
(gdb) finish                           # vuelve a main; ahora $rsp es el de main
(gdb) set $hp = (int *)($rsp+0xc)      # dirección de hp (sale de objdump o de afv)
(gdb) watch *$hp
(gdb) continue                         # para justo después de que se escribe hp
(gdb) x/2i $pc-6                       # las dos instrucciones que acaban de ejecutarse
   0x40121c <main+300>:   dec    eax
   0x40121e <main+302>:   mov    DWORD PTR [rsp+0xc],eax
```

- El watchpoint salta justo **después** del `mov [rsp+0xc], eax` que guarda el valor. El `dec eax` está justo antes. Por eso se miran las dos instrucciones.
- Se usa `set $hp = ...` para **fijar** la dirección. Si pones `watch *(int *)($rsp+0xc)` directamente, gdb recalcula `$rsp` en cada parada y el watchpoint apunta a otro sitio.
- La dirección que obtienes (`0x40121c`) es la que se usa después de `@` en radare2.

En x64dbg se hace con un **hardware breakpoint** de escritura: en el panel de dump ve a la dirección de la variable, clic derecho → **Breakpoint** → **Hardware, Write**, y pulsa **F9**. Cuando salte, la instrucción anterior al punto de parada es la que escribió (los nombres exactos del menú pueden variar según la versión).

### 5.6 Usar la dirección para modificar la instrucción (radare2)

Toda instrucción vive en una dirección de memoria, y con esa dirección le dices a radare2 **dónde** escribir.

**1. De dónde sale la dirección.** Dentro de `main`, `pdf` muestra tres columnas: dirección, bytes e instrucción.

```text
0x0040121c   ffc8      dec eax
^^^^^^^^^^   ^^^^      ^^^^^^^
dirección    bytes     instrucción
```

La dirección es la del **primer byte** de la instrucción y es la que se pone después de `@`.

**2. Qué variable es cuál.** `afv` lista las variables locales con su posición respecto a `esp`/`rsp` (o `ebp`/`rbp`); `afvd` muestra su valor actual (todo en `0` si el programa no se está ejecutando).

```text
[0x004010f0]> afv
var int32_t var_ch   @ rsp+0xc      <- hp
var int32_t var_10h  @ rsp+0x10     <- boss
var int32_t var_14h  @ rsp+0x14     <- potions
var char *  s1       @ rsp+0x18     <- buf
```

(Salida de ejemplo: los nombres y offsets pueden variar según tu compilador. Las etiquetas de la derecha las añadí yo.) Para saber cuál es cuál, mira los valores con los que se inicializan en `pdf` (3, `0x14` y 2) o usa `pdf~rsp+0xc` para ver todos los sitios donde se usa `hp`.

**3. El operador `@`.** `comando @ dirección` significa "ejecuta este comando en esa dirección":

| Comando | Qué hace |
|---|---|
| `pd 1 @ 0x0040121c` | Muestra 1 instrucción en esa dirección |
| `wa inc eax @ 0x0040121c` | Ensambla la instrucción y la escribe ahí |
| `wx c0 @ 0x0040121d` | Escribe el byte `c0` en esa dirección |

**4. Qué hace `wa`.** Traduce la instrucción a bytes por ti y los escribe. El mensaje de salida te dice qué quedó en el archivo:

```text
[0x004010f0]> wa inc eax @ 0x0040121c
INFO: Written 2 byte(s) (inc eax) = wx ffc0 @ 0x0040121c
```

- `Written 2 byte(s)`: cuántos bytes escribió.
- `wx ffc0 @ 0x0040121c`: el equivalente exacto con `wx`.

**Regla:** los bytes escritos deben ser **iguales al tamaño de la instrucción original**. Aquí `dec eax` (`ff c8`) e `inc eax` (`ff c0`) miden 2 bytes, así que no se desplaza nada. Si `wa` escribiera más, pisaría la instrucción siguiente (el `mov` que guarda el resultado); si escribiera menos, quedarían bytes sobrantes (se rellenan con NOP, `90`).

**5. Verificar.**

```text
> pd 1 @ 0x0040121c        # releer lo escrito
```

**Guardar el parche dejando el original intacto:** haz una copia y abre la copia con `-w`.

```bash
cp crackme_incdec64_linux crackme_incdec64_linux_patched    # el original no se toca
r2 -w ./crackme_incdec64_linux_patched                      # -w = modo escritura
```

- Con `-w`, cada `wa`, `wx` o `wv` se escribe **directamente en el archivo**.
- Sin `-w` el archivo está en solo lectura y `wa` falla con un error de escritura.
- Si abriste el original con `-w` y ya parcheaste, **el original ya quedó modificado**. Recompílalo con los comandos de la sección 4.
- Si trabajas con la caché de escritura (por ejemplo, abriste sin `-w` y activaste `oo+`), `wc` lista los cambios pendientes y **`wci`** los escribe en el archivo abierto. `wc+` no es el comando para guardar y da el error `Invalidate write cache`.

---

## 6. Las 3 rutas de parcheo

### Ruta 1: reemplazar el DEC del contraataque por un INC

```text
Antes:   dec eax   →  ff c8     (resta 1 a hp cuando el jefe contraataca)
Después: inc eax   →  ff c0     (suma 1 a hp cuando el jefe contraataca)
```

- **Qué se reemplaza:** el `dec eax` que va entre la carga y el guardado de `hp` en la rama del ataque (`[rsp+0xc]` en el ejemplo).
- **Por qué se reemplaza:** `inc eax`.
- **Cambio:** `c8` → `c0` (1 byte, en el ModRM: el campo `reg` pasa de DEC a INC).
- **Qué hace:** cada vez que el jefe contraataca, el programa suma 1 a `hp` en lugar de restarle 1.
- **Qué ocasiona:** la vida sube con cada ataque tuyo, así que nunca llega a 0 y no puedes morir. Puedes hacer los 20 ataques que necesitas para derrotar al jefe.
- **Plan ganador:** 20 ataques seguidos (`aaaaaaaaaaaaaaaaaaaa`).

### Ruta 2: reemplazar el DEC de las pociones por un INC

```text
Antes:   dec eax   →  ff c8     (resta 1 a potions al beber)
Después: inc eax   →  ff c0     (suma 1 a potions al beber)
```

- **Qué se reemplaza:** el `dec eax` que va entre la carga y el guardado de `potions` en la rama de la poción (`[rsp+0x14]` en el ejemplo).
- **Por qué se reemplaza:** `inc eax`.
- **Cambio:** `c8` → `c0` (1 byte, en el ModRM).
- **Qué hace:** cada vez que bebes una poción, el programa suma 1 al contador de pociones en lugar de restarle 1.
- **Qué ocasiona:** el contador nunca baja de 2, así que la condición `potions > 0` siempre se cumple y puedes beber todas las pociones que quieras. Cada poción te devuelve la vida que te quita cada ataque.
- **Plan ganador:** alternar ataque y poción (`ap` repetido 20 veces).

### Ruta 3: reemplazar `dec eax` por `dec ecx` en el contraataque

```text
Antes:   dec eax   →  ff c8     (resta 1 a eax; después se guarda eax en hp)
Después: dec ecx   →  ff c9     (resta 1 a ecx; eax queda igual)
```

- **Qué se reemplaza:** el mismo `dec eax` del contraataque de la ruta 1.
- **Por qué se reemplaza:** `dec ecx`, que hace la misma resta pero sobre otro registro.
- **Cambio:** `c8` → `c9` (1 byte, en el ModRM: el campo `rm` pasa de `eax` a `ecx`).
- **Qué hace:** el programa carga `hp` en `eax`, pero ahora resta 1 a `ecx`. La instrucción que sigue guarda `eax` en `hp` sin haberlo modificado.
- **Qué ocasiona:** el contraataque no le quita vida a `hp`, así que no mueres. El resultado de la resta en `ecx` se pierde, porque `ecx` se vuelve a cargar enseguida para el `printf`.
- **Plan ganador:** 20 ataques seguidos.
- **Por qué funciona:** como las variables son `volatile`, el valor llega a memoria solo a través del `mov [hp], eax` que sigue al `dec`. Si el `dec` trabaja con otro registro, ese `mov` guarda el valor viejo.

> Las rutas 1 y 2 enseñan a parchear la **operación** (cambiar DEC por INC). La ruta 3 enseña a parchear el **operando** (con qué registro trabaja la instrucción).

### Resumen de qué byte tocar

| Ruta | Instrucción | Byte a cambiar | Posición | Valor |
|:---:|---|---|:---:|---|
| 1 | `dec eax` (contraataque) | ModRM | +1 | `c8` → `c0` |
| 2 | `dec eax` (potions) | ModRM | +1 | `c8` → `c0` |
| 3 | `dec eax` (contraataque) | ModRM | +1 | `c8` → `c9` |

### Parches que no sirven

| Parche | Por qué falla |
|---|---|
| `dec eax` del ataque → `inc eax` | Tus ataques curan al jefe: nunca llega a 0 |
| `inc eax` de la poción → `dec eax` | Las pociones te dañan en vez de curarte |
| `dec eax` del ataque → `dec ecx` | Tus ataques no hacen daño: `boss` nunca baja |

> Un `NOP` sí serviría, pero ocupa **2 bytes** (`90 90`) porque `dec eax` mide 2 bytes. Anular el `dec eax` del contraataque con `90 90` deja `hp` intacta, igual que la ruta 3. Es el ejercicio 1.

---

## 7. Solucionario: Linux 32-bit

| | |
|---|---|
| **Binario** | `crackme_incdec32_linux` |
| **Herramienta** | radare2 |
| **Arquitectura** | i386, `esp`/`ebp`, argumentos en pila |

> **Nota de verificación:** el desensamblado de la sección 5.1 se obtuvo compilando la versión Linux 64-bit. En 32-bit se espera el mismo patrón (cargar, `dec`/`inc`, guardar), pero **la codificación puede ser distinta**: en 32-bit los registros tienen una forma corta de **1 byte** (`inc eax` = `40`, `dec eax` = `48`, `dec ecx` = `49`). Si ves `48` en vez de `ff c8`, los parches son los mismos pero cambian los bytes: `48` → `40` (rutas 1 y 2) y `48` → `49` (ruta 3). Confirma siempre las direcciones y los bytes en tu propio binario.

### 7.1 Localizar las instrucciones y variables

```text
$ cp crackme_incdec32_linux crackme_incdec32_linux_patched   # trabajar sobre una copia
$ r2 -w ./crackme_incdec32_linux_patched
> aaa
> s main
> afv                  # variables locales y sus offsets
> afvd                 # valores actuales (0 si no se ejecuta)
> pdf~dec              # todas las líneas con dec
> pdf~inc              # todas las líneas con inc
```

Con `afv` y los valores iniciales de `pdf` (3, `0x14`, 2) identifica `hp`, `boss` y `potions`. En `pdf~dec` verás tres `dec eax`: el del ataque (entre la carga y el guardado de `boss`), el del contraataque (de `hp`) y el de la poción (de `potions`). El `inc` del bucle (`inc ebx` o similar) es el `i++`: no lo toques.

Llama:

- **`ADDR_DEC_HP`** a la dirección del `dec eax` del contraataque (el que carga y guarda `hp`).
- **`ADDR_DEC_POT`** a la dirección del `dec eax` de las pociones.

### 7.2 Ruta 1: reemplazar el DEC del contraataque por INC

Se reemplaza el `dec eax` que resta 1 a `hp` en cada contraataque por un `inc eax`. Así cada contraataque suma 1 de vida en lugar de restarla y `hp` nunca llega a 0.

```text
> wa inc eax @ ADDR_DEC_HP
INFO: Written N byte(s) (inc eax) = wx .... @ ADDR_DEC_HP
> pd 1 @ ADDR_DEC_HP
```

Comprueba que `N` coincide con el tamaño de la instrucción original (1 o 2 bytes, según la codificación que viste). Equivale a escribir `c0` (o `40` si es la forma corta) en el byte correspondiente.

### 7.3 Ruta 2: reemplazar el DEC de las pociones por INC

Se reemplaza el `dec eax` que resta 1 a `potions` al beber por un `inc eax`. Así cada poción suma 1 al contador en lugar de gastarlo y nunca se agotan.

```text
> wa inc eax @ ADDR_DEC_POT
INFO: Written N byte(s) (inc eax) = wx .... @ ADDR_DEC_POT
> pd 1 @ ADDR_DEC_POT
```

### 7.4 Ruta 3: reemplazar `dec eax` por `dec ecx` en el contraataque

Se reemplaza `dec eax` por `dec ecx` en el contraataque. La resta se hace sobre `ecx` y lo que se guarda en `hp` es el valor de antes, así que los contraataques no le quitan vida.

```text
> wa dec ecx @ ADDR_DEC_HP
INFO: Written N byte(s) (dec ecx) = wx .... @ ADDR_DEC_HP
> pd 1 @ ADDR_DEC_HP
```

> Aplica **solo una** ruta por copia del binario. Para probar las tres, haz una copia por ruta (`cp crackme_incdec32_linux p1`, `p2`, `p3`) y parchea cada una por separado.

### 7.5 Guardar y ejecutar

**Guardar.** Como abriste la copia con `-w`, cada `wa` ya se escribe en el archivo. Antes de salir, comprueba que no quede nada pendiente en la caché:

```text
> wc         # lista cambios pendientes; si no lista nada, ya está todo escrito
> wci        # solo si wc listó cambios: los escribe en el archivo
> q          # salir
```

**Comprobar que se guardó.** Compara la copia con el original; `cmp -l` imprime una línea por cada byte distinto (posición en decimal empezando en 1, y los valores en octal):

```bash
cmp -l crackme_incdec32_linux crackme_incdec32_linux_patched
# con la codificación de 2 bytes (ff c8):
# ruta 1 y 2 (dec -> inc): <pos> 310 300     (c8 -> c0, en octal)
# ruta 3 (dec eax -> dec ecx): <pos> 310 311     (c8 -> c9, en octal)
# con la forma corta de 32-bit (48):
# ruta 1 y 2: <pos> 110 100     (48 -> 40, en octal)
# ruta 3:     <pos> 110 111     (48 -> 49, en octal)
```

Debe aparecer **una única línea** con el byte que cambiaste. Si no sale nada, el parche no se escribió en el archivo.

**Ejecutar.**

```bash
chmod +x crackme_incdec32_linux_patched
echo "aaaaaaaaaaaaaaaaaaaa" | ./crackme_incdec32_linux_patched
# → VICTORIA. FLAG{inc_dec_boss_slayer}      (rutas 1 y 3)
```

---

## 8. Solucionario: Linux 64-bit

| | |
|---|---|
| **Binario** | `crackme_incdec64_linux` |
| **Herramienta** | radare2 |
| **Arquitectura** | x86-64, `rsp`, SysV AMD64 |

### 8.1 Localizar las instrucciones y variables

```text
$ cp crackme_incdec64_linux crackme_incdec64_linux_patched   # trabajar sobre una copia
$ r2 -w ./crackme_incdec64_linux_patched
> aaa
> s main
> afv
> afvd
> pdf~dec
> pdf~inc
```

Con el binario de ejemplo de la sección 5.1:

```text
[0x004010f0]> pdf~dec
0x004011f1   ffc8   dec eax      <- DEC del ataque (boss)
0x0040121c   ffc8   dec eax      <- DEC del contraataque (hp)
0x0040128e   ffc8   dec eax      <- DEC de la pocion (potions)

[0x004010f0]> pdf~inc
0x00401231   48ffc3   inc rbx    <- i++ del for (NO tocar)
0x00401284   ffc0     inc eax    <- INC de la pocion (hp)
```

(Tus direcciones pueden variar; usa las que muestre tu `pdf`.) Para saber cuál `dec` es cuál, mira el `mov eax, [..]` anterior y el `mov [..], eax` posterior (sección 5.2).

### 8.2 Ruta 1: reemplazar el DEC del contraataque por INC

Se reemplaza el `dec eax` que resta 1 a `hp` en cada contraataque por un `inc eax`. Así cada contraataque suma 1 de vida en lugar de restarla y `hp` nunca llega a 0.

```text
> wa inc eax @ 0x0040121c
INFO: Written 2 byte(s) (inc eax) = wx ffc0 @ 0x0040121c
> pd 1 @ 0x0040121c
```

Equivale a `wx c0 @ 0x0040121d` (ModRM en `0x0040121c + 1`).

### 8.3 Ruta 2: reemplazar el DEC de las pociones por INC

Se reemplaza el `dec eax` que resta 1 a `potions` al beber por un `inc eax`. Así cada poción suma 1 al contador en lugar de gastarlo y nunca se agotan.

```text
> wa inc eax @ 0x0040128e
INFO: Written 2 byte(s) (inc eax) = wx ffc0 @ 0x0040128e
> pd 1 @ 0x0040128e
```

Equivale a `wx c0 @ 0x0040128f` (ModRM en `0x0040128e + 1`).

### 8.4 Ruta 3: reemplazar `dec eax` por `dec ecx` en el contraataque

Se reemplaza `dec eax` por `dec ecx` en el contraataque. La resta se hace sobre `ecx` y lo que se guarda en `hp` es el valor de antes, así que los contraataques no le quitan vida.

```text
> wa dec ecx @ 0x0040121c
INFO: Written 2 byte(s) (dec ecx) = wx ffc9 @ 0x0040121c
> pd 1 @ 0x0040121c
```

Equivale a `wx c9 @ 0x0040121d` (ModRM en `0x0040121c + 1`).

### 8.5 Guardar y ejecutar

**Guardar.** Como abriste la copia con `-w`, cada `wa` ya se escribe en el archivo. Antes de salir, comprueba que no quede nada pendiente en la caché:

```text
> wc         # lista cambios pendientes; si no lista nada, ya está todo escrito
> wci        # solo si wc listó cambios: los escribe en el archivo
> q          # salir
```

**Comprobar que se guardó.** Compara la copia con el original:

```bash
cmp -l crackme_incdec64_linux crackme_incdec64_linux_patched
# ruta 1 (dec -> inc, contraataque): 4638 310 300     (c8 -> c0, en octal)
# ruta 2 (dec -> inc, pociones):     4752 310 300     (c8 -> c0, en octal)
# ruta 3 (dec eax -> dec ecx):       4638 310 311     (c8 -> c9, en octal)
```

Debe aparecer **una única línea** con el byte que cambiaste (las posiciones de arriba corresponden al binario de ejemplo y pueden variar en el tuyo). Si no sale nada, el parche no se escribió en el archivo.

**Ejecutar.**

```bash
chmod +x crackme_incdec64_linux_patched
echo "aaaaaaaaaaaaaaaaaaaa" | ./crackme_incdec64_linux_patched
# → VICTORIA. FLAG{inc_dec_boss_slayer}      (rutas 1 y 3)
```

---

## 9. Solucionario: Windows 32-bit

| | |
|---|---|
| **Binario** | `crackme_incdec32.exe` |
| **Herramienta** | **x32dbg** (x64dbg rechaza PE32) |
| **Arquitectura** | i386, cdecl |

### 9.1 Abrir e ir a `main`

1. `x32dbg` → **File → Open** → `crackme_incdec32.exe`.
2. **Ctrl+G** → `main` → Enter.

### 9.2 Localizar las instrucciones

En el panel de desensamblado busca los tres `dec eax` y el `inc eax` rodeados de su carga y su guardado:

```asm
mov eax, dword ptr ss:[..]      ; carga
dec eax                         ; <-- el ataque, el contraataque o la poción, según la variable
mov dword ptr ss:[..], eax      ; guarda
```

> **Truco:** `Ctrl+F` → `dec eax`, o la búsqueda binaria (**Find Pattern**, `Ctrl+B`) con `FF C8` (o `48` si es la forma corta de 32-bit). También puedes usar un **hardware breakpoint** de escritura sobre `hp` (sección 5.5). Recuerda la trampa: el `inc` del bucle es el `i++`.

Identifica las variables por sus valores iniciales (3, `0x14` y 2) y por los operandos de los `mov` que rodean cada `dec`.

### 9.3 Ruta 1: reemplazar el DEC del contraataque por INC

Se reemplaza el `dec eax` que resta 1 a `hp` en cada contraataque por un `inc eax`. Así cada contraataque suma 1 de vida en lugar de restarla y `hp` nunca llega a 0.

1. Clic derecho sobre el `dec eax` del contraataque → **Assemble** (o `Espacio`).
2. Escribe: `inc eax`.
3. Enter.

### 9.4 Ruta 2: reemplazar el DEC de las pociones por INC

Se reemplaza el `dec eax` que resta 1 a `potions` al beber por un `inc eax`. Así cada poción suma 1 al contador en lugar de gastarlo y nunca se agotan.

1. Clic derecho sobre el `dec eax` de la poción (el de `potions`) → **Assemble**.
2. Escribe: `inc eax`.
3. Enter.

### 9.5 Ruta 3: reemplazar `dec eax` por `dec ecx` en el contraataque

Se reemplaza `dec eax` por `dec ecx` en el contraataque. La resta se hace sobre `ecx` y lo que se guarda en `hp` es el valor de antes, así que los contraataques no le quitan vida.

1. Clic derecho sobre el `dec eax` del contraataque → **Assemble**.
2. Escribe: `dec ecx`.
3. Enter.

Las instrucciones nuevas miden lo mismo que las originales, así que no se desplaza nada del código que sigue.

### 9.6 Ejecutar y guardar

1. **F9**.
2. Escribe un plan que corresponda a la ruta (20 `a` para las rutas 1 y 3; `ap` repetido 20 veces para la ruta 2).
3. Salida esperada: `VICTORIA. FLAG{inc_dec_boss_slayer}`.
4. Clic derecho → **Patches** → **Save file** → `crackme_incdec32_patched.exe`.

---

## 10. Solucionario: Windows 64-bit

| | |
|---|---|
| **Binario** | `crackme_incdec64.exe` |
| **Herramienta** | **x64dbg** |
| **Arquitectura** | x86-64, MS x64 |

### 10.1 Abrir e ir a `main`

1. `x64dbg` → **File → Open** → `crackme_incdec64.exe`.
2. **Ctrl+G** → `main` → Enter.

### 10.2 Localizar las instrucciones

```asm
mov eax, dword ptr ss:[rsp+0x..]    ; carga
dec eax                             ; ff c8
mov dword ptr ss:[rsp+0x..], eax    ; guarda
```

> **Nota:** `hp`, `boss` y `potions` son `int` (32 bits), así que se opera con `eax` también en 64-bit y los bytes son los mismos que en Linux 64-bit (`ff c8` y `ff c0`). Cambian los desplazamientos y las direcciones.

### 10.3 Ruta 1: reemplazar el DEC del contraataque por INC

Se reemplaza el `dec eax` que resta 1 a `hp` en cada contraataque por un `inc eax`. Así cada contraataque suma 1 de vida en lugar de restarla y `hp` nunca llega a 0.

1. Clic derecho sobre el `dec eax` del contraataque → **Assemble**.
2. Escribe: `inc eax`.
3. Enter.

### 10.4 Ruta 2: reemplazar el DEC de las pociones por INC

Se reemplaza el `dec eax` que resta 1 a `potions` al beber por un `inc eax`. Así cada poción suma 1 al contador en lugar de gastarlo y nunca se agotan.

1. Clic derecho sobre el `dec eax` de la poción (el de `potions`) → **Assemble**.
2. Escribe: `inc eax`.
3. Enter.

### 10.5 Ruta 3: reemplazar `dec eax` por `dec ecx` en el contraataque

Se reemplaza `dec eax` por `dec ecx` en el contraataque. La resta se hace sobre `ecx` y lo que se guarda en `hp` es el valor de antes, así que los contraataques no le quitan vida.

1. Clic derecho sobre el `dec eax` del contraataque → **Assemble**.
2. Escribe: `dec ecx`.
3. Enter.

### 10.6 Ejecutar y guardar

1. **F9**.
2. Escribe un plan que corresponda a la ruta.
3. Salida esperada: `VICTORIA. FLAG{inc_dec_boss_slayer}`.
4. Clic derecho → **Patches** → **Save file** → `crackme_incdec64_patched.exe`.

---

## 11. Parchear sin debugger (opcional)

Si prefieres no abrir un debugger, puedes editar el archivo directamente. En un ELF no-PIE como el de Linux 64-bit compilado con `-no-pie`, el **offset en el archivo** de una dirección del código es `dirección - 0x400000` (comprobado con `readelf -lW`: el segmento `LOAD` de código mapea el offset `0x1000` en `0x401000`).

| Dirección virtual | Offset en archivo | Instrucción |
|---|---|---|
| `0x004011f1` | `0x11f1` | `dec eax` (ataque, `boss`) |
| `0x0040121c` | `0x121c` | `dec eax` (contraataque, `hp`) |
| `0x00401284` | `0x1284` | `inc eax` (poción, `hp`) |
| `0x0040128e` | `0x128e` | `dec eax` (poción, `potions`) |

Ejemplo con Python para la **ruta 1** (`c8` → `c0`):

```python
# parchear.py
with open("crackme_incdec64_linux", "rb") as f:
    data = bytearray(f.read())

off = 0x121c              # offset del "dec eax" del contraataque
assert data[off:off+2] == bytes([0xff, 0xc8]), "no es el DEC esperado"

data[off + 1] = 0xc0      # ModRM: DEC -> INC
open("crackme_incdec64_linux_p1", "wb").write(data)
```

```bash
chmod +x crackme_incdec64_linux_p1
echo "aaaaaaaaaaaaaaaaaaaa" | ./crackme_incdec64_linux_p1     # → VICTORIA
```

El `assert` evita parchear el sitio equivocado si el binario no coincide. Para las otras rutas:

| Ruta | Cambio en el script |
|---|---|
| 2 | `off = 0x128e` y `data[off + 1] = 0xc0` |
| 3 | `off = 0x121c` y `data[off + 1] = 0xc9` |

> En Windows (PE) la conversión dirección → offset depende de las secciones (`objdump -h`). Para PE es más cómodo usar x32dbg/x64dbg con **Patches → Save file**.

---

## 12. Tabla comparativa de los 4 casos

| Aspecto | Linux 32 | Linux 64 | Windows 32 | Windows 64 |
|---|---|---|---|---|
| **Formato** | ELF32 | ELF64 | PE32 | PE32+ |
| **Debugger** | r2 / gdb | r2 / gdb | x32dbg | x64dbg |
| **Los 3 DEC** | `48` o `ff c8` (por confirmar) | `ff c8` | por confirmar | `ff c8` (esperado) |
| **El INC de la poción** | `40` o `ff c0` (por confirmar) | `ff c0` | por confirmar | `ff c0` (esperado) |
| **Parche 1 (DEC hp → INC)** | `48`→`40` o `c8`→`c0` | `c8` → `c0` (+1) | igual que Linux 32 | igual que Linux 64 |
| **Parche 2 (DEC potions → INC)** | `48`→`40` o `c8`→`c0` | `c8` → `c0` (+1) | igual que Linux 32 | igual que Linux 64 |
| **Parche 3 (DEC eax → DEC ecx)** | `48`→`49` o `c8`→`c9` | `c8` → `c9` (+1) | igual que Linux 32 | igual que Linux 64 |

Los datos de la columna **Linux 64** están verificados. Las demás columnas son lo esperado según cómo codifica x86 estas instrucciones (sección 16); confírmalo con `objdump` en tu binario.

**Lo que NO cambia:** el patrón cargar, `inc`/`dec`, guardar, y la lógica de los parches.

**Lo que SÍ cambia:** la codificación de `inc`/`dec` de registro (2 bytes en 64-bit; en 32-bit puede ser 1 byte), las direcciones y los desplazamientos de las variables y el debugger.

---

## 13. Verificación cruzada

Después de parchear (con cualquiera de las 3 rutas), prueba:

```bash
# Linux
echo "aaaaaaaaaaaaaaaaaaaa" | ./crackme_incdec64_linux_patched          # 20 ataques  → victoria (rutas 1 y 3)
echo "apapapapapapapapapapapapapapapapapapapap" | ./crackme_incdec64_linux_patched   # 20 x "ap" → victoria (rutas 1, 2 y 3)
echo "aaaaaaaaaa"           | ./crackme_incdec64_linux_patched          # 10 ataques  → derrota (ninguna ruta)

# Windows (Wine)
echo "aaaaaaaaaaaaaaaaaaaa" | wine crackme_incdec64_patched.exe
```

Y los originales (sin parchear):

```bash
echo "aaaaaaaaaaaaaaaaaaaa" | ./crackme_incdec64_linux     # → Has muerto. GAME OVER.
echo "ppp"                  | ./crackme_incdec64_linux     # → Derrota
echo "ap"                   | ./crackme_incdec64_linux     # → El jefe sigue en pie (19). Derrota.
```

> **Resumen por ruta:** con las rutas 1 y 3 sirven 20 ataques seguidos (o 20 veces `ap`); con la ruta 2 hay que alternar `a` y `p` (20 veces `ap`). Ninguna sirve con un plan vacío, con solo pociones ni con 10 ataques: no hay ningún parche de 1 byte que haga daño doble.

---

## 14. Ejercicios para practicar

1. **El parche de 2 bytes.** Anula el `dec eax` del contraataque escribiendo `90 90` (dos `NOP`) en lugar de `ff c8`. ¿Qué plan gana? *Respuesta:* 20 ataques (y también `ap` repetido 20 veces). Se comprobó: `hp` nunca baja, igual que en la ruta 3. Con `wa`: `wa nop @ dir` y `wa nop @ dir+1`, o `wx 9090 @ dir`.
2. **Ataque curativo.** Si cambias el `dec eax` de tu ataque por `inc eax`, ¿se puede ganar? *Respuesta:* no: el jefe sube de vida con cada golpe.
3. **Daño doble.** ¿Se puede lograr que cada ataque quite 2 al jefe con un parche de 1 byte? *Respuesta:* no, porque `INC`/`DEC` siempre mueven de 1 en 1. Haría falta cambiar un `dec` por un `sub` con inmediato, que mide 3 bytes.
4. **Encuéntralas con gdb.** Usa la técnica de la sección 5.5 para localizar, con un `watch`, las otras tres instrucciones (`boss`, `potions` y el `inc` de `hp`) sin leer el desensamblado.
5. **Compila con `-O0`.** Compila el mismo código con `-O0` y busca `inc`/`dec` en `main`. ¿Qué encuentras? *Respuesta:* ninguno: gcc usa `add`/`sub`. Es la razón por la que la sección 4 usa `-Os`.

---

## 15. Troubleshooting

| Síntoma | Causa probable | Solución |
|---|---|---|
| No encuentro `inc`/`dec` del juego en el desensamblado | Compilaste con `-O0` (gcc usa `add`/`sub`) | Recompila con `-Os` (sección 4) |
| Tras parchear, el comportamiento es raro | Parcheaste el `inc rbx` del bucle (`i++`) o el `dec` equivocado | Revierte y localiza el `dec eax` correcto mirando el `mov` de carga y el de guardado (sección 5.2) |
| Hay tres `dec eax` y no sé cuál es cuál | Son idénticos (`ff c8`) | Mira la variable que cargan y guardan (`[rsp+0xc]` = `hp`, `[rsp+0x10]` = `boss`, `[rsp+0x14]` = `potions`) y los valores iniciales 3, `0x14` y 2 |
| La ruta 3 no tiene efecto | El `dec` que parcheaste no es el del contraataque, o el registro elegido (`ecx`) se usa justo después | Comprueba que parcheas el `dec eax` que carga y guarda `hp` y que ese `ecx` se recarga en el `mov ecx, [..]` siguiente |
| En 32-bit veo un byte (`48`) en vez de `ff c8` | x86 de 32 bits tiene la forma corta de 1 byte | Usa `48`→`40` (INC) y `48`→`49` (`dec ecx`); ver sección 7 |
| `wa` escribe un número distinto de bytes | El ensamblador eligió otra codificación | No sigas: comprueba que `Written N byte(s)` coincida con el tamaño de la original; si no, usa `wx` con el byte concreto |
| `watch` de gdb se dispara en sitios raros | Pusiste `$rsp+0xc` directamente en el `watch`, o estás dentro de una función de libc | Hazlo después de `finish` y fija antes la dirección con `set $hp = (int *)($rsp+0xc)` |
| `wc+` da *Invalidate write cache* | `wc+` no es el comando para guardar | Con `r2 -w` no hace falta guardar: los cambios ya están en el archivo. Si usas la caché, usa `wci` |
| x32dbg rechaza el `.exe` | Es de 64-bit | Usa x64dbg |
| x64dbg rechaza el `.exe` | Es de 32-bit | Usa x32dbg |
| El parche no persiste en Windows | No guardaste desde Patches | `Ctrl+P` → **Save file** |
| El `.exe` pide DLLs | Faltó `-static` | Recompila con `-static` |
| `formato de ejecutable incorrecto` al abrir el `.exe` en Linux | Es un binario de Windows | Usa Wine o una máquina Windows |
| El binario Linux parcheado no ejecuta | Perdió el permiso de ejecución | `chmod +x` |

---

## 16. Encodings de INC/DEC

### INC / DEC r/m32: opcode `ff /0` y `ff /1`

| Instrucción | ModRM | Bytes |
|---|---|---|
| `inc eax` (64-bit) | `c0` (mod=11, reg=0, rm=0) | `ff c0` |
| `inc ecx` (64-bit) | `c1` (mod=11, reg=0, rm=1) | `ff c1` |
| `dec eax` (64-bit) | `c8` (mod=11, reg=1, rm=0) | `ff c8` |
| `dec ecx` (64-bit) | `c9` (mod=11, reg=1, rm=1) | `ff c9` |
| `dec edx` (64-bit) | `ca` (mod=11, reg=1, rm=2) | `ff ca` |
| `inc rbx` (64-bit) | REX.W + `c3` | `48 ff c3` |
| `inc dword [rbp-8]` | `45` (mod=01, reg=0, rm=5) | `ff 45 f8` |
| `dec dword [rbp-8]` | `4d` (mod=01, reg=1, rm=5) | `ff 4d f8` |
| `inc dword [rbp-0xa0]` | `85` (mod=10, reg=0, rm=5) | `ff 85 60 ff ff ff` |
| `dec dword [rbp-0xa0]` | `8d` (mod=10, reg=1, rm=5) | `ff 8d 60 ff ff ff` |

### Forma corta en 32-bit

| Instrucción | Bytes (32-bit) | Bytes (64-bit) |
|---|---|---|
| `inc eax` | `40` | `ff c0` |
| `inc ecx` | `41` | `ff c1` |
| `dec eax` | `48` | `ff c8` |
| `dec ecx` | `49` | `ff c9` |

En 32-bit existe una forma de un byte para los registros: `40`+registro para INC y `48`+registro para DEC. En 64-bit esos bytes se reutilizaron como prefijos `REX`, por eso `inc eax` pasa a ocupar 2 bytes (`ff c0`).

### Los campos del ModRM: `reg` decide la operación y `rm` el registro

```text
ModRM = mod (2 bits) | reg (3 bits) | rm (3 bits)
```

| `reg` | Operación (opcode `ff`) |
|:---:|---|
| `000` | INC |
| `001` | DEC |

| `rm` (con mod=11) | Registro de 32 bits |
|:---:|---|
| `000` | `eax` |
| `001` | `ecx` |
| `010` | `edx` |
| `011` | `ebx` |

En `ff c8`:

- `c8` = `11 001 000` → mod=11 (registro), reg=001 (DEC), rm=000 (`eax`).
- Cambiar `c8` → `c0` (`11 000 000`) → reg=000 (INC) → `inc eax` (rutas 1 y 2).
- Cambiar `c8` → `c9` (`11 001 001`) → rm=001 → `dec ecx` (ruta 3).

Un solo byte, y con él cambias la operación o el registro.

### Bytes por instrucción

| Instrucción | Tamaño |
|---|:---:|
| `inc`/`dec reg` (64-bit) | 2 bytes |
| `inc`/`dec reg` (32-bit) | 1 byte |
| `inc`/`dec dword [rbp+disp8]` | 3 bytes |
| `inc`/`dec dword [rbp+disp32]` | 6 bytes |