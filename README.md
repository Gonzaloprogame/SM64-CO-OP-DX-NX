<div align="center">

<img src="port/assets/icon.jpg" width="160" alt="Icono de SM64 Co-op DX">

# SM64 Co-op DX para Nintendo Switch

**Port nativo de [sm64coopdx](https://github.com/coop-deluxe/sm64coopdx) para Switch con CFW: online, mods y 60 FPS.**

![Plataforma](https://img.shields.io/badge/plataforma-Nintendo%20Switch%20(homebrew)-e60012)
[![Última versión](https://img.shields.io/github/v/release/Gonzaloprogame/SM64-CO-OP-DX-NX?label=versi%C3%B3n&color=blue)](https://github.com/Gonzaloprogame/SM64-CO-OP-DX-NX/releases/latest)
![sm64coopdx](https://img.shields.io/badge/sm64coopdx-v1.5.1-green)
![Toolchain](https://img.shields.io/badge/devkitA64%20%2B%20libnx-4.12-lightgrey)

### [⬇️ Descargar la última versión](https://github.com/Gonzaloprogame/SM64-CO-OP-DX-NX/releases/latest)

</div>

Es una compilación del juego para la consola (`.nro` hecho con devkitA64 + libnx), no
un emulador ni streaming. Incluye un instalador con interfaz gráfica que también puede
poner un icono del juego en el menú HOME.

> [!IMPORTANT]
> **No se incluye ningún contenido de Nintendo.** Ni ROMs, ni assets originales, ni
> claves. Necesitas tu propio volcado de **Super Mario 64 (USA)**; el juego extrae los
> gráficos y sonidos de él la primera vez que arranca.

## ✨ Qué funciona

Todo esto está **probado en una consola real**:

| | |
|---|---|
| 🎮 **Juego completo** | Gráficos, audio y controles (Joy-Con, Pro Controller, mandos USB), en portátil y en dock |
| 🌐 **Online** | CoopNet (salas públicas): unirse y **alojar** partidas desde la Switch. También tiene conexión directa por IP (aún sin probar en consola) |
| 🧩 **Mods** | Los mods de Co-op DX, incluido el audio propio de los mods y la descarga de mods al unirse a una sala |
| ⚡ **60 FPS** | Estables, con el límite de FPS ajustable en las opciones |
| 🏠 **Icono en el menú HOME** | El instalador lo crea; abre el juego con toda la memoria, sin pasar por el Homebrew Menu |
| 📦 **Instalador** | Busca y verifica tu ROM, instala, actualiza sin tocar tus partidas y desinstala |

Además: antialiasing (MSAA hasta 4x), teclado del sistema para el chat y los nombres, y
un registro (`log.txt`) con información del fallo si el juego se cierra.

<p align="center">
  <img src="docs/images/installer-main.png" width="49%" alt="Menú principal del instalador">
  <img src="docs/images/installer-home-icon.png" width="49%" alt="Pantalla del icono del menú HOME">
</p>

## 🚀 Instalación rápida

**Necesitas:** una Switch con CFW (Atmosphère + Homebrew Menu), unos 200 MB libres en la
SD y tu volcado de Super Mario 64 **(USA)** en `.z64`, `.v64` o `.n64`.

1. Descarga `sm64coopdx-switch-<versión>.zip` de la [última versión](https://github.com/Gonzaloprogame/SM64-CO-OP-DX-NX/releases/latest) y
   descomprímelo en la raíz de la SD.
2. Copia tu ROM a la SD (por ejemplo a `/roms/n64/`).
3. Abre el Homebrew Menu **manteniendo R al abrir cualquier juego** y ejecuta
   **sm64coopdx installer**.
4. Pulsa **Install**.
5. *(Opcional)* Elige **Add an icon to the HOME menu...** para tener el juego en el menú
   HOME. Necesita las claves de tu consola en `/switch/prod.keys` (de
   [Lockpick_RCM](https://github.com/saneki/Lockpick_RCM)) y sigpatches.

En la misma página están `SHA256SUMS.txt` para comprobar la descarga y el ZIP
`-manual` para instalar sin el instalador. Instalación manual, cómo actualizar, cómo
desinstalar y estructura de la SD: **[docs/INSTALL.md](docs/INSTALL.md)**.

## 🎮 Controles

| Switch | Juego |
|---|---|
| Stick izquierdo | Mover |
| A / B | Saltar / Puñetazo |
| ZL | Agacharse (Z) |
| R / ZR | R (cámara) |
| Stick derecho | Cámara (botones C) |
| + / − | Pausa / Lista de jugadores |
| Clic del stick derecho | Chat |
| Cruceta | Emotes y mods |

Cualquier mando toma el control al pulsar un botón. Se pueden cambiar en
*Options → Controls*.

## 🛠️ Compilar

Solo hace falta **Docker** y **git**; el resto (devkitPro, librerías) va en la imagen.

```sh
git clone --recursive https://github.com/Gonzaloprogame/SM64-CO-OP-DX-NX.git
cd SM64-CO-OP-DX-NX
scripts/build.sh            # todo: dependencias + juego + instalador + ZIP
```

<details>
<summary>Otros objetivos y pruebas</summary>

```sh
scripts/build.sh game       # build/game/sm64coopdx.nro
scripts/build.sh installer  # build/installer/sm64coopdx-installer.nro (y el forwarder)
scripts/build.sh forwarder  # port/forwarder/forwarder.nso + forwarder.npdm
scripts/build.sh package    # build/dist/*.zip + SHA256SUMS.txt
scripts/build.sh clean
```

```sh
make -C installer/tests                       # núcleo del instalador (ASan/UBSan), incluido el icono HOME
make -C port/tests/shaders                    # shaders GLES 2 del renderizador (Mesa + glslang)
bash port/tests/net/build.sh                  # nettest.nro: conexión directa (con port/tests/net/peer.py)
bash port/tests/net/build.sh coopnet          # coopnettest.nro: CoopNet (con port/tests/net/coopnet_peer.sh)
bash port/tests/gfx/build.sh                  # egltest.nro: ventana EGL y antialiasing (framebuffer MSAA)
bash port/tests/crash/build.sh                # crashtest.nro: informe de fallos en el log
bash port/tests/libc/build.sh                 # libctest.nro: rutas NULL sin cerrar el juego
bash port/tests/audio/build.sh                # modaudiotest.nro: audio de los mods
bash port/tests/forwarder/build.sh            # chaintest.nro: el forwarder carga el siguiente programa
python3 scripts/verify_nro.py build/game/sm64coopdx.nro
python3 scripts/verify_nro.py --payload build/installer/sm64coopdx-installer.nro
python3 scripts/symbolize.py log.txt build/src/build/us_pc/sm64coopdx.elf   # direcciones de un fallo -> funciones
```

Paquete del icono HOME con una clave de **prueba** (nunca una real), para hactool o un
emulador:

```sh
cc -O1 -Iinstaller/source/core -o build/make_forwarder_nsp installer/tests/make_forwarder_nsp.c \
   installer/source/core/{forwarder,nca,crypto,hash}.c
build/make_forwarder_nsp port/forwarder/forwarder.nso port/forwarder/forwarder.npdm port/assets/icon.jpg \
   $(python3 -c "import os;print(os.urandom(32).hex())") build/fwd-test.nsp
```

Lista de pruebas en consola: [docs/TESTING.md](docs/TESTING.md).

**Publicar una versión:** sube el número en `port/VERSION`, escribe las notas en
`docs/release-notes/<versión>.md` y, en la pestaña *Actions*, ejecuta **Publicar versión**
([.github/workflows/release.yml](.github/workflows/release.yml)). Compila todo desde cero,
lo verifica y crea la release con los ZIP.

</details>

## 📁 Estructura

```
upstream/        sm64coopdx v1.5.1 (submódulo, commit fijado, sin modificar)
port/overlay/    código nuevo del port (src/pc/switch)
port/patches/    parches por archivo sobre upstream (todo bajo TARGET_SWITCH)
port/forwarder/  programa del icono del menú HOME (basado en nx-hbloader)
deps/            Lua 5.3, libjuice, coopnet (submódulos) + parches para Switch
installer/       instalador .nro (SDL2) y sus pruebas en el PC
scripts/         compilación, empaquetado y verificación
docker/          imagen de compilación (devkitpro/devkita64)
docs/            documentación
```

Para modificar el motor: aplica el port sobre `upstream/`, edita y exporta los parches
con `scripts/export_port.sh`; después restaura el submódulo
(`git -C upstream checkout -- . && rm -rf upstream/src/pc/switch`).

## 📚 Documentación

| | |
|---|---|
| [Instalación](docs/INSTALL.md) | Instalador, icono HOME, instalación manual, actualizar, desinstalar |
| [Solución de problemas](docs/TROUBLESHOOTING.md) | Mensajes del instalador y del juego, y qué hacer |
| [Estado del port](docs/STATUS.md) | Qué está confirmado en consola, en emulador o pendiente, y por qué |
| [Pruebas en consola](docs/TESTING.md) | Lista para comprobar una versión nueva |
| [Viabilidad y plan](docs/FEASIBILITY.md) | Análisis técnico inicial |

**Pendiente o aparcado:** varios jugadores en la misma consola y el modo inalámbrico
local (LDN). Detalles en [docs/STATUS.md](docs/STATUS.md).

## 🙏 Créditos

* **[Coop Deluxe Team](https://github.com/coop-deluxe/sm64coopdx)**: sm64coopdx, el
  juego que se porta aquí, y CoopNet.
* Los proyectos de decompilación y PC port de Super Mario 64 en los que se basa sm64coopdx.
* **[switchbrew](https://github.com/switchbrew)**: libnx y
  [nx-hbloader](https://github.com/switchbrew/nx-hbloader) (licencia ISC), base del
  forwarder del menú HOME.
* **[devkitPro](https://devkitpro.org)**: toolchain devkitA64 y las librerías del port
  (SDL2, Mesa).
* [Lua](https://www.lua.org), [libjuice](https://github.com/paullouisageneau/libjuice) y
  [miniaudio](https://miniaud.io).

Proyecto de fans sin relación con Nintendo. *Super Mario 64* y *Nintendo Switch* son
marcas de Nintendo.
