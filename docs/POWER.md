# Power and the pointer

Tandem works as hard as you need it to. Settings > **Power**, or in the Terminal:

    power                          what it does now, the processor's speed and temperature
    power automatic|fast|quiet
    pointer 7                      1 to 10

| Automatically | |
|---|---|
| **Playing** (a 3D game is in front) | 60 pictures a second instead of 33, the game gets all the time, and the processor is asked for full speed |
| **Normal** | as always |
| **Dozing** (nobody there for 20 seconds, nothing running) | wakes up 25 times a second instead of 100, 10 after two minutes; Clawd sleeps too |

On Intel processors the wish goes to the processor itself (Hardware P-states, or the older energy bias). Tandem only touches registers the
processor says it has, and gives up for good if one of them faults. In a virtual machine and on ARM only Tandem's own work changes.

The pointer accelerates: slow moves are exact, fast ones go far.
