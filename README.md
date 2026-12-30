FM-1-P6-Controller (P6-Display)

This firmware is based on fm1-base (template), modified into P6-Display — a real-time visual monitor and MIDI controller companion for the Roland P-6 Creative Sampler.

Features

• Live Spectral Visualizer: Segmented mint/turquoise frequency bar visualizer with mirror reflection that reacts to note pitch and velocity.
• 6 Square Pads & Active Bank (A–H): Real-time visual feedback for the P-6's 6 sample pads (1–6) with automatic Bank detection (BANK A–H).
• Mini-Piano & Note Readout: Live keyboard strip paired with a real-time note and octave display (e.g., C4, F#3).
• 16-Step Sequencer & Live BPM: Tracks external MIDI Clock (0xF8) to animate the 16-step bar and display real-time BPM.
• Auto-Switching Effects & Granular View: Switches automatically when adjusting Granular parameters or MIDI CCs on the P-6 or FM-1 encoders (K1–K4).
• Clean Settings Menu (GLO): Abbreviation-free menu for active Bank, Pads channel (Ch 11), Effects channel (Ch 4), and visualizer release speed.

Quick Roland P-6 Setup

In your P-6 menu ([SHIFT] + [OCT+]):
• A.Lnk (AIRA Link): OFF
• SYnC: Int (or Auto)
• Pads Channel: 11 | Granular Channel: 4

Support

P6-Display is free and open-source under MPL-2.0. If you enjoy using it and want to support future FM-1 firmwares

DONATE/Paypal 
[![Donate with PayPal](https://shields.io)](https://paypal.me/r4ph6x)


python3 -c 'u="https://shields.io"; p="https://paypal.me"; s=f"[![Donate with PayPal]({u})]({p})"; print(s)' | tee /dev/tty | clip.exe
