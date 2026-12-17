# Comandament de butxaca per al collar Petrainer / iPets PET619A

Comandament fet a mà amb un **ESP32-C3 SuperMini** i un mòdul de ràdio **CC1101**. Controla el collar d'ensinistrament Petrainer / iPets **PET619A** a 433,92 MHz, i el protocol de ràdio s'ha descobert i validat dins d'aquest mateix projecte.

> ⚠ **Avís legal i de seguretat.** A Espanya, la **Llei 7/2023** prohibeix fer servir collars elèctrics en gossos. Aquest és un projecte d'electrònica: la funció de descàrrega només s'ha fet servir per provar el circuit, **mai amb cap animal**. No toquis els elèctrodes del collar durant les proves. Si fas servir aquest codi, la responsabilitat és teva.

## Què fa
- **So**, **vibració** i **descàrrega**, amb la potència ajustable de 5 en 5 %.
- **Vinculació:** si mantens premut el botó SO durant 4 s, el collar queda vinculat.
- **Pantalla OLED:** mostra l'acció en gran mentre s'emet, la potència i el % de bateria.
- **Bateria 18650** amb càrrega per USB-C (TP4056) i lectura del % de càrrega.
- **Repòs automàtic** després d'1 minut sense fer-lo servir. Sense Wi-Fi ni Bluetooth, per estalviar bateria.
- **Límits de seguretat:** la vibració dura com a màxim 5 s i la descàrrega 1 s per pulsació.

## Material

| Peça | Detall |
|---|---|
| Microcontrolador | ESP32-C3 SuperMini (regulador de 3,3 V a la placa) |
| Ràdio | CC1101 E07-M1101D (433 MHz) amb antena |
| Pantalla | OLED 0,96" SSD1306 I2C (128×64) |
| Botons | 5 polsadors (so, vibració, descàrrega, pujar, baixar) |
| Alimentació | Bateria 18650 + TP4056 USB-C (amb protecció) + interruptor |
| Lectura de bateria | 2 resistències de 100k |

## Connexions (ESP32-C3 SuperMini)

| Element | Pin del mòdul | Pin de la C3 |
|---|---|---|
| CC1101 | VCC / GND | 3V3 / GND |
| | SCK · MISO · MOSI · CSN | GPIO4 · 5 · 6 · 7 |
| | GDO0 | GPIO21 |
| OLED | VCC / GND | 3V3 / GND |
| | SDA / SCL | GPIO8 / GPIO9 |
| Polsadors (l'altra pota a GND) | So · Vibració · Descàrrega | GPIO1 · 2 · 3 |
| | Pujar · Baixar | GPIO10 · 20 |
| Bateria | TP4056 OUT+ → interruptor → | **5V** |
| | TP4056 OUT− | GND |
| Lectura bateria | 100k des del pin 5V + 100k a GND | punt mig → GPIO0 |

Tots els detalls de muntatge són a [`docs/muntatge_c3.md`](docs/muntatge_c3.md).

## Estructura del repositori

```
firmware/
  ipets_comandament_c3/      Firmware principal (ESP32-C3 SuperMini, 5 botons)
  ipets_comandament_esp32/   Versió per a ESP32 DevKit (3-4 botons, menú amb SO+VIB)
eines/
  petrainer_esnifador/       Esnifador de ràdio CC1101 (captura i analitza senyals OOK/FSK)
docs/
  protocol.md                Protocol de ràdio del PET619A
  muntatge_c3.md             Connexions, alimentació i ús del comandament
  historial.md               Com s'hi va arribar
```

## Compilar i pujar
1. **Arduino IDE** amb el paquet de plaques **esp32** d'Espressif.
2. **Llibreries:** SmartRC-CC1101-Driver-Lib, Adafruit SSD1306 i Adafruit GFX.
3. **Placa:** *ESP32C3 Dev Module*, amb **USB CDC On Boot: Enabled**.
4. **Per pujar el codi:** connecta l'USB amb **BOOT** premut, puja'l i després prem **RST**.
5. **Interruptor de la bateria apagat** sempre que endollis l'USB de la C3.

No guardis el sketchbook en una carpeta sincronitzada (iCloud, OneDrive...). Si els fitxers no estan descarregats al PC, el compilador no troba les llibreries.

## Protocol (resum)
OOK a 433,92 MHz, amb codificació per distància de polsos. La trama té 41 bits: `[0] [canal|ordre] [ID 16 bits] [intensitat] [NOT(reverse(byte0))]`. Totes les dades són a [`docs/protocol.md`](docs/protocol.md).

## Agraïments
- [Xuth / petrainer_radio](https://github.com/Xuth/petrainer_radio)
- Protocol PetRoom del projecte buttplug.io
- Llibreria [SmartRC-CC1101-Driver-Lib](https://github.com/LSatan/SmartRC-CC1101-Driver-Lib)
