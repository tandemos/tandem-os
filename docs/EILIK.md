# Eilik Playroom

Faces, words, drawings and moves for an [Eilik](https://store.energizelab.com) desk robot, on the screen or on the real one. It is our
[Mac app](https://github.com/jdj212223-ctrl/eilik-playroom) written again for Tandem. Not made by Energize Lab; what the robot understands was found out
by its community ([eiliksdk.com](https://eiliksdk.com/protocol/)).

Plug him in with USB, switch him on, open **Eilik Playroom** and press **Connect Eilik**. **Let him go** gives him back to himself.

- Tandem can only send five commands: hello, read and write the motors, show a picture, let go. Commands that write his firmware or his memory card
  aren't in the program at all. One of those once left a real Eilik stuck.
- The motors stay inside careful limits, in small steps, ten a second at most. One command at a time.
- If he says he is in update mode, Tandem stops and tells you what to do.
- Only a person can connect; an agent can't.

The Mac app also has music, games, sounds and Eilik as a Minecraft player. Those aren't here: Tandem has no sound.

`tools/eiliktest.py --arm` plugs a pretend Eilik into a virtual machine and checks every byte. **It hasn't been tried with a real Eilik yet.**
