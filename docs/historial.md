# Historial del projecte

## Punt de partida (novembre 2026)
- Hi havia un collar **PET619A** (433,92 MHz, OOK) i un emissor **PET619** que va resultar ser d'un altre sistema (915 MHz, 2-FSK). No es podien vincular.
- L'objectiu passà a ser fer un emissor propi amb **ESP32 + CC1101**.

## Diagnosi
- Es va construir un **esnifador** amb el CC1101 en mode asíncron (`eines/petrainer_esnifador`). Amb aquesta eina es va descodificar del tot l'emissor de 915 MHz: 2-FSK a ~2,4 kbps, sync `0xD391 0xD391`, longitud, 5 bytes i CRC-16 (polinomi 0x8005, valor inicial 0xFFFF). Aquest protocol, però, no servia per al collar.
- Es van provar diversos plans d'emissió a 433,92 MHz (A, C, D, E). Tots es van verificar bit a bit amb un segon ESP32 fent de receptor, però el collar no responia.
- Els plans D i E fallaven per tres motius: feien servir PWM d'1 ms en lloc de distància de polsos, el checksum era incorrecte i l'ordre dels codis estava canviat.

## Solució (05/12/2026, pla F)
- El protocol "Xuth/PetRoom" (distància de polsos, checksum `NOT(reverse(byte0))`, ordres 1/2/4/8) **va vincular el collar a la primera combinació**.
- Primer comandament funcional: un ESP32 amb una pàgina web per controlar-lo des del mòbil.

## Comandament de butxaca (desembre 2026)
- **v1–v7 (ESP32 DevKit):** s'hi van afegir la pantalla OLED, primer un potenciòmetre i després la potència amb botons, un menú, la pantalla d'acció en gran, el repòs, la desactivació del Wi-Fi i la lectura de bateria.
- **C3 v8–v9 (ESP32-C3 SuperMini):** placa molt més petita, amb 5 botons (pujar i baixar potència separats). Fa servir el regulador de la mateixa placa, i amb la bateria a 3,39 V (≈1 %) continua emetent bé. Lectura del % de bateria i caixa acabada.

## Lliçons apreses
1. Abans de programar res, identifica el maquinari: busca el FCC ID i el xip de cada peça.
2. Primer esnifa el senyal i després emet. Sense el comandament original, endevinar el protocol és molt difícil.
3. Verifica sempre en bucle amb un segon receptor abans de culpar el dispositiu.
4. Una carpeta per a cada sketch d'Arduino, i dins només un `.ino`.
