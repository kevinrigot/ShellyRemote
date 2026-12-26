Description:
====
Small device to be able to turn on/off and adjust the brightness of the connected light (Using Shelly Dimmer 2)

![Alt text](./3dprint/20220206_154200.jpg?raw=true "Printed device 1")

Features:
---------------
- Turn on/off; adjust brightness of a Shelly Dimmer 2 device.
- After 10 sec of inactivity, enter deep sleep.
- Push button to reset the ESP (=wake up)
- Voltage tracking:
    - Print the voltage level on Serial
    - If battery voltage is lower than 3.5V; Blink 4 times and cutoff. Might not be necessary (behind the TP4056)

Components (Final version):
---------------
- Wemos D1 mini (ESP8266)
- Rotary encoder with push button
- Momentary self reset button with led
- TP4056
- Old battery from cellphone (Li-ion 3.7 V, 700 mAh)
- Mini switch
- Shelly Dimmer 2
- Resistors: 100 kΩ (battery sense), 10 kΩ (pull-down), 220 Ω (LED)
- Optional: 100 nF capacitor (steadier battery readings)

Wiring:
---------------
[![Wiring diagram](./schema/wiring.svg?raw=true "Wiring - final version")](./schema/wiring.svg)

The full list of connections and notes is in [schema/wiring.html](./schema/wiring.html) (open it in a browser).

- The cell is charged by the TP4056. The power switch sits on OUT+, so the cell still charges when the device is off.
- Battery sense: a single 100 kΩ from the switched + to A0. Together with the D1 mini's onboard 220k/100k divider it gives a 4.2 V full scale (`-D VOLTAGE_FULL_SCALE=4.2` in platformio.ini) and only draws ~10 µA. The old 22k/22k divider drew ~95 µA.
- To check it: with the device on, A0 to GND should read about 0.76 × the battery voltage.

WiFi credentials:
---------------
Copy `src/secret.h.example` to `src/secret.h` and fill in `WIFI_SSID` and `WIFI_PASSWORD`. `src/secret.h` is ignored by git.

Upload:
---------------
Upload over USB (switch the battery off first: USB would charge it through the 5V pin without any control).

Shelly address:
---------------
Commands are sent straight to the Shelly, e.g. `GET http://192.168.1.99/light/0?turn=on&brightness=72`. Set the address with `SHELLY_URL` in platformio.ini.

Disable deep sleep (debugging):
---------------
Hold the push button while pressing reset. The LED blinks 5 times to confirm. Press reset again to go back to normal.

To do:
---------------
- Currently I have a reset button to wake up the ESP from deep sleep. Those 2 buttons are confusing. Find a way to have only the Rotary.

Schema/photos:
---------------
Breadboard prototype (Fritzing, before the TP4056 and the 100 kΩ battery sense; see [Wiring](#wiring) for the final version):

![Alt text](./schema/Schema_wemos_bb.png?raw=true "Breadboard - Prototype")
![Alt text](./schema/20220206_162307.jpg?raw=true "Photo")
![Alt text](./3dprint/3dprint-1.png?raw=true "3D print model")
![Alt text](./3dprint/3dprint-2.png?raw=true "3D print model 2")
![Alt text](./3dprint/20220206_154200.jpg?raw=true "Printed device 1")
![Alt text](./3dprint/20220206_154206.jpg?raw=true "Printed device 2")


Reference:
---------------
- https://randomnerdtutorials.com/esp8266-voltage-regulator-lipo-and-li-ion-batteries/