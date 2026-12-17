# Muntatge del comandament amb ESP32-C3 SuperMini (5 botons)

**Codi:** `firmware/ipets_comandament_c3/ipets_comandament_c3.ino`. Fa servir l'ID `0x6A80` i el canal del gos 1 (vegeu `protocol.md`).

> ⚠ La descàrrega és només per provar l'electrònica, mai amb cap gos (Llei 7/2023). No toquis els elèctrodes.

## Regulador: no en cal cap d'extern
La SuperMini porta el seu propi regulador de 3,3 V (el xip marcat **73L33**, al costat del pin 5V). La bateria pot entrar directament pel pin **5V** i el regulador de la placa en fa els 3,3 V per a l'ESP32, el CC1101 i la pantalla. Sense Wi-Fi, el comandament gasta com a màxim uns 60–70 mA, i el regulador ho aguanta.

**Provat (17/12/2026):** amb la bateria al pin 5V funciona, i arrenca fins i tot amb la bateria a 3,3 V. El divisor de bateria (100k + 100k, connectat **després de l'interruptor**, no a B+) també funciona. Amb la bateria a 3,39 V (≈1 %), el collar continua rebent el senyal. Versió en ús: `firmware/ipets_comandament_c3`. Per pujar codi: connectar l'USB amb BOOT premut.

**Comprovació:** amb la bateria connectada, mesura entre **3V3 i GND**. Ha de marcar entre 3,2 i 3,4 V. Si amb la bateria baixa (≈3,5 V) la tensió cau per sota de 3,0 V, posa un regulador LDO extern de 3,3 V (RT9080-33, ME6211 o AP2112K): VIN a la sortida de l'interruptor, EN unit a VIN, VOUT al pin 3V3, i res al pin 5V.

## Connexions

| Element | Pin del mòdul | Pin de la SuperMini |
|---|---|---|
| **Bateria** | + → TP4056 B+, − → B− | — |
| **TP4056** | OUT+ → interruptor → | **5V** |
| | OUT− | **GND** |
| **CC1101** | VCC / GND | 3V3 / GND |
| | SCK, MISO, MOSI, CSN | GPIO4, 5, 6, 7 |
| | GDO0 | GPIO21 |
| **OLED** | VDD / GND | 3V3 / GND |
| | SDA / SCK | GPIO8 / GPIO9 |
| **Polsador SO** | entre pin i GND | GPIO1 |
| **Polsador VIBRACIÓ** | entre pin i GND | GPIO2 |
| **Polsador DESCÀRREGA** | entre pin i GND | GPIO3 |
| **Polsador PUJAR** | entre pin i GND | GPIO10 |
| **Polsador BAIXAR** | entre pin i GND | GPIO20 |
| **Bateria (%)** (opcional) | 100k des del pin 5V + 100k a GND | punt mig a **GPIO0** |

Tots els GND van junts. Fan servir els 13 pins de la placa, així que no en queda cap de lliure.

## Precaucions
- **Interruptor APAGAT sempre que endollis l'USB de la SuperMini.** Si no, el 5V de l'USB aniria cap a la bateria.
- **No mantinguis cap botó premut en engegar.** GPIO2 (vibració) i GPIO9 (pantalla) decideixen com arrenca el xip.
- El LED blau de la placa és a GPIO8 i parpellejarà una mica amb la pantalla. És normal.

## Arduino IDE
1. Placa: **ESP32C3 Dev Module**.
2. **USB CDC On Boot: Enabled**, per veure el monitor sèrie.
3. **Per pujar el codi:** desendolla, mantén **BOOT** premut, endolla l'USB, deixa anar BOOT, tria el port a Eines → Port i puja. Després prem **RST**. (El programa posa la placa en repòs i l'USB es desconnecta, per això cal aquest pas.)
4. Les llibreries són les mateixes que abans.

## Funcionament
- **SO:** sona mentre està premut. Si el mantens 4 s, vincula el collar.
- **VIBRACIÓ / DESCÀRREGA:** funcionen a la potència guardada (vibració fins a 5 s, descàrrega fins a 1 s).
- **PUJAR / BAIXAR:** cada pulsació canvia un 5 %. Si el mantens premut, avança de pressa. Mentre ajustes, la pantalla mostra **POTENCIA XX %** en gran. Aquests botons no emeten res. La potència es desa 2 s després de l'últim canvi.
- **Pantalla:** mentre emet, l'acció es mostra en gran. Si has muntat el divisor, en engegar i en despertar surt el % de bateria, i també a dalt de la pantalla normal.
- **Repòs:** després d'1 minut sense tocar res, s'adorm. Qualsevol botó el desperta, sense emetre.
- **Lectura de bateria:** activada per defecte (`HAS_BATTERY_SENSE = true`). Si no muntes el divisor, posa-la a `false`.
