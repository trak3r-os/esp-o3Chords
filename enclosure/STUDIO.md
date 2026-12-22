# o3Chords Studio · prototipo

Variante para ESP32-S3 de 163 × 120 mm. Cotas en mm. El frontal bajo queda hacia el músico. La base, la tapa de controles y la del teclado se exportan en posición de ensamblaje. Las leyendas, los mandos, la electrónica y los pies del render son ilustrativos y no forman parte de los sólidos.

## Comprobar antes de fabricar

- OLED SSD1315 de 27,3 × 27,8. Ventana de 22,2 × 11,3 desplazada 1,4 hacia el músico. Verificar el cristal y los cuatro centros M2 estimados a 21,8 × 23,8. Aislar el PCB de las tuercas y usar separadores si el cristal sobresale más de 1,53.
- Encoder de panel con casquillo roscado M7, taladro de 7,3 y pomo de 21. Centro a 29 del OLED. Dos pulsadores de panel con casquillo M6, taladros de 6,3. Comprobar longitud de rosca para panel de 2,9 más arandela y tuerca. Usar componentes compactos sin pestaña de bloqueo o adaptar el CAD.
- Joystick de 32 × 24 con centros estimados a 27 × 19. Comprobar el recorrido con la abertura de 27 y el capuchón montado.
- Teclado Adafruit 3844 con asiento de 69,4 × 65,9. Verificar el contorno, el paso de cables por la abertura central y los cuatro centros de 60,5 × 57 antes de taladrar el módulo o imprimir la tapa.
- Placa portadora de 70 × 80, con centros a 40,6 × 76. El paso trasero USB-C de 13 × 6 está centrado a 16 de altura. Confirmar la alineación con la portadora propia y el alcance del cable.

## Montaje de prueba

1. Abrir los STEP para ajustar las cotas o laminar los STL al 100 %. Apoyar la base en el suelo del laminador y orientar cada tapa por su cara exterior plana. Revisar puentes y soportes en las aberturas. Imprimir primero recortes de las zonas de montaje.
2. Fijar joystick y portadora en la base. Presentar los componentes en las tapas antes de soldar. El encoder y los botones se sujetan mediante tuercas. Fijar el OLED por detrás con cuatro M2. Presentar el teclado desde arriba y comprobar el acceso a las fijaciones M3.
3. Pasar cables por el tabique y verificar que no quedan atrapados. Según src/config/pins.h, encoder A/B/SW en GPIO 4/5/6 y botones en 7/14, comunes a GND. Lógica de 3,3 V.
4. Comprobar giro, pulsación, recorrido del joystick y acceso al USB antes de cerrar. Los ocho postes tienen piloto de 2,5 para tornillo de plástico de 3. Probar primero en un retal y evitar apretar en exceso.

## Regeneración desde el repositorio

Con CadQuery 2.7.0 ejecutar desde la raíz:

    python enclosure/studio.py
    zip -j o3Chords-studio.zip enclosure/studio/* enclosure/STUDIO.md

El generador reutiliza enclosure.py. Comprueba sólidos e interferencias entre las tres piezas. Las tolerancias reales, la electrónica y el cableado requieren validación física. Las imágenes de la web son estáticas.

## Licencia

Adaptación del diseño de o3Chords / no3z en https://github.com/trak3r-os/esp-o3Chords
con panel de mandos, asiento de teclado y apoyos modificados.
CC BY-NC-SA 4.0 — https://creativecommons.org/licenses/by-nc-sa/4.0/

## English assembly notes

The three parts form one 163 × 120 mm prototype. Print at 100% in mm.
Place the base on its floor and each lid on its flat outer face. Review
supports and test small sections before committing to a full print.

Check the OLED mounting pitch (21.8 × 23.8), display offset (1.4 towards
the player), glass thickness and M2 fasteners. Allow for the sloped panel
(2.9 thick) plus washer and nut when choosing the M7 encoder and two M6
buttons. Check the 27 mm joystick opening at full travel. Test the keypad
seat (69.4 × 65.9) and M3 hole pitch (60.5 × 57) against your Adafruit 3844.
Check the carrier and USB-C cable against the rear opening before soldering.

Mount the joystick and electronics in the base, fit the controls to the
lids, route the wires through the divider, then check travel and cable
clearance before closing with eight 3 mm plastic screws (2.5 mm pilot).
Use 3.3 V logic and consult src/config/pins.h for wiring. This revision
has been checked in CAD only. Legends and hardware are illustrative.
