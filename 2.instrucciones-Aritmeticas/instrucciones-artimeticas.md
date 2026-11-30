# Crackme ADD/SUB: contador con aritmética

> **Aviso:** todo esto es para aprendizaje, CTF, laboratorio propio o investigación autorizada. No apliques estas técnicas a software ajeno sin permiso explícito.
>
> **Temática:** el password no se valida comparando strings. El programa cuenta letras mayúsculas con un `ADD` y resta un umbral con un `SUB`.
>
> **Objetivo del parcheo:** romper el flujo modificando **una sola instrucción** `ADD` o `SUB`, sin tocar el salto condicional. Se presentan 3 parches típicos, todos de **1 byte**.
>
> **Targets:** Linux 32/64 y Windows 32/64.
>
> **Herramientas:** `gcc`, MinGW-w64, `objdump`, `radare2`, `x32dbg`, `x64dbg`.

---

## Índice

1. [El código fuente](#1-el-código-fuente)
2. [Lógica del reto](#2-lógica-del-reto)
3. [Cómo funciona el chequeo (flags y salto)](#3-cómo-funciona-el-chequeo-flags-y-salto)
4. [Compilación de los 4 binarios](#4-compilación-de-los-4-binarios)
5. [Localizar ADD y SUB](#5-localizar-add-y-sub)
6. [Las 3 rutas de parcheo](#6-las-3-rutas-de-parcheo)
7. [Solucionario: Linux 32-bit](#7-solucionario-linux-32-bit)
8. [Solucionario: Linux 64-bit](#8-solucionario-linux-64-bit)
9. [Solucionario: Windows 32-bit](#9-solucionario-windows-32-bit)
10. [Solucionario: Windows 64-bit](#10-solucionario-windows-64-bit)
11. [Parchear sin debugger (opcional)](#11-parchear-sin-debugger-opcional)
12. [Tabla comparativa de los 4 casos](#12-tabla-comparativa-de-los-4-casos)
13. [Verificación cruzada](#13-verificación-cruzada)
14. [Troubleshooting](#14-troubleshooting)
15. [Encodings de ADD/SUB](#15-encodings-de-addsub)

---

## 1. El código fuente

Guárdalo como `crackme_addsub.c`:

```c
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

    /* Cuenta mayúsculas: ADD 1 por cada una */
    for (int i = 0; buf[i]; i++) {
        if (buf[i] >= 'A' && buf[i] <= 'Z') {
            count = count + 1;
        }
    }

    /* Resta el umbral: SUB 5 */
    check = count - 5;

    /* Necesitamos al menos 5 mayúsculas: check >= 0 */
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
```

**Password correcto:** cualquier string con **5 o más** letras mayúsculas.

| Input | Mayúsculas | Resultado |
|---|:---:|---|
| `ABCDE` | 5 | granted |
| `HELLO` | 5 | granted |
| `ABCDEabc` | 5 | granted |
| `HelloWorldX` | 3 (`H`, `W`, `X`) | denied |
| `hello` | 0 | denied |

**Por qué `volatile`:** sin él, con optimización el compilador podría fusionar `count`, `check` y `unlocked` en registros o eliminarlos. Con `volatile` y `-O0`, cada variable vive en la pila y cada operación se hace con su propio `mov`/`add`/`sub`, que es justo lo que queremos ver y parchear.

---

## 2. Lógica del reto

El programa hace tres cosas con aritmética:

```text
1) count = count + 1        (ADD)   se ejecuta en el bucle, una vez por mayúscula
2) check = count - 5        (SUB)   se ejecuta una vez, tras el bucle
3) if (check >= 0) unlocked = 1     el chequeo
```

- Si `count >= 5` → `check = count - 5 >= 0` → **granted**.
- Si `count < 5` → `check = count - 5 < 0` → **denied**.

El chequeo `check >= 0` **no es un `mov`**: es una comparación más un salto condicional (`test`/`js` o `cmp`/`jl`, según el compilador). Pero no hace falta tocarlo: basta con modificar la aritmética para que el chequeo se cumpla.

### Las 3 formas de romperlo (todas de 1 byte)

| # | Instrucción a parchear | Antes | Después | Efecto |
|:---:|---|---|---|---|
| 1 | `ADD` del contador | `add eax, 1` | `add eax, 100` | Una sola mayúscula ya da `count = 100`, `check = 95 >= 0` |
| 2 | `SUB` del umbral | `sub eax, 5` | `sub eax, 0` | `check = count >= 0` siempre |
| 3 | `SUB` → `ADD` | `sub eax, 5` | `add eax, 5` | `check = count + 5 >= 5` siempre |

- Los parches **2 y 3** hacen que **cualquier input** pase, incluso vacío.
- El parche **1** sigue exigiendo **al menos 1 mayúscula**.

### Traza de ejemplo

Resultado de ejecutar cada variante con distintos inputs (`G` = granted, `D` = denied). Verificado compilando y parcheando la versión Linux 64-bit.

| Input | Mayúsculas | Original | Parche 1 | Parche 2 | Parche 3 |
|---|:---:|:---:|:---:|:---:|:---:|
| `xyz` | 0 | D | D | G | G |
| *(vacío)* | 0 | D | D | G | G |
| `A` | 1 | D | G | G | G |
| `ABCDE` | 5 | G | G | G | G |
| `xAxBxCxDxE` | 5 | G | G | G | G |

---

## 3. Cómo funciona el chequeo (flags y salto)

Entender esto explica por qué los parches funcionan sin tocar el salto.

Con `-O0`, gcc compila `if (check >= 0)` normalmente así:

```asm
mov   eax, DWORD PTR [check]
test  eax, eax          ; calcula eax & eax y actualiza los flags
js    saltar_sin_desbloquear   ; salta si SF = 1 (resultado negativo)
mov   DWORD PTR [unlocked], 1
```

- `test eax, eax` copia el **bit de signo** (bit 31) de `eax` al flag **SF**.
- `js` (*jump if sign*) salta si `SF = 1`, es decir, si `check` es negativo.
- Si `check >= 0`, **no** salta y ejecuta `unlocked = 1`.

Dependiendo de la versión de gcc puedes ver `cmp DWORD PTR [check], 0` seguido de `jl`/`jns`/`jge`. El efecto es el mismo: el salto depende solo del **signo** de `check`.

**Consecuencia:** todos los parches de este reto consisten en garantizar que `check` salga siempre con signo positivo o cero, sin tocar el `js`.

---

## 4. Compilación de los 4 binarios

```bash
# ─── Linux 64-bit (ELF64) ─────────────────────────────
gcc -O0 -fno-inline -no-pie -o crackme_addsub64_linux crackme_addsub.c

# ─── Linux 32-bit (ELF32) ─────────────────────────────
gcc -m32 -O0 -fno-inline -no-pie -o crackme_addsub32_linux crackme_addsub.c

# ─── Windows 64-bit (PE32+) ───────────────────────────
x86_64-w64-mingw32-gcc -O0 -fno-inline -static -no-pie \
    -o crackme_addsub64.exe crackme_addsub.c

# ─── Windows 32-bit (PE32) ────────────────────────────
i686-w64-mingw32-gcc -O0 -fno-inline -static -no-pie \
    -o crackme_addsub32.exe crackme_addsub.c
```

Si te faltan toolchains en Linux: `sudo apt install gcc gcc-multilib mingw-w64`.

### Verificación

```bash
file crackme_addsub*
```

Salida esperada:

```text
crackme_addsub32.exe:   PE32 executable (console) Intel 80386, for MS Windows
crackme_addsub64.exe:   PE32+ executable (console) x86-64, for MS Windows
crackme_addsub32_linux: ELF 32-bit LSB executable, Intel 80386, ...
crackme_addsub64_linux: ELF 64-bit LSB executable, x86-64, ...
```

### Prueba rápida (sin parchear)

```bash
echo "ABCDE" | ./crackme_addsub64_linux   # → Access granted
echo "ABC"   | ./crackme_addsub64_linux   # → Access denied
echo "HELLO" | ./crackme_addsub64_linux   # → Access granted
echo "hello" | ./crackme_addsub64_linux   # → Access denied
```

---

## 5. Localizar ADD y SUB

Vuelca `main` y localiza las dos instrucciones:

```bash
objdump -d -M intel crackme_addsub64_linux | sed -n '/<main>:/,/^$/p'
```

### 5.1 Lo que realmente genera gcc (Linux 64-bit, `-O0`)

Fragmento real del desensamblado (las direcciones y los offsets pueden variar según tu versión de gcc):

```asm
; --- bucle: if (buf[i] >= 'A' && buf[i] <= 'Z') count = count + 1 ---
401322:  3c 40                       cmp    al,0x40
401324:  7e 23                       jle    401349
401336:  3c 5a                       cmp    al,0x5a
401338:  7f 0f                       jg     401349
40133a:  8b 85 64 ff ff ff           mov    eax,DWORD PTR [rbp-0x9c]   ; carga count
401340:  83 c0 01                    add    eax,0x1                    ; <-- ADD del contador
401343:  89 85 64 ff ff ff           mov    DWORD PTR [rbp-0x9c],eax   ; guarda count
401349:  83 85 6c ff ff ff 01        add    DWORD PTR [rbp-0x94],0x1   ; i++  (NO es el que buscamos)

; --- check = count - 5 ---
401364:  8b 85 64 ff ff ff           mov    eax,DWORD PTR [rbp-0x9c]   ; carga count
40136a:  83 e8 05                    sub    eax,0x5                    ; <-- SUB del umbral
40136d:  89 85 68 ff ff ff           mov    DWORD PTR [rbp-0x98],eax   ; guarda check

; --- if (check >= 0) unlocked = 1 ---
401373:  8b 85 68 ff ff ff           mov    eax,DWORD PTR [rbp-0x98]
401379:  85 c0                       test   eax,eax
40137b:  78 0a                       js     401387                     ; salta si check < 0
40137d:  c7 85 60 ff ff ff 01 ...    mov    DWORD PTR [rbp-0xa0],0x1   ; unlocked = 1
```

Observaciones importantes:

- Como `count` es `volatile`, gcc lo trata con el patrón **cargar → operar → guardar**: `mov eax,[count]` / `add eax,1` / `mov [count],eax`. Por eso el `ADD` del contador es un **`add eax, 1`** de registro (`83 c0 01`), no un `add` directo a memoria.
- Los offsets de las variables son grandes (`-0x9c`, `-0x94`...) porque `buf[128]` ocupa mucho espacio en el frame. Eso hace que los accesos a memoria usen desplazamiento de **32 bits** (`disp32`).
- Si tu compilador no genera exactamente esto, busca por el **patrón de bytes** descrito abajo.

### 5.2 Trampa: hay DOS `add ..., 1` en el bucle

En la función aparecen dos sumas de 1:

| Instrucción | Qué es | Bytes | ¿Es el objetivo? |
|---|---|---|:---:|
| `add eax, 0x1` precedido de `mov eax,[count]` | `count = count + 1` | `83 c0 01` | **Sí** |
| `add DWORD PTR [rbp-0x94], 0x1` | `i++` del `for` | `83 85 XX XX XX XX 01` | **No** |

Si por error parcheas el `i++` (`01` → `64`), el índice del bucle salta de 100 en 100, `buf[100]` vale `0` y el bucle termina tras la primera iteración. Resultado: solo se cuenta el primer carácter y el programa da **denied** con casi todo. Se comprobó: con ese parche `ABCDE` pasa a dar `denied`.

**Cómo distinguirlos:**

- El de `count` está **dentro del `if`**, después de los dos `cmp` que comprueban el rango (`cmp al,0x40` para `>= 'A'` y `cmp al,0x5a` para `<= 'Z'`), y trabaja sobre `eax` entre un `mov` de carga y un `mov` de guardado.
- El de `i++` está **al final del cuerpo del bucle**, justo antes del `cmp`/`test` de la condición del `for`, y opera directamente sobre memoria.

### 5.3 Patrones de bytes del ADD

| Forma | Bytes | Inmediato en |
|---|---|:---:|
| Registro: `add eax, 1` | `83 c0 01` | +2 |
| Memoria disp8: `add [ebp/rbp-X], 1` | `83 45 XX 01` | +3 |
| Memoria disp32: `add [ebp/rbp-X], 1` | `83 85 XX XX XX XX 01` | +6 |

> En la forma `81 /0` (inmediato de 32 bits), el ADD ocupa `81 85 XX XX XX XX 01 00 00 00` y el inmediato también empieza en +6. gcc `-O0` con inmediatos pequeños usa `83`.

### 5.4 Patrones de bytes del SUB

| Forma | Bytes | Inmediato en |
|---|---|:---:|
| Registro: `sub eax, 5` | `83 e8 05` | +2 |
| Memoria disp8: `sub [ebp/rbp-X], 5` | `83 6d XX 05` | +3 |
| Memoria disp32: `sub [ebp/rbp-X], 5` | `83 ad XX XX XX XX 05` | +6 |

**Regla:** el `SUB` está **después del bucle** y antes del chequeo. Es el que calcula `check = count - 5`.

### 5.5 Diferencia visual clave

| Instrucción | Opcode | ModRM | Significado |
|---|:---:|:---:|---|
| `add eax, 1` | `83` | `c0` | mod=11, reg=000 (ADD), rm=000 (eax) |
| `sub eax, 5` | `83` | `e8` | mod=11, reg=101 (SUB), rm=000 (eax) |

El byte `c0` es ADD y el byte `e8` es SUB. Ese es el byte que se cambia en el parche 3.

### 5.6 Búsqueda rápida por bytes

Como el patrón `83 e8 05` es muy específico, es una forma muy rápida de encontrar el SUB:

- **radare2:** `/x 83e805` (y para el ADD: `/x 83c001`).
- **x64dbg / x32dbg:** **Find Pattern** (`Ctrl+B`) en el desensamblador, y escribe `83 E8 05`.
- **objdump:** `objdump -d -M intel BINARIO | grep -E "sub +eax,0x5|add +eax,0x1"`.

### 5.7 Usar la dirección para modificar la instrucción (radare2)

Toda instrucción vive en una dirección de memoria, y con esa dirección le dices a radare2 **dónde** escribir. El flujo es el mismo para el `ADD` y para el `SUB`.

**1. De dónde sale la dirección.** Dentro de `main`, `pdf` muestra tres columnas: dirección, bytes e instrucción.

```text
0x00401340   83c001            add eax, 1
^^^^^^^^^^   ^^^^^^            ^^^^^^^^^^
dirección    bytes             instrucción
```

La dirección es la del **primer byte** de la instrucción y es la que se pone después de `@`.

**2. Qué variable es cuál.** `afv` lista las variables locales con su posición respecto a `ebp`/`rbp`; `afvd` muestra su valor actual (todo en `0` si el programa no se está ejecutando).

```text
[0x004011d6]> afv
var int32_t var_a0h @ rbp-0xa0     <- unlocked
var int32_t var_9ch @ rbp-0x9c     <- count
var int32_t var_98h @ rbp-0x98     <- check
var int32_t var_94h @ rbp-0x94     <- i
var char *  s1      @ rbp-0x90     <- buf

[0x004011d6]> afvd
var_9ch = 0x00177f74 = 0x00000000
...
```

(Salida de ejemplo: los nombres y offsets pueden variar según tu compilador. Las etiquetas de la derecha las añadí yo.) La que nos interesa es `count`: es la variable que se carga con `mov eax, [count]` justo antes del `add eax, 1`. Con `pdf~var_9ch` ves todos los sitios donde se usa.

**3. El operador `@`.** `comando @ dirección` significa "ejecuta este comando en esa dirección":

| Comando | Qué hace |
|---|---|
| `pd 1 @ 0x00401340` | Muestra 1 instrucción en esa dirección |
| `wa add eax, 100 @ 0x00401340` | Ensambla la instrucción y la escribe ahí |
| `wx 64 @ 0x00401342` | Escribe el byte `64` en esa dirección |

**4. Qué hace `wa`.** Traduce la instrucción a bytes por ti y los escribe. El mensaje de salida te dice qué quedó en el archivo:

```text
[0x004011d6]> wa add eax, 100 @ 0x00401340
INFO: Written 3 byte(s) (add eax, 100) = wx 83c064 @ 0x00401340
```

- `Written 3 byte(s)`: cuántos bytes escribió.
- `wx 83c064 @ 0x00401340`: el equivalente exacto con `wx`.

**Regla:** los bytes escritos deben ser **iguales al tamaño de la instrucción original**. Aquí `add eax, 1` (`83 c0 01`) y `add eax, 100` (`83 c0 64`) miden 3 bytes, así que no se desplaza nada. Si `wa` escribiera más, pisaría la instrucción siguiente; si escribiera menos, quedarían bytes sobrantes (se rellenan con NOP, `90`).

**5. Verificar y guardar.**

```text
> pd 1 @ 0x00401340        # releer lo escrito
> q
```

**Guardar el parche dejando el original intacto:** haz una copia y abre la copia con `-w`.

```bash
cp crackme_addsub64_linux crackme_addsub64_linux_patched    # el original no se toca
r2 -w ./crackme_addsub64_linux_patched                      # -w = modo escritura
```

- Con `-w`, cada `wa`, `wx` o `wv` se escribe **directamente en el archivo**. No hay que confirmar nada: al terminar basta con `q`.
- Sin `-w` el archivo está en solo lectura y `wa` falla con un error de escritura.
- Si abriste el original con `-w` y ya parcheaste, **el original ya quedó modificado**. Recompílalo con los comandos de la sección 4.
- Si trabajas con la caché de escritura (por ejemplo, abriste sin `-w` y activaste `oo+`), `wc` lista los cambios pendientes y **`wci`** los escribe en el archivo abierto. `wc+` no es el comando para guardar y da el error `Invalidate write cache`.

---

## 6. Las 3 rutas de parcheo

### Ruta 1: modificar el ADD del contador

```text
Antes:   add eax, 1     →  83 c0 01
Después: add eax, 100   →  83 c0 64
```

- **Cambio:** `01` → `64` (1 byte, en el inmediato).
- **Efecto:** cada mayúscula suma 100. Con 1 mayúscula: `count = 100`, `check = 95 >= 0` → granted.
- **Requiere:** al menos 1 mayúscula en el input.
- **Por qué `0x64` y no cualquier valor:** en el opcode `83` el inmediato es de 8 bits **con signo** (rango `-128` a `127`, es decir `0x00`-`0x7f` positivo). Un valor como `0xff` equivale a `-1` y *restaría*. Cualquier valor entre `0x05` y `0x7f` vale; con `0x05` una sola mayúscula ya llega justo al umbral.

### Ruta 2: modificar el SUB del umbral (a 0)

```text
Antes:   sub eax, 5     →  83 e8 05
Después: sub eax, 0     →  83 e8 00
```

- **Cambio:** `05` → `00` (1 byte, en el inmediato).
- **Efecto:** `check = count - 0 = count`. Como `count` solo se incrementa, nunca es negativo → `check >= 0` siempre → granted.
- **Requiere:** nada. Cualquier input pasa (incluso vacío).

### Ruta 3: convertir el SUB en ADD

```text
Antes:   sub eax, 5     →  83 e8 05
Después: add eax, 5     →  83 c0 05
```

- **Cambio:** `e8` → `c0` (1 byte, en el ModRM).
- **Efecto:** `check = count + 5 >= 5` siempre → granted.
- **Requiere:** nada. Cualquier input pasa.

> La ruta 3 cambia la **operación** (SUB → ADD) y no el valor. Demuestra que el opcode y el ModRM determinan qué hace la instrucción.

### Resumen de qué byte tocar

| Ruta | Byte a cambiar | Posición dentro de la instrucción | Valor |
|:---:|---|:---:|---|
| 1 | Inmediato del ADD (`83 c0 01`) | +2 | `01` → `64` |
| 2 | Inmediato del SUB (`83 e8 05`) | +2 | `05` → `00` |
| 3 | ModRM del SUB (`83 e8 05`) | +1 | `e8` → `c0` |

---

## 7. Solucionario: Linux 32-bit

| | |
|---|---|
| **Binario** | `crackme_addsub32_linux` |
| **Herramienta** | radare2 |
| **Arquitectura** | i386, `ebp`, argumentos en pila |

> **Nota de verificación:** los listados de la sección 5.1 se obtuvieron compilando la versión Linux 64-bit. En 32-bit se espera el mismo patrón (`mov eax,[ebp-X]` / `add eax,1` / `mov [ebp-X],eax` y `sub eax,5`), con `ebp` en lugar de `rbp`. Confirma siempre las direcciones en tu propio binario.

### 7.1 Localizar las instrucciones y variables

```text
$ cp crackme_addsub32_linux crackme_addsub32_linux_patched   # trabajar sobre una copia
$ r2 -w ./crackme_addsub32_linux_patched
> aaa
> s main
> afv                  # variables locales y sus offsets de ebp
> afvd                 # valores actuales (0 si no se ejecuta)
> pdf~add              # todas las líneas con add
> pdf~sub              # todas las líneas con sub
```

Con `afv` identifica `count` (la variable que se carga antes del `add eax, 1`). En `pdf~add` verás **dos** sumas de 1: la que va con `mov eax, [count]` delante es la tuya; la otra (`add dword [ebp - ...], 1`) es el `i++` y no se toca.

Búsqueda por bytes como alternativa:

```text
> /x 83e805        # SUB del umbral
> /x 83c001        # ADD del contador (descarta el de i++)
```

Llama **`ADDR_ADD`** a la dirección del `add eax, 1` y **`ADDR_SUB`** a la del `sub eax, 5`.

### 7.2 Ruta 1: parchear el ADD

```text
> wa add eax, 100 @ ADDR_ADD
INFO: Written 3 byte(s) (add eax, 100) = wx 83c064 @ ADDR_ADD
> pd 1 @ ADDR_ADD
```

Comprueba que dice `Written 3 byte(s)`. Equivale a `wx 64 @ ADDR_ADD+2`.

### 7.3 Ruta 2: parchear el SUB (a 0)

```text
> wa sub eax, 0 @ ADDR_SUB
INFO: Written 3 byte(s) (sub eax, 0) = wx 83e800 @ ADDR_SUB
> pd 1 @ ADDR_SUB
```

Equivale a `wx 00 @ ADDR_SUB+2`.

### 7.4 Ruta 3: parchear el SUB → ADD

```text
> wa add eax, 5 @ ADDR_SUB
INFO: Written 3 byte(s) (add eax, 5) = wx 83c005 @ ADDR_SUB
> pd 1 @ ADDR_SUB
```

Equivale a `wx c0 @ ADDR_SUB+1`.

> Aplica **solo una** ruta por copia del binario. Para probar las tres, haz una copia por ruta (`cp crackme_addsub32_linux p1`, `p2`, `p3`) y parchea cada una por separado.

### 7.5 Guardar y ejecutar

**Guardar.** Como abriste la copia con `-w`, cada `wa` ya se escribe en el archivo. Antes de salir, comprueba que no quede nada pendiente en la caché:

```text
> wc         # lista cambios pendientes; si no lista nada, ya está todo escrito
> wci        # solo si wc listó cambios: los escribe en el archivo
> q          # salir
```

**Comprobar que se guardó.** Compara la copia con el original; `cmp -l` imprime una línea por cada byte distinto (posición en decimal empezando en 1, y los valores en octal):

```bash
cmp -l crackme_addsub32_linux crackme_addsub32_linux_patched
# ruta 1 (ADD):      <pos>   1 144     (01 -> 64, en octal)
# ruta 2 (SUB a 0):  <pos>   5   0     (05 -> 00)
# ruta 3 (SUB->ADD): <pos> 350 300     (e8 -> c0, en octal)
```

Debe aparecer **una única línea** con el byte que cambiaste (los valores salen en octal: `0x64` = `144`, `0xe8` = `350`, `0xc0` = `300`). Si no sale nada, el parche no se escribió en el archivo.

**Ejecutar.**

```bash
chmod +x crackme_addsub32_linux_patched
echo "loquesea" | ./crackme_addsub32_linux_patched
# → Password: [+] Access granted. Welcome.    (rutas 2 y 3)
```

---

## 8. Solucionario: Linux 64-bit

| | |
|---|---|
| **Binario** | `crackme_addsub64_linux` |
| **Herramienta** | radare2 |
| **Arquitectura** | x86-64, `rbp`, SysV AMD64 |

> **Nota:** aunque sea 64-bit, `count` es `int` (32 bits), así que gcc usa `eax` para la aritmética. El `sub eax, 5` es idéntico al de 32-bit: `83 e8 05`. Por eso los bytes de los parches son los mismos.

### 8.1 Localizar las instrucciones y variables

```text
$ cp crackme_addsub64_linux crackme_addsub64_linux_patched   # trabajar sobre una copia
$ r2 -w ./crackme_addsub64_linux_patched
> aaa
> s main
> afv
> afvd
> pdf~add
> pdf~sub
```

Con el binario de ejemplo de la sección 5.1:

```text
[0x004011d6]> pdf~add
0x00401340   83c001           add eax, 1                   <- ADD del contador
0x00401349   83856cffffff01   add dword [rbp - 0x94], 1    <- i++  (NO tocar)

[0x004011d6]> pdf~sub
0x0040136a   83e805           sub eax, 5                   <- SUB del umbral
```

(Tus direcciones pueden variar; usa las que muestre tu `pdf`.)

### 8.2 Ruta 1: parchear el ADD

```text
> wa add eax, 100 @ 0x00401340
INFO: Written 3 byte(s) (add eax, 100) = wx 83c064 @ 0x00401340
> pd 1 @ 0x00401340
```

Equivale a `wx 64 @ 0x00401342` (inmediato en `0x00401340 + 2`).

### 8.3 Ruta 2: parchear el SUB (a 0)

```text
> wa sub eax, 0 @ 0x0040136a
INFO: Written 3 byte(s) (sub eax, 0) = wx 83e800 @ 0x0040136a
> pd 1 @ 0x0040136a
```

Equivale a `wx 00 @ 0x0040136c` (inmediato en `0x0040136a + 2`).

### 8.4 Ruta 3: parchear el SUB → ADD

```text
> wa add eax, 5 @ 0x0040136a
INFO: Written 3 byte(s) (add eax, 5) = wx 83c005 @ 0x0040136a
> pd 1 @ 0x0040136a
```

Equivale a `wx c0 @ 0x0040136b` (ModRM en `0x0040136a + 1`).

### 8.5 Guardar y ejecutar

**Guardar.** Como abriste la copia con `-w`, cada `wa` ya se escribe en el archivo. Antes de salir, comprueba que no quede nada pendiente en la caché:

```text
> wc         # lista cambios pendientes; si no lista nada, ya está todo escrito
> wci        # solo si wc listó cambios: los escribe en el archivo
> q          # salir
```

**Comprobar que se guardó.** Compara la copia con el original; `cmp -l` imprime una línea por cada byte distinto (posición en decimal empezando en 1, y los valores en octal):

```bash
cmp -l crackme_addsub64_linux crackme_addsub64_linux_patched
# ruta 1 (ADD):      <pos>   1 144     (01 -> 64, en octal)
# ruta 2 (SUB a 0):  <pos>   5   0     (05 -> 00)
# ruta 3 (SUB->ADD): <pos> 350 300     (e8 -> c0, en octal)
```

Debe aparecer **una única línea** con el byte que cambiaste (los valores salen en octal: `0x64` = `144`, `0xe8` = `350`, `0xc0` = `300`). Si no sale nada, el parche no se escribió en el archivo.

**Ejecutar.**

```bash
chmod +x crackme_addsub64_linux_patched
echo "loquesea" | ./crackme_addsub64_linux_patched
# → Password: [+] Access granted. Welcome.    (rutas 2 y 3)
```

---

## 9. Solucionario: Windows 32-bit

| | |
|---|---|
| **Binario** | `crackme_addsub32.exe` |
| **Herramienta** | **x32dbg** (x64dbg rechaza PE32) |
| **Arquitectura** | i386, cdecl, `ebp` |

### 9.1 Abrir e ir a `main`

1. `x32dbg` → **File → Open** → `crackme_addsub32.exe`.
2. **Ctrl+G** → `main` → Enter.

### 9.2 Localizar las instrucciones

En el panel de desensamblado busca:

```asm
mov eax, dword ptr ss:[ebp-0x??]
add eax, 1
mov dword ptr ss:[ebp-0x??], eax
...
sub eax, 5
```

> **Truco:** `Ctrl+F` → `add eax, 1` y comprueba que quede **entre** un `mov eax,[ebp-..]` y un `mov [ebp-..],eax`. Luego `Ctrl+F` → `sub eax, 5`. O usa la búsqueda binaria (**Find Pattern**, `Ctrl+B`) con `83 E8 05`.
>
> Recuerda la trampa: hay otro `add dword ptr ss:[ebp-..], 1` que es el `i++`. **No es ese.**

### 9.3 Ruta 1: parchear el ADD

1. Clic derecho sobre `add eax, 1` → **Assemble** (o `Espacio`).
2. Escribe: `add eax, 100`.
3. Enter.

### 9.4 Ruta 2: parchear el SUB (a 0)

1. Clic derecho sobre `sub eax, 5` → **Assemble**.
2. Escribe: `sub eax, 0`.
3. Enter.

### 9.5 Ruta 3: parchear el SUB → ADD

1. Clic derecho sobre `sub eax, 5` → **Assemble**.
2. Escribe: `add eax, 5`.
3. Enter.

x32dbg regenera los bytes automáticamente: `83 e8 05` → `83 c0 05`. Verás el cambio en el panel de bytes.

> Las instrucciones nuevas miden lo mismo que las originales (3 bytes), así que no se desplaza nada del código que sigue.

### 9.6 Ejecutar y guardar

1. **F9**.
2. Escribe cualquier password.
3. Salida esperada: `[+] Access granted. Welcome.`
4. Clic derecho → **Patches** → **Save file** → `crackme_addsub32_patched.exe`.

---

## 10. Solucionario: Windows 64-bit

| | |
|---|---|
| **Binario** | `crackme_addsub64.exe` |
| **Herramienta** | **x64dbg** |
| **Arquitectura** | x86-64, MS x64, `rbp` |

### 10.1 Abrir e ir a `main`

1. `x64dbg` → **File → Open** → `crackme_addsub64.exe`.
2. **Ctrl+G** → `main` → Enter.

### 10.2 Localizar las instrucciones

```asm
mov eax, dword ptr ss:[rbp-0x??]
add eax, 1
mov dword ptr ss:[rbp-0x??], eax
...
sub eax, 5
```

> **Nota:** aunque sea 64-bit, `count` es `int` (32 bits), así que la aritmética usa `eax` y `dword ptr`. El `sub eax, 5` es idéntico al de 32-bit: `83 e8 05`.

### 10.3 Ruta 1: parchear el ADD

1. Clic derecho sobre `add eax, 1` → **Assemble**.
2. Escribe: `add eax, 100`.
3. Enter.

### 10.4 Ruta 2: parchear el SUB (a 0)

1. Clic derecho sobre `sub eax, 5` → **Assemble**.
2. Escribe: `sub eax, 0`.
3. Enter.

### 10.5 Ruta 3: parchear el SUB → ADD

1. Clic derecho sobre `sub eax, 5` → **Assemble**.
2. Escribe: `add eax, 5`.
3. Enter.

### 10.6 Ejecutar y guardar

1. **F9**.
2. Escribe cualquier password.
3. Salida esperada: `[+] Access granted. Welcome.`
4. Clic derecho → **Patches** → **Save file** → `crackme_addsub64_patched.exe`.

---

## 11. Parchear sin debugger (opcional)

Si prefieres no abrir un debugger, puedes editar el archivo directamente. En un ELF no-PIE como el de Linux 64-bit compilado con `-no-pie`, el **offset en el archivo** de una dirección del código es `dirección - 0x400000` (comprobado con `readelf -lW`: el primer segmento `LOAD` mapea el offset 0 en `0x400000`).

| Dirección virtual | Offset en archivo |
|---|---|
| `0x00401340` (ADD) | `0x1340` |
| `0x0040136a` (SUB) | `0x136a` |

Ejemplo con Python para la **ruta 3** (`e8` → `c0`):

```python
# parchear.py
with open("crackme_addsub64_linux", "rb") as f:
    data = bytearray(f.read())

off = 0x136a              # offset de "sub eax, 5" en el archivo
assert data[off:off+3] == bytes([0x83, 0xe8, 0x05]), "no es el SUB esperado"

data[off + 1] = 0xc0      # ModRM: SUB -> ADD
open("crackme_addsub64_linux_p3", "wb").write(data)
```

```bash
chmod +x crackme_addsub64_linux_p3
echo "xyz" | ./crackme_addsub64_linux_p3     # → Access granted
```

El `assert` evita parchear el sitio equivocado si el binario no coincide. Para las rutas 1 y 2 cambia respectivamente el byte `off_add + 2` a `0x64` y el byte `off + 2` a `0x00`.

> En Windows (PE) la conversión dirección → offset depende de las secciones (`objdump -h`). Para PE es más cómodo usar x32dbg/x64dbg con **Patches → Save file**.

---

## 12. Tabla comparativa de los 4 casos

| Aspecto | Linux 32 | Linux 64 | Windows 32 | Windows 64 |
|---|---|---|---|---|
| **Formato** | ELF32 | ELF64 | PE32 | PE32+ |
| **Registro base** | `ebp` | `rbp` | `ebp` | `rbp` |
| **Debugger** | r2 | r2 | x32dbg | x64dbg |
| **ADD del contador** | `83 c0 01` | `83 c0 01` | `83 c0 01` | `83 c0 01` |
| **SUB del umbral** | `83 e8 05` | `83 e8 05` | `83 e8 05` | `83 e8 05` |
| **Parche 1 (ADD)** | `01` → `64` (+2) | idem | idem | idem |
| **Parche 2 (SUB → 0)** | `05` → `00` (+2) | idem | idem | idem |
| **Parche 3 (SUB → ADD)** | `e8` → `c0` (+1) | idem | idem | idem |

**Lo que NO cambia:** el encoding de las instrucciones aritméticas (`83 c0 01`, `83 e8 05`) es idéntico en los 4 targets, porque la aritmética usa `eax` de 32 bits incluso en 64-bit (`int` = 32 bits).

**Lo que SÍ cambia:** el registro base (`ebp`/`rbp`), los desplazamientos de las variables, la dirección concreta de cada instrucción y el debugger.

---

## 13. Verificación cruzada

Después de parchear (con cualquiera de las 3 rutas), prueba:

```bash
# Linux
echo "xyz"   | ./crackme_addsub64_linux_patched   # → granted (rutas 2 y 3)
echo "ABCDE" | ./crackme_addsub64_linux_patched   # → granted (siempre)
echo ""      | ./crackme_addsub64_linux_patched   # → granted (rutas 2 y 3)

# Windows (Wine)
echo "xyz"   | wine crackme_addsub64_patched.exe   # → granted (rutas 2 y 3)
```

Y los originales (sin parchear):

```bash
echo "ABCDE" | ./crackme_addsub64_linux   # → granted
echo "ABC"   | ./crackme_addsub64_linux   # → denied
echo "HELLO" | ./crackme_addsub64_linux   # → granted
echo "hello" | ./crackme_addsub64_linux   # → denied
```

> **Sobre la ruta 1:** el parche `add eax, 100` sigue exigiendo al menos 1 mayúscula. Con `xyz` (sin mayúsculas) seguirá dando denied. Es lo esperado: con la ruta 1 no pasa cualquier input, solo se exige menos.

---

## 14. Troubleshooting

| Síntoma | Causa probable | Solución |
|---|---|---|
| Tras parchear, casi todo da denied | Parcheaste el `add ... , 1` del `i++` en lugar del del contador | Revierte y localiza el `add eax, 1` que está entre `mov eax,[count]` y `mov [count],eax` (sección 5.2) |
| No encuentro `add eax, 1` | gcc usó `inc` o `add` directo a memoria | Busca `inc` (`ff c0` / `ff 45 XX`) o `83 45 XX 01` y ajusta el offset del inmediato (+3 o +6) |
| El `add` es `83 85 ...` (disp32) | Offset de variable grande (`buf[128]` empuja el frame) | El inmediato está en +6, no en +3 |
| El `sub` es `83 ad ...` o `83 6d ...` | gcc operó directamente sobre memoria | Para la ruta 3 cambia `ad`→`85` o `6d`→`45` (ver sección 15) |
| `wa` da error | Sintaxis o alias de variable | Usa `e asm.syntax=intel` y `[ebp-0x??]` (no `[var_XXh]`) |
| `wc+` da *Invalidate write cache* | `wc+` no es el comando para guardar | Con `r2 -w` no hace falta guardar: los cambios ya están en el archivo. Si usas la caché, usa `wci` |
| x32dbg rechaza el `.exe` | Es de 64-bit | Usa x64dbg |
| x64dbg rechaza el `.exe` | Es de 32-bit | Usa x32dbg |
| El parche no persiste en Windows | No guardaste desde Patches | `Ctrl+P` → **Save file** |
| El `.exe` pide DLLs | Faltó `-static` | Recompila con `-static` |
| El binario Linux parcheado no ejecuta | Perdió el permiso de ejecución | `chmod +x` |

---

## 15. Encodings de ADD/SUB

### ADD r/m32, imm8: opcode `83 /0 ib`

| Instrucción | ModRM | Bytes | Inmediato en |
|---|---|---|:---:|
| `add eax, 1` | `c0` (mod=11, reg=0, rm=0) | `83 c0 01` | +2 |
| `add ecx, 1` | `c1` | `83 c1 01` | +2 |
| `add edx, 1` | `c2` | `83 c2 01` | +2 |
| `add dword [ebp-8], 1` | `45` (mod=01, reg=0, rm=5) | `83 45 f8 01` | +3 |
| `add dword [ebp-0x94], 1` | `85` (mod=10, reg=0, rm=5) | `83 85 6c ff ff ff 01` | +6 |

### SUB r/m32, imm8: opcode `83 /5 ib`

| Instrucción | ModRM | Bytes | Inmediato en |
|---|---|---|:---:|
| `sub eax, 5` | `e8` (mod=11, reg=5, rm=0) | `83 e8 05` | +2 |
| `sub ecx, 5` | `e9` | `83 e9 05` | +2 |
| `sub edx, 5` | `ea` | `83 ea 05` | +2 |
| `sub dword [ebp-0xc], 5` | `6d` (mod=01, reg=5, rm=5) | `83 6d f4 05` | +3 |

### El bit que decide ADD vs SUB: el campo `reg` del ModRM

```text
ModRM = mod (2 bits) | reg (3 bits) | rm (3 bits)
```

| `reg` | Operación (opcode `83`) |
|:---:|---|
| `000` | ADD |
| `101` | SUB |

En `83 e8 05`:

- `e8` = `11 101 000` → mod=11 (registro), reg=101 (SUB), rm=000 (eax).
- Cambiar `e8` → `c0` (`11 000 000`) → reg=000 (ADD) → `add eax, 5`.

Ese es el byte que cambias en la ruta 3: un solo byte y el SUB se convierte en ADD.

**Si el SUB opera sobre memoria:** el mismo truco funciona cambiando el bit del `reg`. Por ejemplo `6d` (`01 101 101`) → `45` (`01 000 101`), y `ad` (`10 101 101`) → `85` (`10 000 101`).

### Inmediato con signo (imm8 sign-extended)

El opcode `83` lleva un inmediato de **8 bits** que la CPU extiende con signo a 32 bits antes de operar.

| Byte | Valor interpretado |
|:---:|---|
| `00` - `7f` | 0 a 127 |
| `80` - `ff` | -128 a -1 |

Por eso en la ruta 1 se usa `0x64` (100): es positivo. Con `0xff` el `ADD` restaría 1.

### Little-endian

x86 es little-endian. El inmediato `5` en un `disp32` o `imm32` se escribe `05 00 00 00` (4 bytes), pero en `83 e8 05` solo ocupa 1 byte porque el opcode `83` indica "inmediato de 8 bits con extensión de signo". Por eso el parche es un único byte.