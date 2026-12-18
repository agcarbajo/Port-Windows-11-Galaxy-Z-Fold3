# Estado del proyecto

[Inicio](../../README.md) | [English](../English/status.md) | **Español**

- Dispositivo: **Samsung Galaxy Z Fold3 — SM-F926B / q2q**
- Última actualización: **2026-12-18**
- Releases: todavía ninguna

✅ Funciona · ⚠️ Parcial · ❌ No funciona · ❔ Sin probar

## Pantallas

| Función | Estado | Notas |
| --- | :---: | --- |
| Pantalla interior | ✅ | 120 Hz, 60/120 Hz seleccionable, brillo |
| Pantalla exterior | ✅ | 120 Hz, 60/120 Hz seleccionable, brillo; EDID propio (tamaño físico), escala 100–125 %; plegado funcionan el control de brillo y el bloqueo de rotación de Windows |
| Extender / una sola pantalla | ✅ | Solo interior, solo exterior o las dos, desde Configuración |
| Detección de plegado | ✅ | Windows cambia entre la pantalla interior y la exterior al plegar y desplegar (a la exterior en unos 0,3 s) |
| Pantalla externa (USB-C) | ✅ | DisplayPort alt mode nativo (asignación D, 2 carriles) como tercera pantalla; modos EDID completos hasta 120 Hz con vsync sincronizado por hardware, resolución y frecuencia seleccionables desde Configuración; extender, duplicar y reconexión en caliente |
| Pantalla externa con el móvil cerrado | ✅ | Siguen encendidas la exterior y la externa; con la funda cerrada sobre la exterior, solo la externa |

## GPU (Adreno 660)

Driver WDDM propio con la pila de usuario de Mesa. Direct3D 11 nativo (nivel 10_1), Direct3D 9–12
con DXVK / vkd3d-proton, Vulkan (turnip) y OpenGL 4.6 (zink), para procesos ARM64, x64 emulados y
x86 de 32 bits. DWM, las transparencias y la composición de los navegadores van por la GPU.
Detalles y la herramienta por juego: [GPU driver and games](../English/gpu-en.md).

Vulkan anuncia almacenamiento de 8 bits e int8 (emulados en el Adreno 660), lo que Geekbench 7 exige para listar
una GPU. Geekbench 7 lista la GPU y completa su prueba de GPU (Vulkan) (1488). Una carga (Feature Matching) no pasa la validación:
enlaza un búfer de almacenamiento de 547 MiB y los descriptores de la A660 llegan a 256 MiB: [benchmarks](../../research/benchmarks.md).

## Táctil

| Función | Estado | Notas |
| --- | :---: | --- |
| Pantalla interior | ✅ | STM FTS por SPI, driver ARM64 propio |
| Pantalla exterior | ✅ | |

## Sensores

| Función | Estado | Notas |
| --- | :---: | --- |
| Acelerómetro / giroscopio | ✅ | Rotación automática de la pantalla interior |
| Magnetómetro / brújula | ⚠️ | Da lecturas; sin calibrar |
| Luz ambiente | ✅ | Brillo automático con el sensor de cada lado: abierto, la interior con el suyo (Windows); cerrado, la exterior con el suyo (q2qfold). Necesita el qcSensors parcheado (`drivers/tools/make_qcsensors_q2q.py`) |
| Proximidad | ✅ | |
| Ángulo de bisagra | ❌ | El concentrador de sensores no lo publica |
| Barómetro | ❌ | |
| Huella | ✅ | Inscripción y desbloqueo de Windows Hello mediante la app TrustZone de Samsung (`q2qfpadapter` 0.4.0, identificación multibloque para varias plantillas y guardado atómico); requiere cuenta de Windows con PIN |

## Conectividad

| Función | Estado | Notas |
| --- | :---: | --- |
| Wi-Fi | ✅ | |
| Bluetooth | ✅ | |
| Datos móviles | ✅ | 5G / LTE, SIM física en la ranura 1 o en la 2 (se elige sola); la eSIM todavía no |
| GPS | ❌ | El driver carga pero no obtiene posición |
| USB | ✅ | Modo host con hubs USB-C: teclado, ratón, almacenamiento |

## Energía

| Función | Estado | Notas |
| --- | :---: | --- |
| Batería | ✅ | Driver propio para el medidor MAX77705; las dos baterías se ven como una; temperatura de la batería por el termistor del ADC del PMIC |
| Temperaturas | ✅ | Sensores del SoC (TSENS) como zonas térmicas ACPI (`\_TZ.CPUL`, `CPUB`, `GPUS`, `NSPS`, `DDRM`, `MDMS`, `CAMS`, `VIDS`, `AOSS`); temperatura y frecuencia en vivo de la GPU Adreno 660 (315–840 MHz) expuestas al Administrador de tareas mediante WDDM 2.4 (`ADAPTERPERFDATA` / `NODEPERFDATA`) |
| Carga | ⚠️ | Carga con el cable del PC y con un hub USB-C alimentado |
| Suspensión | ❔ | Hibernación desactivada |

## Otro hardware

| Función | Estado | Notas |
| --- | :---: | --- |
| Botones de encendido y volumen | ✅ | |
| Almacenamiento (UFS) | ✅ | |
| Audio | ⚠️ | El micrófono funciona (micrófono principal, driver propio sobre el ADSP, dispositivo de captura normal); altavoces aún no |
| Cámaras | ⚠️ | En desarrollo (aparcado en punto estable): los 5 sensores alimentados y verificados por ID I2C (`IMX555`, `IMX471`, `IMX374` UDC, `HI1337`, `IMX258`), `10/10` dispositivos PnP `OK`, enumerados/abiertos en Media Foundation, automáscara OLED UDC activa en `DSI0` e interrupciones de streaming activas en el ISP Spectra 580; pendiente la entrega final de fotogramas a usuario ([notas](../../research/cameras.md)) |
| S Pen | ✅ | Pantalla interior; driver propio |

## Problemas conocidos

- Tras mucho tiempo en TWRP, el controlador USB-C a veces no negocia con el hub hasta arrancar Android una vez.
- Los drivers están firmados con un certificado de desarrollo: hay que mantener la firma de prueba activada.
- Arreglado el 2026-12-06: las paradas de 2-10 s con varias apps pesadas abiertas (DWM sin memoria GPU).
  El arreglo está en las versiones ARM64, ARM64EC (apps x64) y x86 del driver D3D.
