# MISS BLUR · ASTRAX

VST3 de ambiente (desenfoque, dispersión líquida y brillo cristalino) para Windows x64. C++17 / JUCE 8.0.13.

| Control | Qué hace |
|---|---|
| BLUR  | Difusión all-pass y cola corta: los ataques se funden en un colchón |
| WATER | Disperser all-pass modulado (L/R en cuadratura) y micro chorus |
| GLASS | Shimmer de octava y quinta, resonadores afinados en Mi y Si, excitación suave |

Con los tres en 0 la señal pasa sin cambios (por debajo del limitador).
Arrastra una esfera en vertical; Shift = ajuste fino.

## Compilar (GitHub Actions)

Cada push ejecuta `.github/workflows/build-windows.yml`. Descarga el artefacto
`MISS-BLUR-Windows-x64` desde la pestaña Actions y copia la carpeta `MISS BLUR.vst3`
a `C:\Program Files\Common Files\VST3\`. En FL Studio: Options > Manage plugins > Find plugins.

`Assets/miss_blur_chassis.png` es obligatorio y debe conservar ese nombre.
