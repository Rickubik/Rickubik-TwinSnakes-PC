# The console's devices

- `hw.cpp`: the bus, interrupts and the video interface, as the game's SDK code drives them.
- `hw_audio.cpp`: the DSP's mailboxes, audio memory and the audio interface. `ax_dsp.cpp`: the AX mixer's program, done
  here at the level of its command lists.
- `hw_disc_pads.cpp`: the disc drive and the controllers' line.
- `hw_card.cpp`: memory cards, the clock's memory and the system's fonts.
- `gx_fifo.cpp`: the graphics commands, from the processor to `../gfx`.
