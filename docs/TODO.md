# TODO

- [ ] [RESEARCH] Implement link WC CCU with WC PSU through Pico HAL, simulate the UAST link. See reference: section 6 "The four MCU roles" in `docs/ARCHITECTURE.md`. Implement the WC CCU <-> WC PSU link as a UART link, reusing the same protocol used on the RS-485 bus.
- [ ] [RESEARCH] Study the HELLO (broadcast) command process; see reference section 6.2 of `docs/ARCHITECTURE.md`. The PC and VCs can reply simultaneously (at the same time), so determine how the WC handles the reply race condition and collision.
- [ ] [RESEARCH] Study the WC main schedule core, WC storage functions, WC HTTP server functions, and WC communications functions.
- [ ] [RESEARCH] Study whether there is a fault-tolerant PC watchdog: if a valve is open and the pump is on, and the WC connection is lost, then after a timeout the PC must switch off the pump and close the line valve.
- [ ] [DO] Do the same in the WC PSU core: implement the WC CCU <-> WC PSU link as a UART link, reusing the same protocol used on the RS-485 bus.
- [ ] [DO] Refactor WC PSU sources to C11 because the WC PSU MCU is an STM32 and is limited by resources.
- [ ] [DO] Update the diagram in section 6.1 of `docs/ARCHITECTURE.md`: WC PSU supplies only 12V rails, including to the PCs and VCs.
- [ ] [DO] Implement start and hold valve control in the PC and VC.
