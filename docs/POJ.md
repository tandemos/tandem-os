# poj, the package installer

    poj list              what there is
    poj search WORD
    poj install NAME      get it, or its newest version
    poj installed         what you have
    poj remove NAME

Packages are Tandem apps (`.tap`, see [APP-FORMAT](APP-FORMAT.md)). They run in the sandbox and can't touch the system. On an installed
Tandem they are kept in `/Packages`. When Tandem runs from a stick, they are gone after a restart.

## Why it can be trusted

- The list of packages is signed (Ed25519). Tandem has the public half of the key built in. The secret half isn't on the server, so somebody
  who breaks into the website can't make Tandem accept a package.
- The list has every package's SHA-256. The download is compared with it, and the kernel compares once more before installing.
- Not covered: a server could show an *older* signed list, and so hide a newer version.

## Making packages

`tools/poj/make.sh KEYFILE` builds `packages/*` and the apps, and writes the signed list to `website/public/poj`.
`tools/pojtest.py` checks all of this in a virtual machine, with changed packages and lists too.

# root

`/System`, `/etc`, `/Programs`, `/Applications`, `/Packages`, `/Accounts` and `/Quarantine` can only be changed as root:

    sudo rm /etc/something
    root                  root for ten minutes; root off ends it
    passwd                change the password

The first time, it asks you to choose a password. **Agents can't become root**, and a command that an agent typed doesn't run as root,
even if you press Enter. Tandem still has one user, and the kernel isn't split into users: root protects files, not memory. If the
password is forgotten on an installed Tandem, there is no way to reset it yet.

# Graphics cards and processors

`gpu` shows the card, and knows the names of about two thousand NVIDIA and AMD models. Tandem draws on the screen that the card's own firmware sets up,
which should work with NVIDIA, AMD and Intel alike. **There are no 3D drivers** for any of them: the processor's cores draw everything.
Real NVIDIA and AMD cards are untested; only virtual screens and a 2019 MacBook Pro (Intel) were tried.

`cpu` shows the processor and how fast it really runs. Tandem needs a 64-bit Intel or AMD processor, or a 64-bit ARM one with UEFI firmware.
