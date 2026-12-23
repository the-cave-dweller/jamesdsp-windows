<p align="center"><img src="docs/img/hero.png" width="920" alt="Tres pantallas de JamesDSP para Windows: los efectos, el ecualizador multimodal y el ecualizador gráfico"></p>

<p align="center"><a href="README.md">English</a> · <b>Español</b></p>

# JamesDSP para Windows

El motor de audio de [JamesDSP](https://github.com/james34602/JamesDSPManager) para todo lo que suena en una PC con Windows, con la
interfaz de la app móvil de Tim Schneeberger (ThePBone), [RootlessJamesDSP](https://github.com/timschneeb/RootlessJamesDSP). Los
preajustes y las copias de seguridad sirven en el teléfono y en la PC.

- **Efectos:** limitador, compresor, refuerzo de graves, ecualizador FIR/IIR, paramétrico y gráfico con búsqueda en AutoEQ, ViPER-DDC,
  convolucionador, scripts Liveprog con editor, válvulas, amplitud estéreo, alimentación cruzada y reverberación.
- **Un perfil por salida**, icono junto al reloj, temas claros y oscuros, y los 42 idiomas de la app
  móvil (los textos que solo existen en Windows están en español e inglés).

## Dos maneras de procesar el sonido

| | Integrado | Captura |
| --- | --- | --- |
| Cómo | Un efecto dentro del motor de audio de Windows | Graba una salida, la procesa y la reproduce en otra |
| Administrador | Una vez, para instalar el efecto | Nunca |
| Retraso | No añade ningún búfer propio (sin medir todavía) | Unos 40 ms |
| Necesita | Nada más | Dos salidas, por ejemplo un cable virtual y tus auriculares |

El modo integrado desactiva el **audio protegido**, la parte de Windows que solo deja al motor de audio cargar efectos firmados por
Microsoft, porque este no tiene esa firma. El programa lo avisa antes de hacerlo y lo vuelve a activar cuando el efecto sale de la
última salida. No se procesan los programas que usan una salida en modo exclusivo.

## Instalar

Windows 11 de 64 bits, Intel o AMD. También debería funcionar en Windows 10 (2004 o posterior), sin probar todavía.

1. Descarga `JamesDSP-*-windows-x64-setup.exe` de la [última versión](https://github.com/the-cave-dweller/jamesdsp-windows/releases/latest).
2. Ábrelo. Instala el programa para tu usuario y lo agrega al menú Inicio, sin permiso de administrador.
   Sin instalar: descarga `JamesDSP-*-windows-x64.zip`, descomprímelo y abre `JamesDSP.exe` desde la carpeta.
3. Elige un modo en la primera pantalla.

Los archivos no están firmados, así que SmartScreen puede pedir confirmación. Para quitarlo: **Configuración › Aplicaciones › JamesDSP ›
Desinstalar**, que también saca el efecto de tus salidas.

## Compilar

Visual Studio 2022 Build Tools con C++, CMake y Ninja, desde una consola de desarrollador x64:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
```
```bash
cmake --build build
```

El programa queda en `build/dist/JamesDSP`. No descarga nada.

| Carpeta | Qué tiene |
| --- | --- |
| `engine/` | libjamesdsp para MSVC ([cambios](engine/UPSTREAM.md)) y la capa que comparten los dos modos |
| `apo/` | El efecto que carga Windows |
| `app/` | El programa: captura, instalador del efecto y ventana |
| `ui/` | La interfaz. Se puede abrir en un navegador para trabajar en ella: usa un sustituto del programa |

## Créditos y licencia

Motor: James Fung. Interfaz, iconos, textos y traducciones: Tim Schneeberger y los traductores de RootlessJamesDSP. Datos de auriculares:
[AutoEq](https://github.com/jaakkopasanen/AutoEq), de Jaakko Pasanen. Este port no es una versión oficial de ninguno de ellos. GPL-3.0.
