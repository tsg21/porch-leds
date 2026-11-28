
Control code for a string of LEDS arranged over my porch.

The LEDS are arranged in roughly this shape:

```
      o
     o o
    o   o
   o     o
  o       o
  o       o
  o       o
  o       o
  o       o
  o       o
```
There are 132 LEDs on each vertical side and 82 on each sloped section. This comes to 428 in total.

# Patterns

Various patterns can be shown. Each pattern is an implementation of `PatternRenderer`, stored in `src/patterns/`

The render method of the pattern renderer is called once every 20ms.

# Building

WiFi and MQTT credentials live in `include/secrets.h`, which is gitignored. To set it up, copy `include/secrets_sample.h` to `include/secrets.h` and fill in your values. Then build with `pio run`.

# Simulation

The `simulation/` folder contains python code to run a simulation of the real LED string. This is set up to use pipenv:

```
cd simulation
pipenv install
make && pipenv run python simulation.py
````

The simulated pattern is controlled in `simulation.cpp`.
