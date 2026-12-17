# Protocol de ràdio del collar Petrainer / iPets PET619A

Validat el 05/12/2026 amb un ESP32 + CC1101: la vinculació, el so i la vibració funcionen. La descàrrega segueix el mateix format (codi `1`) i està implementada al comandament.

## Capa física
- **Freqüència:** 433,92 MHz
- **Modulació:** OOK (portadora encesa / apagada)
- **Codificació per distància de polsos:**

| Element | Silenci | Pols |
|---|---|---|
| Inici de trama | 8000 µs | 800 µs |
| Bit 0 | 800 µs | 200 µs |
| Bit 1 | 1600 µs | 200 µs |

Cada trama dura uns 60–70 ms i s'emet de manera contínua mentre el botó està premut.

## Trama (41 bits, el bit de més pes primer)

```
[0] [canal | ordre] [ID alt] [ID baix] [intensitat] [checksum]
 1        8             8         8          8           8      bits
```

- **Bit inicial:** sempre 0.
- **Canal** (4 bits alts del primer byte): `8` = gos 1. `F` = gos 2 (no provat).
- **Ordre** (4 bits baixos):

| Ordre | Codi |
|---|---|
| Descàrrega | `1` |
| Vibració | `2` |
| So | `4` |
| Llum | `8` |

- **ID:** 16 bits. El collar l'aprèn en vincular-lo. En aquest projecte es fa servir `0x6A80`.
- **Intensitat:** de 0 a 100 per a la vibració i la descàrrega; 0 per al so i la llum.
- **Checksum:** `NOT(bit-reverse(primer byte))`. És a dir, s'inverteix l'ordre dels 8 bits del primer byte i després es neguen tots.

## Exemples validats

| Acció | Trama (hex) |
|---|---|
| So | `84 6A 80 00 DE` |
| Vibració a 30 | `82 6A 80 1E BE` |
| Descàrrega a 1 | `81 6A 80 01 7E` (calculada amb el mateix format) |

## Vinculació
1. Posa el collar en mode vinculació. Normalment cal mantenir premut el botó d'encesa fins que el LED verd parpelleja ràpid.
2. Envia l'ordre de **so** durant uns 4 s.
3. Des d'aquest moment, el collar respon a l'ID que has fet servir.

## Implementació amb el CC1101
- Fes servir el mode asíncron (`setCCMode(0)`) i la modulació ASK/OOK (`setModulation(2)`), amb la potència al màxim (`setPA(12)`).
- La trama s'emet commutant directament el pin **GDO0** (*bit-banging*): GDO0 alt = portadora encesa.
- Llibreria: SmartRC-CC1101-Driver-Lib (`ELECHOUSE_CC1101_SRC_DRV.h`).

## Fonts
- Xuth / petrainer_radio (GitHub)
- El protocol "PetRoom" del projecte buttplug.io, que fa servir el mateix checksum.
- Informe FCC 2AATP-PET619A.
