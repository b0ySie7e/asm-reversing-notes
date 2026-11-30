# Crackme: guía completa de compilación y parcheo

> **Objetivo:** compilar el mismo crackme en 4 targets (Linux/Windows × 32/64 bits) y parchearlos cambiando **un solo `mov`** en ensamblador.
>
> **Nivel:** principiante con bases de C y ensamblador.
>
> **Herramientas:** `gcc`, MinGW-w64, `radare2`, `gdb`, `x32dbg`, `x64dbg`, `objdump`.

---

## Índice

1. [El código fuente](#1-el-código-fuente)
2. [Compilación de los 4 binarios](#2-compilación-de-los-4-binarios)
3. [Método universal para localizar el `mov`](#3-método-universal-para-localizar-el-mov)
4. [Solucionario: Linux 32-bit](#4-solucionario-linux-32-bit)
5. [Solucionario: Linux 64-bit](#5-solucionario-linux-64-bit)
6. [Solucionario: Windows 32-bit](#6-solucionario-windows-32-bit)
7. [Solucionario: Windows 64-bit](#7-solucionario-windows-64-bit)
8. [Tabla comparativa de los 4 casos](#8-tabla-comparativa-de-los-4-casos)
9. [Verificación cruzada](#9-verificación-cruzada)
10. [Troubleshooting](#10-troubleshooting)
11. [Resumen del flujo](#11-resumen-del-flujo)
12. [Apéndices](#apéndices)

---

## 1. El código fuente

Guárdalo como `crackme.c`:

```c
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
    volatile int unlocked = 0;   /* <-- el mov que vas a parchear */

    printf("Password: ");
    fflush(stdout);
    if (!fgets(buf, sizeof(buf), stdin)) return 1;
    buf[strcspn(buf, "\n")] = '\0';

    if (fnv1a(buf) == 0x1a47e90bu) {  /* hash de "abc" */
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

| Dato | Valor |
|---|---|
| Password real | `abc` (no la necesitas: el objetivo es parchear) |
| Hash FNV-1a de `abc` | `0x1a47e90b` |

---

## 2. Compilación de los 4 binarios

### 2.1 Instalar toolchains (Linux)

```bash
sudo apt install gcc gcc-multilib mingw-w64
```

Con eso tienes:

| Comando | Genera |
|---|---|
| `gcc` | Linux 64-bit |
| `gcc -m32` | Linux 32-bit |
| `x86_64-w64-mingw32-gcc` | Windows 64-bit |
| `i686-w64-mingw32-gcc` | Windows 32-bit |

**Si compilas desde Windows**, instala [MSYS2](https://www.msys2.org/) y luego:

```bash
pacman -S mingw-w64-x86_64-gcc mingw-w64-i686-gcc
```

### 2.2 Los 4 comandos

```bash
# ─── Linux 64-bit (ELF64) ─────────────────────────────
gcc -O0 -fno-inline -no-pie -o crackme64_linux crackme.c

# ─── Linux 32-bit (ELF32) ─────────────────────────────
gcc -m32 -O0 -fno-inline -no-pie -o crackme32_linux crackme.c

# ─── Windows 64-bit (PE32+) ───────────────────────────
x86_64-w64-mingw32-gcc -O0 -fno-inline -static -no-pie \
    -o crackme64.exe crackme.c

# ─── Windows 32-bit (PE32) ────────────────────────────
i686-w64-mingw32-gcc -O0 -fno-inline -static -no-pie \
    -o crackme32.exe crackme.c
```

### 2.3 Flags explicadas

| Flag | Por qué |
|---|---|
| `-O0` | Sin optimizar: código lineal, `unlocked` se mantiene en pila con su `mov`. |
| `-fno-inline` | Evita que `fnv1a` se inlinee; verás el `call` claramente. |
| `-no-pie` | Direcciones fijas → parcheo trivial. |
| `-m32` | Fuerza 32-bit en Linux. |
| `-static` | En Windows evita dependencias DLL (`libgcc_s_seh-1.dll`, etc.). **Imprescindible.** |

### 2.4 Verificación

```bash
file crackme*
```

Salida esperada:

```text
crackme32.exe:   PE32 executable (console) Intel 80386, for MS Windows
crackme64.exe:   PE32+ executable (console) x86-64, for MS Windows
crackme32_linux: ELF 32-bit LSB executable, Intel 80386, ...
crackme64_linux: ELF 64-bit LSB executable, x86-64, ...
```

### 2.5 Prueba rápida (antes de parchear)

```bash
# Linux
echo "abc" | ./crackme64_linux     # → Access granted
echo "xyz" | ./crackme64_linux     # → Access denied

# Windows (con Wine)
echo "abc" | wine crackme64.exe    # → Access granted
echo "xyz" | wine crackme64.exe    # → Access denied
```

---

## 3. Método para localizar el `mov`

Antes de abrir el debugger, localiza la instrucción con `objdump` (o `ndisasm`). Conceptualmente es idéntico para los 4:

```bash
# Linux (ELF)
objdump -d -M intel crackme32_linux | sed -n '/<main>:/,/^$/p'
objdump -d -M intel crackme64_linux | sed -n '/<main>:/,/^$/p'

# Windows (PE) — desde Linux
i686-w64-mingw32-objdump   -d -M intel crackme32.exe | sed -n '/<main>:/,/^$/p'
x86_64-w64-mingw32-objdump -d -M intel crackme64.exe | sed -n '/<main>:/,/^$/p'
```

Busca la línea:

```asm
mov  DWORD PTR [ebp-0x??], 0x0    ; 32-bit
mov  DWORD PTR [rbp-0x??], 0x0    ; 64-bit
```

### Patrones de bytes

El patrón es siempre uno de estos dos:

| Patrón de bytes | Significado | Offset del inmediato |
|---|---|:---:|
| `c7 45 XX 00 00 00 00` | `mov dword [rbp/ebp + disp8], 0` | **+3** |
| `c7 85 XX XX XX XX 00 00 00 00` | `mov dword [rbp/ebp + disp32], 0` | **+6** |

- `XX` = *displacement* (offset de `unlocked` desde `ebp`/`rbp`).
- Los `00 00 00 00` finales son el inmediato `0`.
- **El parche siempre es cambiar el primer `00` del inmediato por `01`.**

Una vez tengas la dirección del `mov` (la que precede a `c7 45` o `c7 85`), anótala: es la que usarás en el debugger.

### Cómo distinguir disp8 vs disp32

| Instrucción | Bytes | ModRM | Inmediato en |
|---|---|---|:---:|
| `mov dword [rbp-4], 0` | `c7 45 fc 00 00 00 00` | `45` (mod=01) | +3 |
| `mov dword [ebp-0x8c], 0` | `c7 85 74 ff ff ff 00 00 00 00` | `85` (mod=10) | +6 |

> **Regla:** `c7 45` → disp8 → inmediato en **+3**. `c7 85` → disp32 → inmediato en **+6**.

---

## 4. Solucionario: Linux 32-bit

| | |
|---|---|
| **Binario** | `crackme32_linux` |
| **Herramienta** | radare2 (o gdb) |
| **Arquitectura** | i386, cdecl, `ebp`, argumentos en pila |

### 4.1 Localizar el `mov`

```bash
r2 -w ./crackme32_linux
> aaa
> s main
> afv
> pdf~var_
```

`afv` te mostrará algo como:

```text
var int32_t var_8ch @ ebp-0x8c     ← unlocked
var int32_t var_88h @ ebp-0x88     ← buf
```

Y `pdf` te mostrará la instrucción:

```asm
0x08049235   c78574ffffff00000000   mov dword [var_8ch], 0
```

- **Dirección del `mov`:** `0x08049235`
- **Bytes:** `c7 85 74 ff ff ff 00 00 00 00`
- **Tipo:** disp32 (`-0x8c` no cabe en 1 byte) → inmediato en **+6**.

### 4.2 Parchear

```bash
# Opción A: wa (ensamblar)
> wa mov dword [ebp - 0x8c], 1 @ 0x08049235

# Opción B: wv (escribir valor)
> wv 1 @ 0x0804923b          # 0x08049235 + 6

# Opción C: wx (bytes crudos)
> wx 01 @ 0x0804923b
```

### 4.3 Verificar

```bash
> pd 1 @ 0x08049235
# → 0x08049235  c78574ffffff01000000  mov dword [var_8ch], 1
```

### 4.4 Guardar y ejecutar

```bash
> wc+                          # commit al archivo
> q

chmod +x crackme32_linux
echo "loquesea" | ./crackme32_linux
# → Password: [+] Access granted. Welcome.
```

> **Nota:** en radare2 moderno `wc+` es el *commit*. Si tu versión usa `wcf`, sería `wcf crackme32_linux` para guardar en archivo nuevo. Verifica con `wc?`.

---

## 5. Solucionario: Linux 64-bit

| | |
|---|---|
| **Binario** | `crackme64_linux` |
| **Herramienta** | radare2 (o gdb) |
| **Arquitectura** | x86-64, SysV AMD64, `rbp`, argumentos en registros (`rdi`, `rsi`, …) |

### 5.1 Localizar el `mov`

```bash
r2 -w ./crackme64_linux
> aaa
> s main
> afv
> pdf~var_
```

`afv` te mostrará:

```text
var int32_t var_4h @ rbp-0x4      ← unlocked
var char buf[128] @ rbp-0x90      ← buf
```

Y `pdf`:

```asm
0x004011f9   c745fc00000000   mov dword [rbp - 4], 0
```

- **Dirección del `mov`:** `0x004011f9` (puede variar)
- **Bytes:** `c7 45 fc 00 00 00 00`
- **Tipo:** disp8 (`-4` cabe en 1 byte) → inmediato en **+3**.

### 5.2 Parchear

```bash
# Opción A: wa
> wa mov dword [rbp - 4], 1 @ 0x004011f9

# Opción B: wv
> wv 1 @ 0x004011fc          # 0x004011f9 + 3

# Opción C: wx
> wx 01 @ 0x004011fc
```

### 5.3 Verificar

```bash
> pd 1 @ 0x004011f9
# → 0x004011f9  c745fc01000000  mov dword [rbp - 4], 1
```

### 5.4 Guardar y ejecutar

```bash
> wc+
> q

chmod +x crackme64_linux
echo "loquesea" | ./crackme64_linux
# → Password: [+] Access granted. Welcome.
```

---

## 6. Solucionario: Windows 32-bit

| | |
|---|---|
| **Binario** | `crackme32.exe` |
| **Herramienta** | **x32dbg** (no x64dbg: rechaza PE32) |
| **Arquitectura** | i386, cdecl, `ebp`, argumentos en pila (igual que Linux 32) |
| **Formato** | PE32, base por defecto `0x00400000` |

### 6.1 Abrir

`x32dbg` → **File → Open** → selecciona `crackme32.exe`.
El debugger para en el *entry point* (no en `main`).

### 6.2 Ir a `main`

Pulsa **Ctrl+G** → escribe `main` → Enter.

> Si no lo encuentra (binario sin símbolos), busca el entry point y sigue la llamada hacia `main`. Con MinGW suele haber símbolo `main`.
>
> Alternativa: **Ctrl+G** → escribe la dirección que viste en `objdump` → Enter.

### 6.3 Localizar el `mov`

En el panel de desensamblado, busca:

```asm
mov dword ptr ss:[ebp-0x??], 0
```

Patrones posibles:

- `C7 45 XX 00 00 00 00` → disp8 → inmediato en **+3**.
- `C7 85 XX XX XX XX 00 00 00 00` → disp32 → inmediato en **+6**.

> **Truco:** `Ctrl+F` dentro del disasm → escribe `mov dword ptr ss:[ebp` → busca hacia abajo hasta encontrar el que pone `0` (no el que pone `1`).

### 6.4 Parchear (con Assemble)

1. Clic derecho sobre la línea `mov dword ptr ss:[ebp-0x??], 0`.
2. **Assemble** (o selecciona y pulsa **Espacio**).
3. Escribe (con el mismo offset que viste):

   ```asm
   mov dword ptr ss:[ebp-0x??], 1
   ```

4. Enter. El debugger muestra el cambio de bytes: `... 00 00 00 00` → `... 01 00 00 00`.

### 6.5 Verificar

En el panel de desensamblado, la instrucción ahora dice `mov dword ptr ss:[ebp-0x??], 1`. El byte del inmediato es `01`.

### 6.6 Ejecutar y probar

1. **F9** (Run).
2. Escribe cualquier cosa + Enter.
3. Salida esperada: `[+] Access granted. Welcome.`

### 6.7 Guardar el parche (persistir)

El parche en memoria se pierde al cerrar. Para persistirlo:

1. Clic derecho en el disasm → **Patches** (o **Ctrl+P**).
2. Verás la lista de cambios (la instrucción parcheada).
3. Botón **Save file** → guarda como `crackme32_patched.exe`.
4. Prueba el `.exe` parcheado **fuera del debugger**.

> **Importante:** con `-no-pie -static` el `.exe` tiene direcciones fijas (base `0x00400000`). Si hubieras usado `-Wl,--dynamicbase`, ASLR cambiaría las direcciones en cada ejecución y el parche en disco requeriría recalcular offsets. Por eso usamos `-no-pie`.

---

## 7. Solucionario: Windows 64-bit

| | |
|---|---|
| **Binario** | `crackme64.exe` |
| **Herramienta** | **x64dbg** (para PE32+) |
| **Arquitectura** | x86-64, Microsoft x64 (`rcx`, `rdx`, `r8`, `r9`), `rbp` |
| **Formato** | PE32+, base por defecto `0x140000000` |

### 7.1 Abrir

`x64dbg` → **File → Open** → selecciona `crackme64.exe`.
Para en el entry point (`0x140001000` o similar).

### 7.2 Ir a `main`

**Ctrl+G** → `main` → Enter.
Si no hay símbolo: **Ctrl+G** → la dirección de `objdump` → Enter.

### 7.3 Localizar el `mov`

Busca:

```asm
mov dword ptr ss:[rbp-0x??], 0
```

Patrones:

- `C7 45 XX 00 00 00 00` → disp8 → inmediato en **+3**.
- `C7 85 XX XX XX XX 00 00 00 00` → disp32 → inmediato en **+6**.

> En Windows x64, MinGW suele colocar `unlocked` en `[rbp-4]` (disp8), pero puede variar. Verifica con el `objdump` previo.

### 7.4 Parchear

1. Clic derecho → **Assemble** (o **Espacio**).
2. Escribe:

   ```asm
   mov dword ptr ss:[rbp-0x??], 1
   ```

3. Enter.

### 7.5 Ejecutar y probar

1. **F9**.
2. Escribe cualquier password.
3. Salida: `[+] Access granted. Welcome.`

### 7.6 Guardar

Clic derecho → **Patches** → **Save file** → guarda como `crackme64_patched.exe`.

---

## 8. Tabla comparativa de los 4 casos

| Aspecto | Linux 32 | Linux 64 | Windows 32 | Windows 64 |
|---|---|---|---|---|
| **Formato** | ELF32 | ELF64 | PE32 | PE32+ |
| **Registro base** | `ebp` | `rbp` | `ebp` | `rbp` |
| **Args a funciones** | pila (`push`) | `rdi, rsi, rdx…` | pila (`push`) | `rcx, rdx, r8, r9` |
| **ABI** | cdecl / SysV i386 | SysV AMD64 | cdecl | MS x64 |
| **Debugger** | r2 / gdb | r2 / gdb | x32dbg | x64dbg |
| **Base típica** | `0x08048000` | `0x00400000` | `0x00400000` | `0x140000000` |
| **Patrón del `mov`** | `c7 85 74 ff ff ff 00…` | `c7 45 fc 00…` | `c7 45 XX 00…` o `c7 85…` | `c7 45 XX 00…` o `c7 85…` |
| **Offset del inmediato** | +6 (disp32) | +3 (disp8) | según disp | según disp |
| **Parche** | `01` en mov+6 | `01` en mov+3 | `01` en mov+3 o +6 | `01` en mov+3 o +6 |

**Lo que NO cambia entre los 4:** el patrón `c7 45` / `c7 85` y el hecho de que el parche es cambiar el primer byte del inmediato de `00` a `01`.

**Lo que SÍ cambia:** el registro base (`ebp`/`rbp`), la calling convention, el formato del archivo y las direcciones concretas.

---

## 9. Verificación cruzada

*(Opcional, muy recomendable.)* Después de parchear los 4, ejecútalos con `xyz` (incorrecto) y con `abc` (correcto). **Todos** deben dar `Access granted` en ambos casos, porque el `mov` inicial ya vale `1`.

```bash
# Linux
echo "xyz" | ./crackme32_linux   # → granted
echo "xyz" | ./crackme64_linux   # → granted

# Windows (Wine)
echo "xyz" | wine crackme32.exe   # → granted
echo "xyz" | wine crackme64.exe   # → granted
```

Los **originales** (sin parchear) deben seguir dando `denied` con `xyz` y `granted` con `abc`. Si el original cambia de comportamiento, algo se corrompió: vuelve a compilar.

---

## 10. Troubleshooting

| Síntoma | Causa probable | Solución |
|---|---|---|
| `wa` da *Cannot assemble* | Sintaxis AT&T o alias de variable | Usa `e asm.syntax=intel` y `[ebp-0x??]` (no `[var_XXh]`) |
| `wc` da *Invalid subcommand* | Tu versión de r2 usa otro nombre | Prueba `wc+`, `wcf <archivo>` o `wB` |
| `objdump` no muestra `<main>` | Binario sin símbolos | Busca por el patrón `c7 45` / `c7 85` directamente |
| x32dbg rechaza el `.exe` | Es de 64-bit | Usa x64dbg |
| x64dbg rechaza el `.exe` | Es de 32-bit | Usa x32dbg |
| El `.exe` parcheado pide DLLs | Faltó `-static` | Recompila con `-static` |
| El `.exe` no arranca en otra máquina | Faltó `-static` | Recompila con `-static` |
| El parche no persiste | No usaste *Patches → Save file* | Guarda desde el menú Patches |
| ASLR cambia direcciones en Windows | Se compiló con `--dynamicbase` | Recompila con `-no-pie` |

---

## 11. Resumen del flujo

```text
1. Compilar con el comando del caso.
2. objdump -d -M intel <binario> | sed -n '/<main>:/,/^$/p'
3. Localizar: mov DWORD PTR [ebp/rbp-0x??], 0x0
   - Patrón c7 45 XX 00 00 00 00      → inmediato en +3
   - Patrón c7 85 XX XX XX XX 00...   → inmediato en +6
4. Abrir en el debugger del caso (r2 / gdb / x32dbg / x64dbg).
5. Parchear: cambiar el primer byte del inmediato a 01.
6. Verificar con pd / disasm.
7. Guardar (wc+ / Patches → Save file).
8. Ejecutar con cualquier password → Access granted.
```

---

## Apéndices

### Apéndice A — Cheat sheet de radare2

| Comando | Qué hace |
|---|---|
| `r2 -w binario` | Abrir en modo escritura |
| `r2 -d binario` | Abrir en modo debug |
| `aaa` | Analizar todo |
| `s main` | Ir a `main` |
| `pdf` | Desensamblar función actual |
| `pdf~mov dword` | Filtrar líneas con `mov dword` |
| `afv` | Listar variables locales (tipo, nombre, offset) |
| `afvd` | Mostrar valores actuales de las variables |
| `afvn <viejo> <nuevo>` | Renombrar variable |
| `px N @ addr` | Ver N bytes en hex desde `addr` |
| `pd N @ addr` | Desensamblar N instrucciones desde `addr` |
| `wa "instrucción" @ addr` | Ensamblar y escribir instrucción |
| `wv valor @ addr` | Escribir valor (32/64 bits) |
| `wx <hex> @ addr` | Escribir bytes crudos |
| `wtf` | Ver cambios pendientes (diff) |
| `wc+` | Guardar cambios en el archivo |
| `wcf <archivo>` | Guardar cambios en archivo nuevo |
| `q` | Salir |
| `?` / `cmd?` | Ayuda |

### Apéndice B — Cheat sheet de x64dbg / x32dbg

| Acción | Atajo / menú |
|---|---|
| Abrir binario | File → Open |
| Ir a dirección/símbolo | `Ctrl+G` |
| Buscar en disasm | `Ctrl+F` |
| Assemble instrucción | Clic derecho → Assemble, o `Espacio` |
| Ejecutar | `F9` |
| Step into | `F7` |
| Step over | `F8` |
| Ver patches | `Ctrl+P` o clic derecho → Patches |
| Guardar parche | Patches → Save file |

### Apéndice C — Patrones de bytes de referencia

**`mov dword [mem], 0` (disp8)**

```text
c7 45 XX 00 00 00 00
      ^^
      disp8 (offset desde ebp/rbp)
         ^^^^^^^^^^^
         inmediato = 0
```

Parche: primer `00` del inmediato → `01`: `c7 45 XX 01 00 00 00`.

**`mov dword [mem], 0` (disp32)**

```text
c7 85 XX XX XX XX 00 00 00 00
      ^^^^^^^^^^^
      disp32 (offset desde ebp/rbp)
                  ^^^^^^^^^^^
                  inmediato = 0
```

Parche: primer `00` del inmediato → `01`: `c7 85 XX XX XX XX 01 00 00 00`.

**Endianness** — x86 es *little-endian*: el byte menos significativo va primero.

| Valor | Bytes (little-endian) |
|---|---|
| `0` | `00 00 00 00` |
| `1` | `01 00 00 00` |
| `0x12345678` | `78 56 34 12` |

### Apéndice D — Nota ética y legal

Todo esto es para **investigación, aprendizaje, CTF o laboratorios propios**. No apliques estas técnicas a software ajeno sin permiso explícito. La diferencia entre aprender y delinquir es la autorización.