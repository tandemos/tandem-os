# Secure Boot

With Secure Boot on, a PC only starts programs it trusts. A special build of Tandem can start there, in the same way as many Linux systems:

1. The PC starts **shim**, a small program from Debian that Microsoft signed.
2. Shim only starts a bootloader signed with a key that you chose to trust. The first time, it asks you.
3. The bootloader (CCL) and the Tandem kernel are signed with Tandem's key. If anything in them was changed, they don't start.

Nothing is switched off or worked around: you add one key to the ones your computer trusts.

## The first start

1. **Verification failed: Security Violation** is normal the first time. Press Enter.
2. Press any key when it says **Press any key to perform MOK management** (you have 10 seconds).
3. **Enroll key from disk**, then the drive, then **TANDEM.CER**.
4. **Continue**, then **Yes**, then **Reboot**.

From then on Tandem starts by itself. To take the key away again, use `mokutil --reset` on Linux, or reset the Secure Boot keys in the PC's setup.

**Trusting the key means** that this computer starts everything signed with it. Only do it with a Tandem you got from us or built yourself.

## Limits

- Tested in a virtual PC only (`tools/secureboot/test.py`).
- With Secure Boot on, the boot menu leaves out XNU and the old 32-bit Tandem, because CCL jumps into them directly and can't check them.
- **Macs with a T2 chip** don't work this way. They need *No Security* in Startup Security Utility, as before.
- Some new PCs don't trust Microsoft's certificate for other systems until you allow it in their setup ("Allow Microsoft 3rd Party UEFI CA").

## Building it

    tools/secureboot/get.sh KEYFOLDER          gets shim, and makes a key once
    TANDEM_SIGN=KEYFOLDER ./build.sh
