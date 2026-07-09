# Zephyr Bicycle Black Box

**Autor:** Maxim Stefan-Theodor  
**Program:** Master Calculatoare Incorporate, Grupa 1A  
**Materie:** Sisteme de Operare în Timp Real  
**Platformă:** Raspberry Pi Pico 2 W — Zephyr RTOS v4.4.0

---

## Descriere Generală

Zephyr Black Box este un sistem de monitorizare și alertare în timp real destinat bicicletelor. Dispozitivul detectează automat evenimentele critice (cădere, frânare bruscă, viraj brusc) și trimite alerte SMS cu locația GPS și timestamp-ul evenimentului. Toate datele sunt înregistrate pe un card MicroSD pentru analiză ulterioară.

Proiectul demonstrează utilizarea unui sistem de operare în timp real (Zephyr RTOS) pe hardware embedded, cu fire de execuție concurente, mecanisme de sincronizare și întreruperi hardware.

---

## Componente Hardware

| Componentă | Rol | Interfață |
|-----------|-----|-----------|
| Raspberry Pi Pico 2 W (RP2350) | Controler principal | — |
| MPU6500 (6 axe) | Accelerometru + Giroscop | I2C (adresă 0x69) |
| DS3231 RTC | Ceas în timp real | I2C (adresă 0x68) |
| KY-003 Hall Effect | Detectare rotație roată | GPIO GP10 (Pin 14) |
| Modul MicroSD | Înregistrare date | SPI |
| SIM800L GSM | Trimitere SMS | UART0 |
| NEO-6M GPS | Localizare | UART1 |
| TP4056 | Încărcare baterie Li-Po | — |
| Baterie Li-Po 3.7V 2000mAh | Sursă de alimentare | — |
| Condensatoare 2200µF + 100nF | Filtrare curent SIM800L | — |
| Rezistoare 100Ω, 220Ω, 10kΩ | Diverse | — |

---

## Schema de Cablare

### Pini Raspberry Pi Pico 2 W

| Pin | GPIO | Funcție |
|-----|------|---------|
| Pin 1 | GP0 | SIM800L RXD (UART0) |
| Pin 2 | GP1 | SIM800L TXD (UART0) |
| Pin 6 | GP4 | I2C SDA (MPU6500 + DS3231) |
| Pin 7 | GP5 | I2C SCL (MPU6500 + DS3231) |
| Pin 9 | GP6 | MPU6500 INT |
| Pin 11 | GP8 | NEO-6M RX (UART1) |
| Pin 12 | GP9 | NEO-6M TX (UART1) |
| Pin 14 | GP10 | KY-003 Semnal (Întrerupere Hardware) |
| Pin 19 | GP14 | SIM800L RST |
| Pin 20 | GP15 | DTR SIM800L |
| Pin 21 | GP16 | SD MISO |
| Pin 22 | GP17 | SD CS |
| Pin 24 | GP18 | SD SCK |
| Pin 25 | GP19 | SD MOSI |
| Pin 30 | RUN | Buton Reset la GND |
| Pin 36 | 3.3V | Alimentare senzori |
| Pin 38 | GND | Masă |
| Pin 39 | VSYS | Intrare alimentare baterie |

### Magistrala I2C (GP4/GP5)
- MPU6500 și DS3231 împart aceeași magistrală I2C0
- **MPU6500 AD0 conectat la 3.3V** → adresă 0x69 (evitarea conflictului cu DS3231)
- DS3231 rămâne la adresa 0x68
- Rezistoare pull-up de 10kΩ pe liniile SDA și SCL

### Alimentare SIM800L
- Alimentat direct din baterie (nu prin regulatorul LM2596)
- Condensatoare 2200µF + 100nF plasate cât mai aproape de pinii VCC/GND
- Necesar pentru curentul de vârf de 2A în timpul transmisiei GSM

---

## Arhitectura Software

### Fire de Execuție (Threads)

Aplicația rulează **5 fire de execuție concurente** pe Zephyr RTOS:

| Fir | Prioritate | Perioadă | Rol |
|-----|-----------|---------|-----|
| `monitor_thread` | 1 (cea mai mare) | 15s | Monitorizare stivă, cozi, evenimente sistem |
| `sensor_thread` | 2 | 500ms | Citire MPU6500 accel/giroscop, detectare evenimente |
| `gps_thread` | 3 | Continuu | Parsare propoziții NMEA de la NEO-6M |
| `gsm_thread` | 4 | La cerere | Înregistrare rețea GSM, trimitere SMS alerte |
| `log_thread` | 5 | 500ms | Înregistrare date pe MicroSD sau consolă |

### Mecanisme de Sincronizare

#### 1. Cozi de Mesaje (`k_msgq`)

```c
K_MSGQ_DEFINE(sensor_msgq, sizeof(struct sensor_data), 10, 4);
K_MSGQ_DEFINE(gps_msgq,    sizeof(struct gps_data),    5,  4);
K_MSGQ_DEFINE(alert_msgq,  sizeof(struct alert_msg),   5,  4);
```

- `sensor_msgq` — `sensor_thread` → `log_thread` (date accelerometru/giroscop)
- `gps_msgq` — `gps_thread` → `log_thread` (coordonate GPS)
- `alert_msgq` — `sensor_thread` → `gsm_thread` (detalii alertă pentru SMS)

Cozile permit **transferul sigur de date** între fire fără acces direct la memorie partajată.

#### 2. Semafor (`k_sem`)

```c
K_SEM_DEFINE(alert_sem, 0, 5);
```

- `sensor_thread` apelează `k_sem_give(&alert_sem)` la detectarea unui eveniment
- `gsm_thread` apelează `k_sem_take(&alert_sem, K_FOREVER)` — se blochează până la alertă
- Contorul maxim 5 permite acumularea alertelor fără pierdere

Semaforul funcționează ca un **semnal de trezire** — `gsm_thread` doarme când nu există alerte și se trezește instantaneu când apare una.

#### 3. Mutex (`k_mutex`)

```c
K_MUTEX_DEFINE(rtc_mutex);
```

Protejează accesul la DS3231 RTC pe magistrala I2C:

```c
k_mutex_lock(&rtc_mutex, K_FOREVER);
rtc_get_time(i2c_dev, &latest_time);
k_mutex_unlock(&rtc_mutex);
```

Fără mutex, două fire care accesează simultan magistrala I2C ar putea corupe tranzacțiile, cauzând erori NACK și date incorecte.

#### 4. Event Flags (`k_event`)

```c
K_EVENT_DEFINE(system_events);
#define EVENT_GPS_FIX    BIT(0)
#define EVENT_GSM_READY  BIT(1)
#define EVENT_SD_MOUNTED BIT(2)
#define EVENT_IMPACT     BIT(3)
```

Permite firelor să **difuzeze starea sistemului**:
- `gps_thread` setează `EVENT_GPS_FIX` la primul fix valid
- `gsm_thread` setează `EVENT_GSM_READY` la înregistrarea în rețea
- `log_thread` setează `EVENT_SD_MOUNTED` la montarea cardului SD
- `monitor_thread` citește și afișează toate flag-urile

### Întrerupere Hardware

Senzorul KY-003 Hall Effect pe **GP10** generează o întrerupere hardware la fiecare detecție de magnet:

```c
gpio_pin_interrupt_configure(gpio_dev, HALL_PIN, GPIO_INT_EDGE_FALLING);
gpio_init_callback(&hall_cb_data, hall_isr, BIT(HALL_PIN));
gpio_add_callback(gpio_dev, &hall_cb_data);
```

ISR-ul (`hall_isr`) se execută **în afara scheduler-ului** — CPU întrerupe imediat orice fir activ, execută ISR-ul și revine. Înregistrează:
- Numărul total de pulsuri (rotații roată)
- Intervalul dintre pulsuri consecutive
- Timestamp-ul ultimei detecții

Această întrerupere este utilizată în **detectarea frânării bruște** — confirmă că roata se rotea înainte de frânare și s-a oprit după.

---

## Detectarea Evenimentelor

### Cădere Bicicletă (BICYCLE FALL)

Utilizează **raportul axei Z față de gravitație**:

```c
double z_ratio = abs_z / 9.81;
bool fallen = z_ratio < 0.6; /* Z poartă mai puțin de 60% din gravitație */
```

- Normal (vertical): Z ≈ 9.81 m/s², ratio ≈ 1.0
- Căzut pe lateral: Z scade semnificativ, ratio < 0.6
- Confirmare după **10 secunde** de menținere a poziției → se evită fals pozitive
- Dacă dispozitivul revine la vertical în mai puțin de 10 secunde → alertă anulată

### Frânare Bruscă (HARD BRAKE)

Combinație **accelerometru + senzor Hall**:

```c
if (total_accel > THRESHOLD && hall_is_stopped() && pulses_before >= 3) {
    trigger_alert(ALERT_HARD_BRAKE);
}
```

- MPU6500 detectează decelerație bruscă > 15 m/s²
- KY-003 confirmă că roata se rotea înainte (≥ 3 pulsuri)
- KY-003 confirmă că roata s-a oprit după (niciun puls timp de 2 secunde)
- **Ambele condiții** trebuie îndeplinite — elimină false pozitive din vibrații

### Viraj Brusc (SHARP TURN)

Utilizează **giroscopul axei Z**:

```c
if (data.gyro_z > SHARP_TURN_THRESHOLD) {
    trigger_alert(ALERT_SHARP_TURN);
}
```

Detectează rotație rapidă > 10 rad/s (≈573°/s) în jurul axei verticale.

### Format SMS Alertă

```
BLACK BOX ALERT!
Type: BICYCLE FALL
Time: 21:54:32
maps.google.com/?q=47.4429,26.8839
Speed: 0.0 kts
```

---

## Monitorizare Runtime

`monitor_thread` afișează la fiecare 15 secunde:

```
=== SYSTEM MONITOR ===
[MONITOR] Stack unused:
  sensor:  1404 / 2048 bytes
  gps:     1532 / 2048 bytes
  gsm:     1444 / 4096 bytes
  monitor: 732  / 1024 bytes
  log:     2100 / 4096 bytes
[MONITOR] GPS fix: YES | GSM ready: YES
[MONITOR] Queue usage:
  sensor_msgq: 0 pending
  gps_msgq:    0 pending
  alert_msgq:  0 pending
[MONITOR] Uptime: 78009 ms
[MONITOR] Hall count: 1373
======================
```

---

## Demonstrații Mecanisme RTOS

### Inversiune de Prioritate

Demonstrează problema inversiunii de prioritate și rezolvarea automată prin **moștenire de prioritate** în Zephyr:

```
Fir MIC  (prioritate 10): blochează mutex, lucrează lent
Fir MARE (prioritate 5):  încearcă să blocheze mutex → BLOCAT
Fir MEDIU(prioritate 7):  rulează liber ← INVERSIUNE!

→ Zephyr crește automat prioritatea firului MIC la 5
→ Firul MEDIU nu mai poate prelua execuția
→ Firul MIC termină rapid și eliberează mutex
→ Firul MARE obține mutex-ul
→ Prioritatea firului MIC este restaurată la 10
```

Output în consolă:
```
[DEMO] Prioritate MICA BLOCAT mutex (prioritate 10)
[DEMO] Prioritate MARE incearca mutex...
[DEMO] Prioritate MICA lucreaza... prioritate curenta=5  ← CRESCUTA de Zephyr!
[DEMO] Prioritate MICA elibereaza mutex (prioritate 5)
[DEMO] Prioritate MICA dupa eliberare (prioritate 10) ← restaurata!
[DEMO] Prioritate MARE A OBTINUT mutex-ul!
```

### Deadlock

Demonstrează situația de deadlock și rezolvarea prin **timeout pe mutex**:

```
Firul A: blochează mutex1, încearcă mutex2 → TIMEOUT după 2s
Firul B: blochează mutex2, încearcă mutex1 → TIMEOUT după 2s

→ Fiecare fir eliberează mutex-ul propriu la timeout
→ Reîncearcă cu întârzieri diferite (200ms vs 300ms)
→ Deadlock-ul este rezolvat
```

---

## Mediul de Dezvoltare

### Cerințe Software

```bash
# Zephyr RTOS
git clone https://github.com/zephyrproject-rtos/zephyr
cd zephyr && git checkout v4.4.0

# Dependențe Python
pip3 install west
pip3 install -r scripts/requirements-base.txt

# Zephyr SDK 1.0.1 (doar arm-zephyr-eabi)
wget https://github.com/zephyrproject-rtos/sdk-ng/releases/download/v1.0.1/zephyr-sdk-1.0.1_linux-x86_64_gnu.tar.xz
```

### Variabile de Mediu (~/.bashrc)

```bash
export ZEPHYR_BASE=~/zephyrproject/zephyr
export WEST_PYTHON=python3.12
export PATH=$HOME/.local/bin:$PATH
```

### Compilare și Flash

```bash
cd ~/zephyrproject/zephyr_blackbox/blackbox
west build -p always -b rpi_pico2/rp2350a/m33/w
```

**Procedura de flash:**
1. Ține apăsat butonul BOOTSEL de pe Pico
2. Apasă și eliberează butonul RESET (conectat la Pin 30 și GND)
3. Eliberează BOOTSEL
4. Rulează scriptul de flashare:

```bash
~/zephyrproject/zephyr_blackbox/flash.sh
```

### Monitorizare Consolă

```bash
minicom -D /dev/ttyACM0 -b 115200
```

---

## Structura Proiectului

```
zephyr_blackbox/
├── blackbox/
│   ├── src/
│   │   ├── main.c       — Inițializare USB, fire, cozi, sincronizare
│   │   ├── blackbox.h   — Structuri date, declarații globale
│   │   ├── sensor.c     — Fir MPU6500, detectare evenimente
│   │   ├── gps.c        — Fir NEO-6M, parser NMEA
│   │   ├── gsm.c        — Fir SIM800L, comenzi AT, trimitere SMS
│   │   ├── rtc.c        — Funcții DS3231 via I2C raw
│   │   ├── hall.c       — Întrerupere hardware KY-003
│   │   ├── monitor.c    — Fir monitorizare runtime
│   │   ├── log.c        — Fir înregistrare date MicroSD/consolă
│   │   └── demo.c       — Demonstrații inversiune prioritate și deadlock
│   ├── boards/
│   │   └── rpi_pico2_rp2350a_m33_w.overlay  — Device tree overlay
│   ├── CMakeLists.txt
│   └── prj.conf
└── flash.sh             — Script flash 
```

---

## Observații Tehnice

### Patch Driver MPU6500
Senzorul este etichetat MPU6500 dar returnează WHO_AM_I = 0x70 (nu 0x68 ca MPU6050). S-a aplicat un patch driver-ului MPU9250 din Zephyr:

```c
/* ~/zephyrproject/zephyr/drivers/sensor/tdk/mpu9250/mpu9250.c */
#define MPU6500_CHIP_ID 0x70

if (id != MPU9250_CHIP_ID && id != MPU6500_CHIP_ID) {
    LOG_ERR("Invalid chip ID.");
    return -ENOTSUP;
}
```

### Conflict Adrese I2C
Atât MPU6500 cât și DS3231 au implicit adresa 0x68. Rezolvare:
- **MPU6500 AD0 → 3.3V** → adresa devine 0x69

### UART GPS și CDC ACM
`uart_poll_in` în buclă strânsă cauzează blocaje când CDC ACM este activ. Soluție: UART cu întreruperi și ring buffer dedicat.

### Alimentare SIM800L
SIM800L necesită curent de vârf de 2A. Condensatoare de decuplare (2200µF) trebuie plasate cât mai aproape fizic de pinii VCC/GND ai modulului.

---
