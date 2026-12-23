# Tandem Guard

Guard is Tandem's antivirus. It works without the internet and does three things:

1. **Known malware doesn't start.** Each program and app is compared, by SHA-256, with a list. A match goes to `/Quarantine`.
2. **Suspicious programs start with a warning**, for example a Windows program that can put code into other programs.
3. **Programs can't change Tandem's own folders**: `/System`, `/etc`, `/Programs`, `/Applications` and `/Quarantine`.

Open **Guard** from the dock, or type `guard` in the Terminal. Only a person can put something back or delete it, not an agent.

The list is `/etc/guard.txt`, one `sha256 name` a line. Only the harmless EICAR test file is built in, so **Guard doesn't know
real malware until you add it**. `guard test` makes that test file.

## What it doesn't do

- Protect your own files: a program can still change or delete those.
- Find malware that isn't on the list.

Linux, Windows and Mac programs run in Tandem's own processor interpreter, so they can only touch their own memory anyway.

`tools/guardtest.py` checks Guard with `tools/guardattack.c`, a harmless program that tries to get into the system folders.
