# SM64 Co-Op DX: port nativo para Nintendo Switch (homebrew)

Port de [sm64coopdx](https://github.com/coop-deluxe/sm64coopdx) v1.5.1 a Nintendo
Switch como aplicación homebrew (`.nro`) compilada con devkitA64 + libnx. No es
emulación ni streaming.

**Estado:** probado en consola: se juega con gráficos, audio y controles, y en línea
con otros jugadores. El instalador puede añadir un icono al menú HOME (0.2.5). Consulta
[docs/STATUS.md](docs/STATUS.md) para ver qué está confirmado y qué falta.

## Contenido legal
Este repositorio y sus `.nro` **no incluyen la ROM ni assets originales de Nintendo**.
Contienen el código y los assets propios del equipo de Co-Op DX, igual que las
versiones oficiales para PC. Necesitas tu propia copia de *Super Mario 64* (USA) en
formato `.z64`; el juego extrae los assets de ella al arrancar.

## Estructura
```
upstream/        sm64coopdx (submódulo, commit fijado)
deps/            Lua 5.3, libjuice, coopnet (submódulos) + parches para Switch
port/overlay/    archivos nuevos del port (src/pc/switch)
port/patches/    parches por archivo sobre upstream (todo bajo TARGET_SWITCH)
installer/       instalador .nro (SDL2) y pruebas del núcleo en el host
port/forwarder/  programa del icono del menú HOME (basado en nx-hbloader, ISC)
scripts/         build.sh, empaquetado y verificación
docker/          imagen de compilación (devkitpro/devkita64 + hexdump)
docs/            viabilidad, estado, instalación, problemas, pruebas
```

## Compilar
Necesitas Docker y git.
```sh
git submodule update --init
scripts/build.sh            # deps + juego + instalador + paquetes
scripts/build.sh game       # solo build/game/sm64coopdx.nro
scripts/build.sh installer  # solo build/installer/sm64coopdx-installer.nro (y el forwarder)
scripts/build.sh forwarder  # solo port/forwarder/forwarder.nso + forwarder.npdm
scripts/build.sh package    # build/dist/*.zip + SHA256SUMS.txt
```

## Pruebas
```sh
make -C installer/tests                       # núcleo del instalador (ASan/UBSan), incluido el icono HOME
bash port/tests/forwarder/build.sh            # chaintest.nro: el forwarder carga el siguiente programa
# Paquete del icono HOME con una clave de PRUEBA (nunca una real), para hactool o un emulador:
cc -O1 -Iinstaller/source/core -o build/make_forwarder_nsp installer/tests/make_forwarder_nsp.c \
   installer/source/core/{forwarder,nca,crypto,hash}.c
build/make_forwarder_nsp port/forwarder/forwarder.nso port/forwarder/forwarder.npdm port/assets/icon.jpg \
   $(python3 -c "import os;print(os.urandom(32).hex())") build/fwd-test.nsp
make -C port/tests/shaders                    # shaders GLES 2 del renderizador (Mesa + glslang)
bash port/tests/net/build.sh                  # nettest.nro: conexión directa (con port/tests/net/peer.py)
bash port/tests/net/build.sh coopnet          # coopnettest.nro: CoopNet (con port/tests/net/coopnet_peer.sh)
bash port/tests/gfx/build.sh                  # egltest.nro: ventana EGL y antialiasing (framebuffer MSAA)
bash port/tests/crash/build.sh                # crashtest.nro: informe de fallos en el log
bash port/tests/libc/build.sh                 # libctest.nro: rutas NULL sin cerrar el juego
bash port/tests/audio/build.sh                # modaudiotest.nro: audio de los mods (+ sonidos en build/audio-test/sd/)
python3 scripts/symbolize.py log.txt build/src/build/us_pc/sm64coopdx.elf   # direcciones de un fallo -> funciones
python3 scripts/verify_nro.py build/game/sm64coopdx.nro
python3 scripts/verify_nro.py --payload build/installer/sm64coopdx-installer.nro
```
Pruebas en consola: [docs/TESTING.md](docs/TESTING.md).

## Documentación
* [Instalación](docs/INSTALL.md)
* [Solución de problemas](docs/TROUBLESHOOTING.md)
* [Viabilidad y plan](docs/FEASIBILITY.md)
* [Estado por fases](docs/STATUS.md)

## Desarrollo del port
Para modificar el motor: aplica el port sobre `upstream/`, edita y exporta los
parches con `scripts/export_port.sh`; después restaura el submódulo
(`git -C upstream checkout -- . && rm -rf upstream/src/pc/switch`).
