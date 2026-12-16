# ES-9 Controller

Control the Expert Sleepers ES-9 from the disting NT over MIDI SysEx. The plug-in configures USB audio routing, both ES-9 mixers, input DC blocking, stereo links, MIDI Thru, and mix smoothing. Audio is routed and mixed on the ES-9.

## Install and connect

1. Download `es9Controller.o` from the [ES-9 Controller release on GitHub](https://github.com/NerdRoger/disting_nt_plugins/releases) and copy it to `/programs/plug-ins/` on the disting NT microSD card.
2. Use disting NT firmware that supports plug-in API 17. After the module scans the card, select **ES-9 Controller** from **Add Algorithm**.
3. Connect the disting NT **MIDI Out** on its breakout to the ES-9 **MIDI In**.

The NT preset is the source of the configuration sent by the plug-in. To inspect the ES-9's current settings separately, use the [ES-9 Configuration Tool](https://www.expert-sleepers.co.uk/webapps/es9_config_tool_1.3.html) over USB MIDI.

## Configure and send

Start with **General → Arm** set to **Off** and edit the routing and mix. Set **Arm** to **On** to send the entire configuration. Further edits send as you make them. Turn **Arm** back to **Off** to edit locally again. The ES-9 continues using the settings it last received.

Save the disting NT preset to keep the configuration, including the levels and pan values for both linked and unlinked layouts. Loading a preset saved with **Arm On** reapplies its settings immediately. Loading a preset saved with **Arm Off** lets you review the settings before sending them.

## Parameter pages

| Page | What it controls |
| --- | --- |
| **General** | **Arm** controls transmission. **MIDI Thru** sets ES-9 MIDI Thru. **Mix Smoothing** applies to all 16 mixes. All three default to **Off**. The plug-in enables the ES-9's second mixer when sending general options. |
| **DC Blocking** | Seven switches control the ES-9's paired input DC-blocking filters. |
| **Stereo Links** | Separate switches link adjacent analog input, bus, USB, and mixer output channels. The mixer switches are labeled by mixer and slot, such as **Mixer A Out 1/2** and **Mixer B Out 1/2**. Output pairs 1/2 and 3/4 on both mixers default to linked. |
| **USB Routing** | **USB In 1–16** select signals sent to the computer. **USB Out 1–16** select destinations for playback channels from the computer. |
| **Mixer A Routing** and **Mixer B Routing** | Each mixer has eight source selectors and eight destination selectors. Its output pages appear immediately below its routing page. |

### Routing defaults

- **USB inputs** send physical Inputs 1–14 and then S/PDIF L/R to the computer.
- **USB outputs** 1–6 feed Bus 16, outputs 7–8 feed ES-5 L/R, and outputs 9–16 feed physical Outputs 1–8.
- **Mixer A** takes physical Inputs 1–8. **Mixer B** takes physical Inputs 9–14 and S/PDIF L/R.
- Both mixers route their eight output slots to Main Out L/R, Phones L/R, and physical Outputs 1–4 in that order. Mixer B's faders start muted.

### Set a mix

1. On **Mixer A Routing** or **Mixer B Routing**, pick the source for each **In** slot and the destination for each **Out** slot.
2. Open the page named for the destination you want to mix. Its faders are named after the routed sources.
3. Adjust the input levels for that destination. Every fader edits the ES-9's virtual mix, with levels from −72 dB to +12 dB plus mute.

| Source | Mono output | Stereo output |
| --- | --- | --- |
| Mono input | Level | Level and Pan |
| Linked stereo input | One level for both channels | One level for the stereo pair |

For example, turn on **Mixer B Out 1/2** to combine its two Main Out pages into **Main Out L/R** with the default routing. A mono input can then be panned across those outputs. Link **Inputs 9/10** on the **Stereo Links** page to give that stereo source a shared level.

See the [ES-9 user manual](https://www.expert-sleepers.co.uk/downloads/manuals/es9_user_manual_1.3.pdf) for the module's routing and mixer behavior, and the [disting NT plug-in installation guide](https://www.expert-sleepers.co.uk/downloads/manuals/disting_NT_user_manual_1.20.pdf#page=70) for loading plug-ins.
