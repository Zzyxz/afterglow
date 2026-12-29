# Lamps on water: the missing constants (check R8)

`BSWaterShader::SetupGeometry` 0x14288d100. Water that lamps reach is drawn once more, additively, by a pass whose
technique carries the number of lamps (bits 13 to 16, `BSWaterShaderProperty` 0x142831b10); its pixel shaders read one
position and one colour a lamp (pixel constants 16 and 17, rows 6 and 14 of b2).

**The fault, in the game as shipped.** The routine writes both arrays only if the shader has pixel constant 15, the
number of lamps (`cmp byte ptr [rdx+67h], 0FFh` at 0x14288d3e8). None of the 23 shaders with lamps in Shaders011.fxp
has it: the constant table holds 0xff at 15 and rows at 16 and 17. So the arrays were never written, and the pass lit
the water from whatever the constant buffer held before. Mostly that is nothing visible; now and then it is another
draw's numbers, and a patch of water turns bright pink or green for a frame.

**The change.** The routine asks for constant 16. A lamp that is not marked as lighting water is written as black with
radius 1 (the game left its row unwritten as well). No switch: the old path has no defined picture to go back to.

**Measured** (river north of Cambridge, noon, 3840x2160, play configuration): pink in 10 of 108 pictures before, in 0
of 60 after. What was ruled out on the way: the screen-space reflections (their targets are empty in this
configuration), the scene copy the water refracts (clean in a frame with the patch) and Ray Reconstruction (the patch
is in its input).

**The diagnostic made for it.** `F4RHI_DUMPRT="5,7,13"` saves those render targets (the game's numbers) and the
upscaler's input at each `shot NAME`, of the very frame the shot shows. Before this, `F4RHI_DLSS_RR_DUMP` could be up
to 24 frames older than the shot, because a shot waits for a fixed step of the jitter; with either switch on, the shot
is now taken in the dumped frame.
Cost at the same place, mean of 3 runs each, old and new executable: noon 7.35 and 7.39 ms, more water in view 7.52 and
7.65 ms (the runs differ by more than that), night 7.41 and 7.44 ms. The pass was drawn before as well.
