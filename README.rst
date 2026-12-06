Korg Wavestation SR Bank Librarian & SysEx Viewer
=================================================

A small standalone tool for the NXP FRDM-MCXC444 board that lets you inspect
Korg Wavestation SR patches and performances, back up entire RAM banks to the
board's internal flash storage, and send them back to the synthesiser over MIDI.

What You Can Do
---------------

* **Back up banks** — Save Performances, Patches, and Wave Sequences from your
  Wavestation SR into named files stored on the board (retained across power
  cycles).
* **Browse stored banks** — List saved files and view the names of Performances,
  Patches, and Wave Sequences stored in flash without needing the synthesiser
  connected.
* **Restore banks** — Transmit any stored bank file back to RAM1, RAM2, or a
  RAM card on the Wavestation SR.
* **Inspect live dumps** — Request and print single Performances, single
  Patches, full banks, Wave Sequences, or Multi Mode setups directly on the
  serial console.

Connecting the Hardware
-----------------------

1. **USB Console**: Plug the FRDM-MCXC444 MCU-Link USB port into your computer
   and open a serial terminal at **115,200 baud** (8N1). You should see the
   ``wssr:~$`` prompt.
2. **MIDI Interface**: Connect a 3.3 V MIDI IN/OUT interface to the mikroBUS
   header on the FRDM-MCXC444:

   * **MIDI TX** → ``J5[4]`` (``PTE0``)
   * **MIDI RX** → ``J5[3]`` (``PTE1``)
   * **Power** → ``3V3`` and ``GND``

3. **Wavestation SR Settings**:

   * Set the Wavestation SR Global MIDI channel to **16** (the default), or
     change the board's channel with ``wssr ch <1..16>``.
   * Ensure **MIDI Exclusive (SysEx)** is enabled on the Wavestation SR.
   * Disable **Memory Protect** on the Wavestation SR before sending banks back
     to RAM1/RAM2.

Quick Start: Backing Up and Restoring a Bank
--------------------------------------------

Bank numbers used by the commands:

* ``0`` — RAM1
* ``1`` — RAM2
* ``2`` — CARD
* ``3`` and above — ROM banks (read-only on the synthesiser)

**Back up a full bank (Performances, Patches, and Wave Sequences):**

.. code-block:: text

   wssr:~$ wssr lib grab 0 ram1

This requests Performances, Patches, and Wave Sequences from RAM1 one at a time,
verifies each checksum, and saves ``ram1.prf``, ``ram1.pat``, and ``ram1.wsq``
in internal flash. The board holds roughly four complete banks (144 KB total
storage).

**See what is saved and how much space is left:**

.. code-block:: text

   wssr:~$ wssr lib ls

**View the names inside a saved file:**

.. code-block:: text

   wssr:~$ wssr lib show ram1.prf
   wssr:~$ wssr lib show ram1.pat
   wssr:~$ wssr lib show ram1.wsq

**Send a saved file back to the Wavestation SR (for example, into RAM2):**

.. code-block:: text

   wssr:~$ wssr lib send ram1.prf 1
   wssr:~$ wssr lib send ram1.pat 1
   wssr:~$ wssr lib send ram1.wsq 1

**Delete a saved file:**

.. code-block:: text

   wssr:~$ wssr lib rm ram1.prf

**Capture dumps triggered from the Wavestation SR front panel:**

.. code-block:: text

   wssr:~$ wssr lib arm mybank
   ... trigger bank dump(s) on the Wavestation SR ...
   wssr:~$ wssr lib stop

Command Reference
-----------------

Type ``wssr`` or press **Tab** at the ``wssr:~$`` prompt for completion and help.

**Bank Librarian (``wssr lib``):**

* ``wssr lib grab <bank> <name>`` — Back up Performances, Patches, and Wave
  Sequences from ``<bank>`` into ``<name>.prf``, ``.pat``, and ``.wsq``.
* ``wssr lib ls`` — List stored files and remaining flash space.
* ``wssr lib show <file>`` — Print the names stored in a ``.prf``, ``.pat``, or
  ``.wsq`` file.
* ``wssr lib send <file> <bank>`` — Send a stored file to ``<bank>`` on the
  Wavestation SR.
* ``wssr lib arm <name>`` — Save incoming bank dumps under ``<name>``.
* ``wssr lib stop`` — Stop capturing incoming bank dumps.
* ``wssr lib status`` — Show storage mount and capture state.
* ``wssr lib rm <file>`` — Remove a stored file.

**Live Inspection (``wssr``):**

* ``wssr ch [1..16]`` — Show or set the active MIDI channel (default 16).
* ``wssr perf <bank> <0..49>`` — Request and print one Performance in detail.
* ``wssr patch <bank> <0..34>`` — Request and print one Patch in detail.
* ``wssr allperf <bank> [name]`` — List all 50 Performances in ``<bank>``; if
  ``[name]`` is given, also save ``<name>.prf`` to flash.
* ``wssr allpatch <bank> [name]`` — List all 35 Patches in ``<bank>``; if
  ``[name]`` is given, also save ``<name>.pat`` to flash.
* ``wssr waveseq <bank> [name]`` — List all 32 Wave Sequence names in
  ``<bank>``; if ``[name]`` is given, also save ``<name>.wsq`` to flash.
* ``wssr multi`` — Request and print Multi Mode setups.
* ``wssr alldata <bank> [name]`` — Request an All Data dump and verify its
  checksum; if ``[name]`` is given, save ``<name>.{prf,pat,wsq}`` to flash.
* ``wssr stats [reset]`` — Show or reset MIDI error/overrun counters.

**On-Board Buttons:**

* ``SW2`` — Request Single Performance RAM1:00.
* ``SW3`` — Request Single Patch RAM1:00.

Building and Flashing
---------------------

From this directory:

.. code-block:: sh

   west build -b frdm_mcxc444 -p always
   west flash

On the first boot after flashing, the board automatically formats its internal
storage area (``/lfs``) if it is empty.
